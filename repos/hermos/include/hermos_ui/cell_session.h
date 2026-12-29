/*
 * HermOS Cell session — the server-side Gui::Session of the monolithic desktop.
 *
 * One Cell_session = one hosted application Cell. It implements the
 * Genode::Rpc_object<Gui::Session> interface so a stock Genode GUI program
 * (e.g. testnit) can connect, receive a virtual framebuffer + input session,
 * submit a Command_buffer, and have its pixels composited into the desktop.
 *
 * This is deliberately minimal: no view stacking, no domains, no focus, no
 * alpha blending. The client's whole framebuffer is the Cell's texture and is
 * blitted into the Cell's chamfered rectangle by the desktop compositor.
 */

#ifndef _HERMOS_UI__CELL_SESSION_H_
#define _HERMOS_UI__CELL_SESSION_H_

#include <util/hid.h>
#include <base/attached_ram_dataspace.h>
#include <base/heap.h>
#include <base/ram_allocator.h>
#include <base/session_object.h>
#include <base/signal.h>
#include <root/component.h>

#include <gui_session/gui_session.h>
#include <framebuffer_session/framebuffer_session.h>
#include <input/component.h>
#include <input/event.h>
#include <os/pixel_rgb888.h>
#include <rom_session/rom_session.h>

namespace Hermos {

	using namespace Genode;
	using Pixel = Pixel_rgb888;

	class Cell_session : public Session_object<Gui::Session>
	{
		private:

			using View_id         = Gui::View_id;
			using View_capability = Gui::View_capability;
			using Rect            = Gui::Rect;
			using Point           = Gui::Point;
			using Area            = Gui::Area;
			using Title           = Gui::Title;

			/* framebuffer sub-session served to the client */
			struct Fb_session : Rpc_object<Framebuffer::Session>
			{
				Entrypoint   &_ep;
				Cell_session &_cell;

				Fb_session(Entrypoint &ep, Cell_session &cell)
				: _ep(ep), _cell(cell) { _ep.manage(*this); }
				~Fb_session() { _ep.dissolve(*this); }

				Dataspace_capability dataspace() override { return _cell._fb_dataspace(); }
				Framebuffer::Mode mode() const override   { return _cell._mode; }

				void mode_sigh(Signal_context_capability) override { }
				void refresh(Framebuffer::Rect) override { _cell._notify(); }
				Framebuffer::Session::Blit_result blit(Framebuffer::Blit_batch const &) override
				{ return Framebuffer::Session::Blit_result::OK; }
				void panning(Framebuffer::Point) override { }
				void sync_sigh(Signal_context_capability) override { }
				void sync_source(Session_label const &) override { }
			};

			/*
			 * Info ROM served to the client: <info xpos ypos width height/> is the size of the Cell's
			 * content area. Every change gets a fresh dataspace and a signal, so clients such
			 * as the terminal re-layout to the Cell instead of being stretched.
			 */
			struct Info_rom : Rpc_object<Rom_session>
			{
				Entrypoint &_ep;
				Env        &_env;
				/* a ring of dataspaces: a client keeps the one it mapped until it re-reads, so the
				 * newest few stay alive and only the oldest is released */
				enum { RING = 4 };
				Constructible<Attached_ram_dataspace> _ring[RING] { };
				unsigned _cur { 0 };
				Signal_context_capability _sigh { };
				bool _fresh { false };
				unsigned _w { 0 }, _h { 0 };

				Info_rom(Entrypoint &ep, Env &env) : _ep(ep), _env(env)
				{
					_write(560, 340);                /* until the compositor assigns the Cell size */
					_ep.manage(*this);
				}
				~Info_rom() { _ep.dissolve(*this); }

