/*
 * HermOS framebuffer driver — direct scanout, no Nitpicker.
 *
 * Reads the boot framebuffer (UEFI GOP) out of the 'platform_info' ROM, maps
 * it with IO_MEM, and hands that very dataspace to a single framebuffer
 * client. Writes by the client go straight to the screen: there is no copy,
 * no blit queue and no GUI server in between. This is the framebuffer half
 * of the v18 monolithic desktop. A graphics driver (pc_intel_fb) can take over
 * later: it fetches the picture through a Capture session.
 */

#include <base/attached_io_mem_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
#include <base/log.h>
#include <base/attached_ram_dataspace.h>
#include <base/ram_allocator.h>
#include <base/registry.h>
#include <base/session_object.h>
#include <capture_session/capture_session.h>
#include <util/dirty_rect.h>
#include <util/reconstructible.h>
#include <root/component.h>

#include <framebuffer_session/framebuffer_session.h>
#include <util/hid.h>

namespace Hermos {

	using namespace Genode;

	struct Fb_info
	{
		addr_t   addr   { 0 };
		unsigned width  { 0 };
		unsigned height { 0 };
		unsigned bpp    { 0 };
		unsigned pitch  { 0 };
		unsigned type   { 0 };

		static Fb_info from(Node const &node)
		{
			Fb_info r { };
			node.with_optional_sub_node("boot", [&] (Node const &boot) {
				boot.with_optional_sub_node("framebuffer", [&] (Node const &fb) {
					r.addr   = fb.attribute_value("phys",   0UL);
					r.width  = fb.attribute_value("width",  0U);
					r.height = fb.attribute_value("height", 0U);
					r.bpp    = fb.attribute_value("bpp",    0U);
					r.pitch  = fb.attribute_value("pitch",  0U);
					r.type   = fb.attribute_value("type",   0U);
				});
			});
			return r;
		}
	};


	struct Screen : Interface
	{
		virtual Dataspace_capability desktop_ds() = 0;
		virtual void drawn(Framebuffer::Rect) = 0;       /* by the desktop */
		virtual void captures_changed() = 0;
	};


	struct Fb_session : Session_object<Framebuffer::Session>
	{
		Screen                   &_screen;
		Framebuffer::Mode const   _mode;
		Signal_context_capability _mode_sigh { };

		Fb_session(Env &env, Resources const &resources, Label const &label,
		           Screen &screen, Framebuffer::Mode mode)
		:
			Session_object<Framebuffer::Session>(env.ep(), resources, label),
			_screen(screen), _mode(mode)
		{ }

		/* the dataspace is another one now: the client asks for it again and draws everything */
		void submit_changed() { if (_mode_sigh.valid()) Signal_transmitter(_mode_sigh).submit(); }

		Dataspace_capability dataspace() override { return _screen.desktop_ds(); }
		Framebuffer::Mode mode() const override { return _mode; }
		void mode_sigh(Signal_context_capability sigh) override { _mode_sigh = sigh; }
		void refresh(Framebuffer::Rect rect) override { _screen.drawn(rect); }
		Framebuffer::Session::Blit_result blit(Framebuffer::Blit_batch const &) override
		{ return Framebuffer::Session::Blit_result::OK; }
		void panning(Framebuffer::Point) override { }
		void sync_sigh(Signal_context_capability) override { }
		void sync_source(Session_label const &) override { }
	};


	/* a graphics driver that fetches the picture and shows it on one connector */
	struct Capture_session : Session_object<Capture::Session>
	{
		using Rect = Capture::Rect;

		Env                 &_env;
		Screen              &_screen;
		Capture::Area const  _size;
		Accounted_ram_allocator _ram { _env.ram(), _ram_quota_guard(), _cap_quota_guard() };
		Constructible<Attached_ram_dataspace> _buffer { };
		Buffer_attr          _attr { };
		Dirty_rect<Rect, Affected_rects::NUM_RECTS> _dirty { };
		Signal_context_capability _wakeup_sigh { };
		bool                 _stopped { false };

