/*
 * \brief  Genode side of NetSurf's framebuffer frontend: Gui session, framebuffer, input
 *
 * NetSurf (frontends/framebuffer) is a C program with its own main loop. This file is its
 * Genode entry: it keeps the Libc::Env, runs NetSurf's main() in libc context, and serves the
 * libnsfb surface "genode" (genode_surface.c) from a Gui session. NetSurf renders directly into
 * the Gui framebuffer (32-bit XRGB); hermos_fb_refresh() tells the Gui server what changed.
 */

#include <base/attached_dataspace.h>
#include <base/log.h>
#include <gui_session/connection.h>
#include <input/event.h>
#include <input/keycodes.h>
#include <libc/component.h>
#include <util/reconstructible.h>

extern "C" {
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "libnsfb.h"
#include "libnsfb_event.h"
}

extern "C" int main(int argc, char **argv);

namespace {

	using namespace Genode;

	struct Window
	{
		Env &env;
		Gui::Connection gui { env, "netsurf" };
		Gui::View_id const view_id { 1 };
		Constructible<Attached_dataspace> fb { };
		unsigned w = 0, h = 0;

		/* pointer state, for the press/release events of the mouse keys */
		int x = 0, y = 0;

		Window(Env &env) : env(env) { }

		/* the Cell's content area, as the HermOS Gui server reports it (0x0 while unknown) */
		Gui::Area content_area()
		{
			return gui.panorama().convert<Gui::Area>(
				[&] (Gui::Rect r)      { return r.area; },
				[&] (Gui::Undefined)   { return Gui::Area { }; });
		}

		void *mode(unsigned nw, unsigned nh)
		{
			w = nw; h = nh;
			gui.buffer({ { w, h }, false });
			gui.view(view_id, { .title = Gui::Title("NetSurf"),
			                    .rect  = Gui::Rect(Gui::Point(0, 0), Gui::Area(w, h)),
			                    .front = true });
			fb.construct(env.rm(), gui.framebuffer.dataspace());
			return fb->local_addr<void>();
		}
	};

	Env                    *_env;
	Constructible<Window>   _win;