				void _write(unsigned w, unsigned h)
				{
					/*
					 * Genode 26.11 parses the Gui info ROM as HID (Gui::Connection::panorama(),
					 * window() read it with Node), so the size is generated, not written as XML text
					 */
					char text[128] { };
					size_t len = 0;
					Generator::generate(Byte_range_ptr(text, sizeof(text)), "info", [&] (Generator &g) {
						g.attribute("xpos",   0);
						g.attribute("ypos",   0);
						g.attribute("width",  w);
						g.attribute("height", h);
					}).with_result([&] (size_t n) { len = n; }, [&] (Buffer_error) { });
					_cur = (_cur + 1) % RING;
					if (_ring[_cur].constructed()) _ring[_cur].destruct();
					_ring[_cur].construct(_env.ram(), _env.rm(), len ? len : 1);
					Genode::memcpy(_ring[_cur]->local_addr<char>(), text, len);
					_w = w; _h = h; _fresh = true;
				}

				void set_size(unsigned w, unsigned h)
				{
					if (w == _w && h == _h) return;
					_write(w, h);
					if (_sigh.valid()) Signal_transmitter(_sigh).submit();
				}

				Rom_dataspace_capability dataspace() override
				{
					Dataspace_capability ds_cap = _ring[_cur]->cap();
					return static_cap_cast<Rom_dataspace>(ds_cap);
				}

				void sigh(Signal_context_capability sigh) override { _sigh = sigh; }
				/* true = the client's dataspace is still current; false = it must request the new one */
				bool update() override { bool const fresh = _fresh; _fresh = false; return !fresh; }
			};

			/* trivial view-capability object (Gui::View has no RPC methods) */
			struct View_rpc : Rpc_object<Gui::View> { };

			/* no-op input action (exclusive-input policy is not used here) */
			struct No_input_action : Input::Session_component::Action
			{ void exclusive_input_requested(bool) override { } };

			/* view geometry tracking (all views share the one Cell texture) */
			struct View_entry { View_id id { }; Rect rect { }; bool used { false }; };
			enum { MAX_VIEWS = 8 };

			Env        &_env;
			Signal_context_capability _render_sigh;

			/*
			 * The framebuffer is paid for from the client's session quota,
			 * not from the desktop's own RAM, so a client asking for a huge
			 * mode can only exhaust its own quota. Must be declared before
			 * '_fb_ds' so it outlives the buffer.
			 */
			Accounted_ram_allocator _ram { _env.ram(), _ram_quota_guard(),
			                               _cap_quota_guard() };

			/* largest accepted framebuffer edge, also keeps size math from overflowing */
			enum { MAX_FB_DIM = 8192 };

			Constructible<Attached_ram_dataspace> _fb_ds { };
			size_t           _fb_bytes { 0 };
			Framebuffer::Mode _mode { { 0, 0 }, false };

			Attached_ram_dataspace _command_ds { _env.ram(), _env.rm(),
			                                     sizeof(Command_buffer) };
			Command_buffer &_commands { *_command_ds.local_addr<Command_buffer>() };

			Fb_session _fb { _env.ep(), *this };
			View_rpc   _view_rpc { };
			Info_rom   _info_rom { _env.ep(), _env };

			No_input_action          _input_action { };
			Input::Session_component _input { _env.ep(), _env.ram(), _env.rm(),
			                                  _input_action };

			Gui::Title  _title { };
			View_entry  _views[MAX_VIEWS] { };

			View_entry *_find(View_id id)
			{
				for (View_entry &v : _views)
					if (v.used && v.id == id) return &v;
				return nullptr;
			}

			View_entry *_slot(View_id id)
			{
				if (View_entry *v = _find(id)) return v;
				for (View_entry &v : _views)
					if (!v.used) { v.id = id; v.used = true; return &v; }
				return nullptr;
			}

			bool _fresh_picture { false };     /* new content since the desktop looked last */

			void _notify()
			{
				_fresh_picture = true;
				if (_render_sigh.valid())
					Signal_transmitter(_render_sigh).submit();
			}