		Capture_session(Env &env, Resources const &resources, Label const &label, Screen &screen, Capture::Area size)
		:
			Session_object<Capture::Session>(env.ep(), resources, label),
			_env(env), _screen(screen), _size(size)
		{ }

		bool active() const { return _buffer.constructed(); }

		/* copy what the desktop drew; a larger screen shows it in the middle, a smaller one its upper left part */
		void take(uint32_t const *src, Rect rect)
		{
			if (!_buffer.constructed()) return;
			Rect const view = _attr.clipped_viewport();
			int const dx = view.area.w > _size.w ? int(view.area.w - _size.w)/2 : 0,
			          dy = view.area.h > _size.h ? int(view.area.h - _size.h)/2 : 0;
			int const x1 = max(0, rect.x1()), y1 = max(0, rect.y1()),
			          x2 = min(min(int(_size.w), int(view.area.w)), rect.x2() + 1),
			          y2 = min(min(int(_size.h), int(view.area.h)), rect.y2() + 1);
			if (x2 <= x1 || y2 <= y1) return;
			uint32_t *dst = _buffer->local_addr<uint32_t>();
			for (int y = y1; y < y2; y++)
				memcpy(dst + size_t(view.y1() + dy + y)*_attr.px.w + view.x1() + dx + x1,
				       src + size_t(y)*_size.w + x1, size_t(x2 - x1)*4);
			_dirty.mark_as_dirty(Rect(Capture::Point(dx + x1, dy + y1), Capture::Area(unsigned(x2 - x1), unsigned(y2 - y1))));
			if (_stopped && _wakeup_sigh.valid()) {
				_stopped = false;
				Signal_transmitter(_wakeup_sigh).submit();
			}
		}

		Capture::Area screen_size() const override { return _size; }
		void screen_size_sigh(Signal_context_capability) override { }
		void wakeup_sigh(Signal_context_capability sigh) override { _wakeup_sigh = sigh; }

		Buffer_result buffer(Buffer_attr attr) override
		{
			Buffer_result result = Buffer_result::OK;
			if (!attr.px.valid()) { _buffer.destruct(); _screen.captures_changed(); return result; }
			try { _buffer.construct(_ram, _env.rm(), Capture::Session::buffer_bytes(attr.px)); _attr = attr; }
			catch (Out_of_ram)  { result = Buffer_result::OUT_OF_RAM; }
			catch (Out_of_caps) { result = Buffer_result::OUT_OF_CAPS; }
			if (result == Buffer_result::OK) {
				log("hermos_fb: ", label(), " takes the picture, ", attr.px, ", shows ", attr.viewport);
				_screen.captures_changed();
			}
			return result;
		}

		Dataspace_capability dataspace() override { if (_buffer.constructed()) return _buffer->cap(); return Dataspace_capability(); }

		Affected_rects capture_at(Capture::Point) override
		{
			Affected_rects affected { };
			unsigned i = 0;
			_dirty.flush([&] (Rect const &r) { if (i < Affected_rects::NUM_RECTS) affected.rects[i++] = r; });
			return affected;
		}

		void capture_stopped() override
		{
			_stopped = true;
			bool dirty = false;
			Dirty_rect<Rect, Affected_rects::NUM_RECTS> rest { };
			_dirty.flush([&] (Rect const &r) { rest.mark_as_dirty(r); dirty = true; });
			if (dirty) {      /* drawn between the last capture and this call */
				_dirty = rest; _stopped = false;
				if (_wakeup_sigh.valid()) Signal_transmitter(_wakeup_sigh).submit();
			}
		}
	};


	struct Fb_root : Root_component<Fb_session>
	{
		Env               &_env;
		Screen            &_screen;
		Framebuffer::Mode  _mode;
		Registry<Registered<Fb_session>> sessions { };

		Fb_root(Env &env, Allocator &alloc, Screen &screen, Framebuffer::Mode mode)
		: Root_component<Fb_session>(env.ep(), alloc), _env(env), _screen(screen), _mode(mode) { }