	/* Genode key -> libnsfb key (US layout, as NetSurf's fbtk maps keys to characters itself) */
	int _nsfb_key(Input::Keycode k)
	{
		using namespace Input;
		if (k >= KEY_1 && k <= KEY_9) return NSFB_KEY_1 + (k - KEY_1);
		switch (k) {
		case KEY_0: return NSFB_KEY_0;
		case KEY_Q: return 'q'; case KEY_W: return 'w'; case KEY_E: return 'e'; case KEY_R: return 'r';
		case KEY_T: return 't'; case KEY_Y: return 'y'; case KEY_U: return 'u'; case KEY_I: return 'i';
		case KEY_O: return 'o'; case KEY_P: return 'p'; case KEY_A: return 'a'; case KEY_S: return 's';
		case KEY_D: return 'd'; case KEY_F: return 'f'; case KEY_G: return 'g'; case KEY_H: return 'h';
		case KEY_J: return 'j'; case KEY_K: return 'k'; case KEY_L: return 'l'; case KEY_Z: return 'z';
		case KEY_X: return 'x'; case KEY_C: return 'c'; case KEY_V: return 'v'; case KEY_B: return 'b';
		case KEY_N: return 'n'; case KEY_M: return 'm';
		case KEY_SPACE: return NSFB_KEY_SPACE;      case KEY_ENTER: return NSFB_KEY_RETURN;
		case KEY_BACKSPACE: return NSFB_KEY_BACKSPACE; case KEY_TAB: return NSFB_KEY_TAB;
		case KEY_ESC: return NSFB_KEY_ESCAPE;       case KEY_DELETE: return NSFB_KEY_DELETE;
		case KEY_MINUS: return NSFB_KEY_MINUS;      case KEY_EQUAL: return NSFB_KEY_EQUALS;
		case KEY_LEFTBRACE: return NSFB_KEY_LEFTBRACKET; case KEY_RIGHTBRACE: return NSFB_KEY_RIGHTBRACKET;
		case KEY_SEMICOLON: return NSFB_KEY_SEMICOLON;   case KEY_APOSTROPHE: return NSFB_KEY_QUOTE;
		case KEY_GRAVE: return NSFB_KEY_BACKQUOTE;  case KEY_BACKSLASH: return NSFB_KEY_BACKSLASH;
		case KEY_COMMA: return NSFB_KEY_COMMA;      case KEY_DOT: return NSFB_KEY_PERIOD;
		case KEY_SLASH: return NSFB_KEY_SLASH;
		case KEY_UP: return NSFB_KEY_UP;     case KEY_DOWN: return NSFB_KEY_DOWN;
		case KEY_LEFT: return NSFB_KEY_LEFT; case KEY_RIGHT: return NSFB_KEY_RIGHT;
		case KEY_HOME: return NSFB_KEY_HOME; case KEY_END: return NSFB_KEY_END;
		case KEY_PAGEUP: return NSFB_KEY_PAGEUP; case KEY_PAGEDOWN: return NSFB_KEY_PAGEDOWN;
		case KEY_INSERT: return NSFB_KEY_INSERT;
		case KEY_LEFTSHIFT: return NSFB_KEY_LSHIFT; case KEY_RIGHTSHIFT: return NSFB_KEY_RSHIFT;
		case KEY_LEFTCTRL: return NSFB_KEY_LCTRL;   case KEY_RIGHTCTRL: return NSFB_KEY_RCTRL;
		case KEY_LEFTALT: return NSFB_KEY_LALT;     case KEY_RIGHTALT: return NSFB_KEY_RALT;
		case KEY_F1: return NSFB_KEY_F1;  case KEY_F2: return NSFB_KEY_F2;  case KEY_F3: return NSFB_KEY_F3;
		case KEY_F4: return NSFB_KEY_F4;  case KEY_F5: return NSFB_KEY_F5;  case KEY_F6: return NSFB_KEY_F6;
		case KEY_F7: return NSFB_KEY_F7;  case KEY_F8: return NSFB_KEY_F8;  case KEY_F9: return NSFB_KEY_F9;
		case KEY_F10: return NSFB_KEY_F10; case KEY_F11: return NSFB_KEY_F11; case KEY_F12: return NSFB_KEY_F12;
		case BTN_LEFT: return NSFB_KEY_MOUSE_1; case BTN_MIDDLE: return NSFB_KEY_MOUSE_2;
		case BTN_RIGHT: return NSFB_KEY_MOUSE_3;
		default: return NSFB_KEY_UNKNOWN;
		}
	}

	/* events not yet handed to NetSurf (one Gui batch may carry several) */
	enum { QUEUE = 64 };
	nsfb_event_t _queue[QUEUE];
	unsigned     _q_head = 0, _q_tail = 0;

	void _push(nsfb_event_t const &e)
	{
		unsigned const next = (_q_tail + 1) % QUEUE;
		if (next == _q_head) return;   /* full: drop */
		_queue[_q_tail] = e; _q_tail = next;
	}

	void _collect()
	{
		_win->gui.input.for_each_event([&] (Input::Event const &ev) {
			nsfb_event_t e { };
			ev.handle_absolute_motion([&] (int x, int y) {
				_win->x = x; _win->y = y;
				e.type = NSFB_EVENT_MOVE_ABSOLUTE;
				e.value.vector.x = x; e.value.vector.y = y; e.value.vector.z = 0;
				_push(e);
			});
			ev.handle_wheel([&] (int, int dy) {
				/* NetSurf scrolls on mouse buttons 4 (up) and 5 (down) */
				int const key = dy > 0 ? NSFB_KEY_MOUSE_4 : NSFB_KEY_MOUSE_5;
				for (int n = dy > 0 ? dy : -dy; n > 0; --n) {
					e.type = NSFB_EVENT_KEY_DOWN; e.value.keycode = (enum nsfb_key_code_e)key; _push(e);
					e.type = NSFB_EVENT_KEY_UP;   _push(e);
				}
			});
			ev.handle_press([&] (Input::Keycode k, Input::Codepoint) {
				int const key = _nsfb_key(k);
				if (key == NSFB_KEY_UNKNOWN) return;
				e.type = NSFB_EVENT_KEY_DOWN; e.value.keycode = (enum nsfb_key_code_e)key; _push(e);
			});
			ev.handle_release([&] (Input::Keycode k) {
				int const key = _nsfb_key(k);
				if (key == NSFB_KEY_UNKNOWN) return;
				e.type = NSFB_EVENT_KEY_UP; e.value.keycode = (enum nsfb_key_code_e)key; _push(e);
			});
		});
	}
}