			/*
			 * The buffer is allocated in 'buffer()', together with the mode
			 * change. Allocating it lazily here used to let '_mode' run ahead
			 * of the buffer, so the compositor read past its end.
			 */
			Dataspace_capability _fb_dataspace()
			{
				if (!_fb_ds.constructed())
					return Dataspace_capability();
				return _fb_ds->cap();
			}

		public:

			bool take_fresh_picture() { bool const f = _fresh_picture; _fresh_picture = false; return f; }

			Cell_session(Env &env, Resources const &resources, Label const &label,
			             Signal_context_capability render_sigh)
			:
				Session_object<Gui::Session>(env.ep(), resources, label),
				_env(env), _render_sigh(render_sigh)
			{
				_env.ep().manage(_view_rpc);
				/* enable the input event queue, else submitted events are dropped */
				_input.event_queue().enabled(true);
			}

			~Cell_session() { _env.ep().dissolve(_view_rpc); }

			Session_label label() const { return _label; }

			/* accessors for the desktop compositor */
			bool fb_valid() const
			{
				/* never let the compositor read more pixels than the buffer holds */
				return _fb_ds.constructed() && _mode.area.count() > 0
				    && _fb_bytes >= _mode.area.count() * sizeof(Pixel);
			}
			int  fb_w() const { return int(_mode.area.w); }
			int  fb_h() const { return int(_mode.area.h); }
			Pixel const *fb_pixels() const { return _fb_ds->local_addr<Pixel const>(); }

			/* where the client placed its (first) view in its panorama; popups are drawn relative to it */
			bool has_view() const
			{
				for (View_entry const &v : _views) if (v.used && v.rect.area.count()) return true;
				return false;
			}
			Rect view_rect() const
			{
				for (View_entry const &v : _views) if (v.used && v.rect.area.count()) return v.rect;
				return Rect { };
			}

			/* tell the hosted app how large its content area is (no-op when unchanged) */
			void set_content_size(unsigned w, unsigned h) { _info_rom.set_size(w, h); }

			/* forward a desktop input event into the hosted app */
			void submit_input(Input::Event const &ev) { _input.submit(ev); }

			/*********************
			 ** Gui::Session RPC **
			 *********************/

			Framebuffer::Session_capability framebuffer() override { return _fb.cap(); }
			Input::Session_capability       input()       override { return _input.cap(); }

			Info_result info() override
			{
				/* static panorama ROM; keeps GUI clients (e.g. the terminal)
				 * from spinning on RAM upgrades when registering info_sigh */
				return _info_rom.cap();
			}

			View_result view(View_id id, View_attr const &attr) override
			{
				View_entry *v = _slot(id);
				if (!v) return View_result::OUT_OF_CAPS;
				v->rect = attr.rect;
				log("HermOS cell: view ", id, " ", attr.rect);
				return View_result::OK;
			}

			Child_view_result child_view(View_id id, View_id, View_attr const &attr) override
			{
				View_entry *v = _slot(id);
				if (!v) return Child_view_result::OUT_OF_CAPS;
				v->rect = attr.rect;
				return Child_view_result::OK;
			}

			void destroy_view(View_id id) override
			{
				if (View_entry *v = _find(id)) v->used = false;
			}

			Associate_result associate(View_id id, View_capability) override
			{
				(void)id;   /* single-cell demo: accept and ignore */
				return Associate_result::OK;
			}

			View_capability_result view_capability(View_id) override
			{ return _view_rpc.cap(); }

			void release_view_id(View_id id) override
			{
				if (View_entry *v = _find(id)) v->used = false;
			}

			Dataspace_capability command_dataspace() override { return _command_ds.cap(); }