		Create_result _create_session(char const *args) override
		{
			return *new (md_alloc()) Registered<Fb_session>(sessions, _env, session_resources_from_args(args),
			                                                session_label_from_args(args), _screen, _mode);
		}
	};


	struct Capture_root : Root_component<Capture_session>
	{
		Env          &_env;
		Screen       &_screen;
		Capture::Area _size;
		Registry<Registered<Capture_session>> sessions { };

		Capture_root(Env &env, Allocator &alloc, Screen &screen, Capture::Area size)
		: Root_component<Capture_session>(env.ep(), alloc), _env(env), _screen(screen), _size(size) { }

		Create_result _create_session(char const *args) override
		{
			return *new (md_alloc()) Registered<Capture_session>(sessions, _env, session_resources_from_args(args),
			                                                     session_label_from_args(args), _screen, _size);
		}

		void _upgrade_session(Capture_session &s, char const *args) override
		{
			s.upgrade(ram_quota_from_args(args)); s.upgrade(cap_quota_from_args(args));
		}

		void _destroy_session(Capture_session &s) override
		{
			Genode::destroy(md_alloc(), &s);
			_screen.captures_changed();
		}
	};


	/*
	 * The desktop draws into the screen memory that the firmware set up. As soon as a graphics driver
	 * takes the picture (Capture session), that memory may not be on the screen any more: then the
	 * desktop draws into ordinary memory, and what it drew is copied for the driver.
	 */
	struct Main : Screen
	{
		Env &_env;

		Sliced_heap _heap { _env.ram(), _env.rm() };

		Attached_rom_dataspace _platform_info { _env, "platform_info" };

		Fb_info const _info = Fb_info::from(_platform_info.node());

		Attached_io_mem_dataspace _fb_ds {
			_env, _info.addr, Genode::size_t(_info.pitch) * _info.height,
			true /* write-combined: uncached, one full HD picture took so long on the N97 that films
			        stuttered and the pointer lagged (V11.15) */ };

		Constructible<Attached_ram_dataspace> _shadow { };      /* while a driver takes the picture */

		Fb_root      _root         { _env, _heap, *this, Framebuffer::Mode { { _info.width, _info.height }, false } };
		Capture_root _capture_root { _env, _heap, *this, Capture::Area(_info.width, _info.height) };

		Dataspace_capability desktop_ds() override
		{ return _shadow.constructed() ? static_cap_cast<Dataspace>(_shadow->cap()) : static_cap_cast<Dataspace>(_fb_ds.cap()); }

		void drawn(Framebuffer::Rect r) override
		{
			if (_shadow.constructed())
				_capture_root.sessions.for_each([&] (Capture_session &s) { s.take(_shadow->local_addr<uint32_t const>(), r); });
		}

		void captures_changed() override
		{
			bool active = false;
			_capture_root.sessions.for_each([&] (Capture_session &s) { active |= s.active(); });
			if (active && !_shadow.constructed()) {
				try { _shadow.construct(_env.ram(), _env.rm(), Genode::size_t(_info.width)*_info.height*4); }
				catch (...) { error("hermos_fb: no memory for the picture"); return; }
				_root.sessions.for_each([&] (Fb_session &s) { s.submit_changed(); });
			}
			/* once the driver has set up the screen itself, there is no way back to the firmware's */
			drawn(Framebuffer::Rect(Framebuffer::Point(0, 0), Framebuffer::Area(_info.width, _info.height)));
		}

		Main(Env &env) : _env(env)
		{
			if (_info.bpp != 32 || _info.type != 1) {
				error("hermos_fb: unsupported framebuffer (bpp=", _info.bpp,
				      " type=", _info.type, ")");
				return;
			}

			_env.parent().announce(_env.ep().manage(_root));
			_env.parent().announce(_env.ep().manage(_capture_root));
			log("hermos_fb: direct scanout ", _info.width, "x", _info.height,
			    " pitch=", _info.pitch, " (no nitpicker; a graphics driver can take over)");
		}
	};
}

void Component::construct(Genode::Env &env)
{
	static Hermos::Main main(env);
}