extern "C" int hermos_fb_open(int *w, int *h, void **ptr, int *stride)
{
	try {
		_win.construct(*_env);
		/* start at the size of the Cell's content area (wait briefly until the desktop knows it),
		 * so the page is drawn 1:1 instead of being scaled into the Cell */
		for (int i = 0; i < 50; ++i) {
			Gui::Area const a = _win->content_area();
			if (a.w >= 200 && a.h >= 150) { *w = int(a.w); *h = int(a.h); break; }
			usleep(20000);
		}
		log("NetSurf: Cell content area ", *w, "x", *h);
		*ptr = _win->mode((unsigned)*w, (unsigned)*h);
		*stride = *w * 4;
		return 0;
	} catch (...) { error("netsurf: no Gui session"); return -1; }
}

extern "C" int hermos_fb_resize(int w, int h, void **ptr, int *stride)
{
	if (!_win.constructed()) return -1;
	*ptr = _win->mode((unsigned)w, (unsigned)h);
	*stride = w * 4;
	return 0;
}

extern "C" void hermos_fb_refresh(int x, int y, int w, int h)
{
	if (_win.constructed() && w > 0 && h > 0)
		_win->gui.framebuffer.refresh(Framebuffer::Rect(Gui::Point(x, y), Gui::Area((unsigned)w, (unsigned)h)));
}

extern "C" bool hermos_fb_event(nsfb_event_t *event, int timeout_ms)
{
	if (!_win.constructed()) return false;

	/* the Cell was resized (maximise/restore, layout): tell NetSurf, every 200 ms at most */
	static int resize_check = 0;
	if (++resize_check >= 40 || timeout_ms > 200) {
		resize_check = 0;
		Gui::Area const a = _win->content_area();
		/* compare with the last size the Cell reported, not with the buffer: NetSurf may choose
		 * a larger buffer than asked (it keeps a minimum height), which looped the resize
		 * between 422x165 and 422x200 in the QEMU test of 2026-12-22 */
		static Gui::Area reported { };
		if (reported.w == 0) reported = Gui::Area(_win->w, _win->h);
		if (a.w >= 200 && a.h >= 150 && (a.w != reported.w || a.h != reported.h)) {
			reported = a;
			event->type = NSFB_EVENT_RESIZE;
			event->value.resize.w = int(a.w);
			event->value.resize.h = int(a.h);
			return true;
		}
	}

	/* wait up to timeout_ms (NetSurf's scheduler) for input, in 5 ms steps */
	for (int waited = 0; ; waited += 5) {
		if (_win->gui.input.pending()) _collect();
		if (_q_head != _q_tail) break;
		if (timeout_ms >= 0 && waited >= timeout_ms) {
			event->type = NSFB_EVENT_CONTROL;
			event->value.controlcode = NSFB_CONTROL_TIMEOUT;
			return true;
		}
		usleep(5000);
	}
	*event = _queue[_q_head];
	_q_head = (_q_head + 1) % QUEUE;
	return true;
}

extern "C" void hermos_fb_close(void) { _win.destruct(); }


void Libc::Component::construct(Libc::Env &env)
{
	_env = &env;
	Libc::with_libc([&] {
		/* NetSurf's framebuffer frontend picks the surface by name */
		static char  arg0[] = "netsurf";
		static char  arg1[] = "-f";
		static char  arg2[] = "genode";
		/* optional start page: /etc/netsurf_start_url (the CI self-test sets it) */
		static char  url[512] = { 0 };
		if (FILE *f = fopen("/etc/netsurf_start_url", "r")) {
			if (fgets(url, sizeof(url), f))
				for (char *c = url; *c; ++c) if (*c == '\n' || *c == '\r') { *c = 0; break; }
			fclose(f);
		}
		static char *argv[] = { arg0, arg1, arg2, url[0] ? url : nullptr, nullptr };
		Genode::log("NetSurf: starting", url[0] ? " with " : "", (char const *)url);
		exit(main(url[0] ? 4 : 3, argv));
	});
}