			void execute() override
			{
				for (unsigned i = 0; i < _commands.num(); i++) {
					Command const cmd = _commands.get(i);
					switch (cmd.opcode) {
					case Command::GEOMETRY:
						if (View_entry *v = _find(cmd.geometry.view)) {
							v->rect = cmd.geometry.rect;
							log("HermOS cell: geometry ", cmd.geometry.rect);
						}
						break;
					case Command::OFFSET:
						if (View_entry *v = _find(cmd.offset.view)) {
							v->rect = Rect(v->rect.at + cmd.offset.offset, v->rect.area);
							log("HermOS cell: offset ", cmd.offset.offset);
						}
						break;
					case Command::TITLE:
						_title = cmd.title.title;
						break;
					case Command::FRONT:      /* single cell: no-op */
					case Command::BACK:
					case Command::FRONT_OF:
					case Command::BEHIND_OF:
					case Command::BACKGROUND:
					case Command::NOP:
						break;
					}
				}
				_commands.reset();
				_notify();
			}

			Buffer_result buffer(Framebuffer::Mode mode) override
			{
				if (mode.area.w > MAX_FB_DIM || mode.area.h > MAX_FB_DIM) {
					warning("HermOS cell: clamping buffer ", mode.area, " of '", _label, "'");
					mode.area = Area(min(mode.area.w, unsigned(MAX_FB_DIM)),
					                 min(mode.area.h, unsigned(MAX_FB_DIM)));
				}

				size_t const needed = align_addr(Gui::Session::ram_quota(mode), AT_PAGE);

				/* same check as nitpicker: the old buffer's quota comes back on release */
				if (_fb_bytes + _ram_quota_guard().avail().value < needed)
					return Buffer_result::OUT_OF_RAM;
				if (_cap_quota_guard().avail().value < 1)
					return Buffer_result::OUT_OF_CAPS;

				/* release the old buffer first, so mode and buffer always match */
				if (_fb_ds.constructed()) _fb_ds.destruct();
				_fb_bytes = 0;
				_mode     = Framebuffer::Mode { };

				if (needed) {
					try { _fb_ds.construct(_ram, _env.rm(), needed); }
					catch (Out_of_ram)  { return Buffer_result::OUT_OF_RAM;  }
					catch (Out_of_caps) { return Buffer_result::OUT_OF_CAPS; }
					_fb_bytes = needed;
					_mode     = mode;
				}

				log("HermOS cell: buffer ", _mode.area.w, "x", _mode.area.h);
				_notify();
				return Buffer_result::OK;
			}

			void focus(Capability<Gui::Session>) override { }
	};


	/* manages multiple hosted Cells and the active/focus state */
	class Cell_manager
	{
		public:
			enum { MAX_CELLS = 6 };

		private:
			Cell_session *_slot[MAX_CELLS] { };
			int _focused { -1 };

			/*
			 * Further windows of a client that already owns a Cell (Qt menus, completer and
			 * tooltip popups of Falkon) are drawn on top of that Cell at their position
			 * relative to the client's main window, instead of taking a Cell of their own
			 * (QEMU test 2026-12-24: the address-bar completer opened as a second Cell).
			 */
			enum { MAX_POPUPS = 8 };
			struct Popup { Cell_session *s { nullptr }; int cell { -1 }; };
			Popup _popup[MAX_POPUPS] { };

		public:
			/* place a session into a Cell; returns its index or -1.  'preferred'
			 * pins a client to a specific slot (the terminal -> hero cell 0);
			 * a non-preferred client starts at slot 1 so cell 0 stays reserved. */
			int attach(Cell_session &s, int preferred = -1)
			{
				if (preferred >= 0 && preferred < MAX_CELLS && !_slot[preferred]) {
					_slot[preferred] = &s;
					_focused = preferred;   /* the window the desktop just opened takes the keys */
					return preferred;
				}
				int const start = 0;
				for (int i = start; i < MAX_CELLS; ++i)
					if (!_slot[i]) {
						_slot[i] = &s;
						if (_focused < 0) _focused = i;
						return i;
					}
				return -1;
			}

			bool attach_popup(Cell_session &s, int cell)
			{
				for (Popup &p : _popup)
					if (!p.s) { p.s = &s; p.cell = cell; return true; }
				return false;
			}

			/* call fn(Cell_session &) for each popup of a Cell, oldest first */
			template <typename FN>
			void for_each_popup(int cell, FN const &fn) const
			{
				for (Popup const &p : _popup)
					if (p.s && p.cell == cell) fn(*p.s);
			}

			void detach(Cell_session &s)
			{
				for (Popup &p : _popup) if (p.s == &s) p = Popup { };
				for (int i = 0; i < MAX_CELLS; ++i)
					if (_slot[i] == &s)
						for (Popup &p : _popup) if (p.cell == i) p.cell = -1;
				for (int i = 0; i < MAX_CELLS; ++i)
					if (_slot[i] == &s) {
						_slot[i] = nullptr;
						if (_focused == i) _focused = -1;
					}
				if (_focused < 0)
					for (int i = 0; i < MAX_CELLS; ++i)
						if (_slot[i]) { _focused = i; break; }
			}

			void focus(int idx)
			{
				if (idx >= 0 && idx < MAX_CELLS && _slot[idx]) _focused = idx;
			}

			Cell_session *at(int idx) const
			{ return (idx >= 0 && idx < MAX_CELLS) ? _slot[idx] : nullptr; }

			Cell_session *focused() const
			{ return _focused >= 0 ? _slot[_focused] : nullptr; }

			int focused_index() const { return _focused; }

			unsigned count() const
			{
				unsigned n = 0;
				for (Cell_session *s : _slot) if (s) n++;
				return n;
			}
	};


	/* Root of the "Gui" service; places each client into a Cell slot */
	struct Cell_root : Root_component<Cell_session>
	{
		Cell_root(Cell_root const &)              = delete;
		Cell_root &operator = (Cell_root const &) = delete;

		Env &_env;
		Signal_context_capability _render_sigh;
		Cell_manager _cells { };

		/* Step 5b: the agents_sidebar session — it is NOT a floating Cell;
		 * it is pinned to the theme's <sidebar> rectangle and composited
		 * behind the Cells by the desktop. */
		Cell_session *_sidebar_session { nullptr };

		Cell_root(Env &env, Allocator &alloc, Signal_context_capability sigh)
		:
			Root_component<Cell_session>(env.ep(), alloc),
			_env(env), _render_sigh(sigh)
		{ }

		/*
		 * The part of a session label the client cannot choose. Init puts the
		 * child name first, and the desktop names the children of its "apps"
		 * init itself, so "apps -> term2 -> x" gives "term2" and
		 * "agents_sidebar" gives "agents_sidebar". Everything after that
		 * segment is chosen by the client and must never decide placement
		 * or privileges.
		 */
		static String<64> _trusted_name(Session_label const &label)
		{
			auto segment_len = [] (char const *s) {
				size_t n = 0;
				while (s[n] && Genode::strcmp(s + n, " -> ", 4) != 0) n++;
				return n;
			};

			char const *p = label.string();
			size_t      n = segment_len(p);
			if (n == 4 && Genode::strcmp(p, "apps -> ", 8) == 0) {
				p += 8;
				n  = segment_len(p);
			}
			return String<64>(Cstring(p, n));
		}

		/*
		 * Cell number from a trusted child name: term<N>, files<N> or app<N>,
		 * where <N> is the whole rest of the name. -1 for anything else.
		 */
		static int _slot_from_name(String<64> const &name)
		{
			static char const *const prefixes[] = { "term", "files", "netsurf", "app",
			                                         "notes", "calendar", "clock", "calculator", "lyra" };
			char const *const p = name.string();
			for (char const *pre : prefixes) {
				size_t const len = Genode::strlen(pre);
				if (Genode::strcmp(p, pre, len) != 0) continue;
				char const *d = p + len;
				if (!*d) return -1;
				int n = 0;
				for (; *d; ++d) {
					if (*d < '0' || *d > '9') return -1;
					n = n * 10 + (*d - '0');
					if (n >= Cell_manager::MAX_CELLS) return -1;
				}
				return n;
			}
			return -1;
		}

		Create_result _create_session(char const *args) override
		{
			Cell_session &s = *new (md_alloc()) Cell_session {
				_env, session_resources_from_args(args),
				session_label_from_args(args), _render_sigh };

			String<64> const name = _trusted_name(s.label());

			/* the sidebar pins itself to the theme rectangle (only one, never replaced) */
			if (name == "agents_sidebar" && !_sidebar_session) {
				_sidebar_session = &s;
				log("HermOS: agents_sidebar session connected");
				return s;
			}

			/*
			 * Qt opens one Gui session per screen ("... -> QGenodeScreen") only to learn
			 * the screen size; it never draws into it. It gets no Cell (an empty Cell
			 * next to Falkon in the QEMU test of 2026-12-24), just a screen-sized panorama.
			 */
			{
				char const *l = s.label().string();
				size_t const n = Genode::strlen(l), k = Genode::strlen("QGenodeScreen");
				if (n >= k && Genode::strcmp(l + n - k, "QGenodeScreen") == 0) {
					s.set_content_size(1920, 1080);
					log("HermOS: screen-info session for '", l, "' (no Cell)");
					return s;
				}
			}

			/* a further window of a client that owns a Cell: a popup of that Cell */
			{
				auto client = [] (Session_label const &l) {
					/* the label without its last element ("falkon_runtime -> falkon") */
					char const *str = l.string(); size_t cut = 0;
					for (size_t i = 0; str[i]; ++i)
						if (str[i] == ' ' && str[i+1] == '-' && str[i+2] == '>' && str[i+3] == ' ') cut = i;
					return String<160>(Cstring(str, cut));
				};
				String<160> const me = client(s.label());
				for (int i = 0; i < Cell_manager::MAX_CELLS; ++i)
					if (Cell_session *o = _cells.at(i))
						if (me.length() > 1 && client(o->label()) == me && _cells.attach_popup(s, i)) {
							log("HermOS: popup of Cell ", i, " for '", s.label().string(), "'");
							return s;
						}
			}

			/* The desktop decides which Cell an app gets and encodes it in the child
			 * name it starts the app under: term<N>, files<N>, netsurf<N>, app<N>. The Gui server
			 * honours that number instead of guessing from the connect order. */
			int const preferred = _slot_from_name(name);

			int const idx = _cells.attach(s, preferred);
			if (idx < 0)
				log("HermOS: no free Cell for '", s.label().string(), "'");
			else
				log("HermOS: Cell ", idx, " hosting '", s.label().string(), "'");
			return s;
		}

		/*
		 * A client pays for its framebuffer by upgrading its session quota (Gui::Connection::buffer
		 * does so before asking for the mode). The framebuffer is charged to that quota, so the
		 * upgrade must reach the session, as nitpicker does; with the default (ignore) every
		 * buffer request would fail with OUT_OF_RAM and the client would retry forever.
		 */
		void _upgrade_session(Cell_session &s, char const *args) override
		{
			s.upgrade(ram_quota_from_args(args));
			s.upgrade(cap_quota_from_args(args));
		}

		void _destroy_session(Cell_session &s) override
		{
			if (&s == _sidebar_session) _sidebar_session = nullptr;
			else                        _cells.detach(s);
			Root_component<Cell_session>::_destroy_session(s);
		}

		Cell_manager &cells() { return _cells; }

		Cell_manager const &cells() const { return _cells; }

		Cell_session *sidebar() { return _sidebar_session; }

		Cell_session const *sidebar() const { return _sidebar_session; }

		/* destroy a Cell's session by slot, releasing framebuffer + sub-sessions */
		void close_cell(int idx)
		{
			Cell_session *s = _cells.at(idx);
			if (!s) return;
			_cells.detach(*s);
			destroy(*s);
			log("HermOS: Cell ", idx, " session destroyed");
		}
	};

} /* namespace Hermos */

#endif /* _HERMOS_UI__CELL_SESSION_H_ */
