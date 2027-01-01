/*
 * HermOS desktop_builder — the v18 "monolithic desktop".
 *
 * Renders the HermOS desktop directly to the framebuffer with NO Nitpicker:
 * wallpaper background, a header with the golden-compass emblem in the corner,
 * a left icon sidebar, wide OCTAGONAL windows with window controls (minimize,
 * resize, close) and cell controls (voice, pause), and a bottom dock.
 *
 * Phase 1b: input. The desktop owns an Input session (fed by event_to_input),
 * draws a live pointer, and hit-tests the interactive Cells: the pause icon
 * suspends the Cell (releases CPU/RAM, keeps state), the mic icon starts a
 * voice command, and each window's close button destroys that Cell.
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/child.h>
#include <base/component.h>
#include <base/allocator_avl.h>
#include <base/heap.h>
#include <base/log.h>
#include <base/sleep.h>
#include <os/dynamic_rom_session.h>
#include <framebuffer_session/connection.h>
#include <input_session/connection.h>
#include <block_session/connection.h>
#include <input/event.h>
#include <rtc_session/connection.h>
#include <timer_session/connection.h>
#include <os/pixel_rgb888.h>
#include <os/reporter.h>
#include <report_session/connection.h>
#include <base/attached_dataspace.h>
#include <nitpicker_gfx/box_painter.h>
#include <util/string.h>
#include <util/hid.h>
#include <os/vfs.h>
#include <hermos_compat/vfs.h>

#include <hermos_ui/window_geometry.h>
#include <hermos_ui/cell_session.h>
#include <hermos_manifest/manifest.h>
#include <w1/ask.h>

#include "scene.h"
#include "installer_disk.h"
#include "zone.h"
#include "updates.h"
#include "greeting.h"
#include <hermos_ai/providers.h>
#include <hermos_keyboard/layout.h>
#include "font_renderer.h"
#include "png_renderer.h"

extern char _binary_emblem_rgba_start[];
extern char _binary_wallpaper_rgb_start[];

namespace Hermos {

	using namespace Genode;
	using Pixel = Pixel_rgb888;

	/*
	 * Read a whole file from the native VFS into a heap allocation.
	 * Returns true and sets data/size on success.
	 */
	static bool _read_file(Root_directory &vfs, char const *path,
	                       Allocator &alloc, void *&data, size_t &size)
	{
		try {
			size = (size_t)vfs.file_size(path);
			if (size == 0) return false;

			data = alloc.alloc(size);
			if (!data) return false;

			Readonly_file file(vfs, path);
			if (file.read(Byte_range_ptr((char *)data, size)) != size)
				return false;
			return true;
		} catch (...) {
			log("HermOS read failed: ", path);
			return false;
		}
	}

	struct Icon
	{
		char const *name;
		char const *path;
		void       *data { nullptr };
		size_t      size { 0 };
	};

	/* app kinds for the dynamic Cell launcher (spawned via the nested init) */
	enum App_kind { APP_NONE = 0, APP_TESTNIT, APP_TERMINAL, APP_FILES, APP_NETSURF, APP_W1_BROWSER,
	                APP_NOTES, APP_CALENDAR, APP_CLOCK, APP_CALCULATOR, APP_LYRA };
	static constexpr int MAX_APPS = 6;

	/*
	 * Step 1: the minimal Child_policy skeleton for spawning theme_engine
	 * as a CHILD of the desktop_builder. It forwards the child's environment
	 * sessions (RAM, PD, CPU, ROM, LOG, ...) to our parent and transfers the
	 * remaining PD quota to the child.
	 *
	 * Step 2: the child's "config" ROM is generated locally — the exact
	 * screen size is handed over as <config width height> root attributes.
	 *
	 * Pattern: repos/os/src/app/shim (the Genode child-relay template).
	 */
	struct Theme_config_producer : Dynamic_rom_session::Producer
	{
		int const _w, _h;

		void generate(Generator &xml) override
		{
			/* the screen-size hand-off: root attributes of <config> */
			xml.attribute("width",  _w);
			xml.attribute("height", _h);

			xml.node("libc", [&] () {
				xml.attribute("stdout", "/dev/log");
				xml.attribute("stderr", "/dev/log");
			});
			xml.node("vfs", [&] () {
				xml.node("dir", [&] () {
					xml.attribute("name", "dev");
					xml.node("log", [&] () { });
				});
				xml.node("dir", [&] () {
					xml.attribute("name", "themes");
					xml.node("dir", [&] () {
						xml.attribute("name", "default");
						xml.node("rom", [&] () {
							xml.attribute("name", "theme.hid");
						});
					});
				});
			});
		}

		Theme_config_producer(int w, int h) : Producer("config"), _w(w), _h(h) { }
	};

	struct Theme_child_policy : Genode::Child_policy
	{
		using Parent_service  = Registered<Genode::Parent_service>;
		using Parent_services = Registry<Parent_service>;

		Genode::Env  &_env;
		Genode::Heap  _heap { _env.ram(), _env.rm() };

		/* Step 2: the screen size handed to the child at spawn time */
		int const _w, _h;

		/* fixed quotas: the theme engine needs only its env + the libc.
		 * (The shim's forward-everything pattern starves a second child.) */
		Cap_quota const _cap_quota { 200 };
		Ram_quota const _ram_quota { 8 * 1024 * 1024 };

		Parent_services _parent_services { };
		Id_space<Parent::Server> _server_ids { };

		/* Step 2: the locally generated config ROM (the screen-size hand-off) */
		Theme_config_producer _config_producer { _w, _h };
		Dynamic_rom_session   _config_session { _env.ep().rpc_ep(), _env.ram(),
		                                        _env.rm(), _config_producer };
		Local_service<Dynamic_rom_session>::Single_session_factory
			_config_factory { _config_session };
		Local_service<Dynamic_rom_session> _config_service { _config_factory };

		Genode::Child _child { _env.rm(), _env.ep().rpc_ep(), *this };

		Service &_matching_service(Service::Name const &name)
		{
			/* populate the session-local parent service registry on demand */
			Service *service_ptr = nullptr;
			_parent_services.for_each([&] (Parent_service &s) {
				if (s.name() == name)
					service_ptr = &s; });

			if (service_ptr)
				return *service_ptr;

			return *new (_heap) Parent_service(_parent_services, _env, name);
		}

		char const *skip_name_prefix(char const *label, size_t const len)
		{
			/* strip the "<child name> -> " prefix */
			static char const prefix[] = "theme_engine -> ";
			size_t const plen = sizeof(prefix) - 1;
			if (len > plen && Genode::strcmp(prefix, label, plen) == 0)
				return label + plen;
			return label;
		}

		Theme_child_policy(Genode::Env &env, int w, int h)
		: _env(env), _w(w), _h(h) { }

		/****************************
		 ** Child-policy interface **
		 ****************************/

		Name name() const override { return "theme_engine"; }

		Binary_name binary_name() const override { return "theme_engine"; }

		Ram_allocator &session_md_ram() override { return _env.ram(); }

		Pd_account            &ref_account()           override { return _env.pd(); }
		Capability<Pd_account> ref_account_cap() const override { return _env.pd_session_cap(); }

		void init(Pd_session &pd, Pd_session_capability pd_cap) override
		{
			pd.ref_account(_env.pd_session_cap());
			ref_account().transfer_quota(pd_cap, _cap_quota);
			ref_account().transfer_quota(pd_cap, _ram_quota);
		}

		void _with_route(Service::Name     const &name,
		                 Session_label     const &label,
		                 With_route::Ft    const &fn,
		                 With_no_route::Ft const &) override
		{
			char const *const stripped = skip_name_prefix(label.string(),
			                                              label.length());

			/* Step 2: the child's "config" ROM is generated locally with the
			 * exact screen size; everything else relays to our parent */
			if (name == "ROM" && Genode::strcmp(stripped, "config") == 0) {
				fn(Route { .service = _config_service,
				           .label   = Session_label("config") });
				return;
			}

			fn(Route { .service = _matching_service(name),
			           .label   = Session_label(stripped) });
		}

		Id_space<Parent::Server> &server_id_space() override { return _server_ids; }
	};

	/*
	 * Step 5b: the agents_sidebar child policy. The same relay pattern as the
	 * theme child, with the explicit quotas ram=32M / caps=200. The child's
	 * Gui session also relays to the parent: the outer init routes it back
	 * to our own Gui service (the self-route added in the run script), where
	 * the Cell_root pins it to the theme's <sidebar> rectangle.
	 */
	struct Sidebar_child_policy : Genode::Child_policy
	{
		using Parent_service  = Registered<Genode::Parent_service>;
		using Parent_services = Registry<Parent_service>;

		Genode::Env  &_env;
		Genode::Heap  _heap { _env.ram(), _env.rm() };

		Cap_quota const _cap_quota { 200 };
		Ram_quota const _ram_quota { 32 * 1024 * 1024 };

		/* the child's Gui session is served LOCALLY by our own Cell_root
		 * (relaying it through the parent init deadlocks the entrypoint) */
		Local_service<Cell_session> _gui_service;

		Parent_services _parent_services { };
		Id_space<Parent::Server> _server_ids { };

		Genode::Child _child { _env.rm(), _env.ep().rpc_ep(), *this };

		Service &_matching_service(Service::Name const &name)
		{
			Service *service_ptr = nullptr;
			_parent_services.for_each([&] (Parent_service &s) {
				if (s.name() == name)
					service_ptr = &s; });

			if (service_ptr)
				return *service_ptr;

			return *new (_heap) Parent_service(_parent_services, _env, name);
		}

		char const *skip_name_prefix(char const *label, size_t const len)
		{
			static char const prefix[] = "agents_sidebar -> ";
			size_t const plen = sizeof(prefix) - 1;
			if (len > plen && Genode::strcmp(prefix, label, plen) == 0)
				return label + plen;
			return label;
		}

		Sidebar_child_policy(Genode::Env &env, Cell_root &gui_root)
		: _env(env), _gui_service(gui_root) { }

		/****************************
		 ** Child-policy interface **
		 ****************************/

		Name name() const override { return "agents_sidebar"; }

		Binary_name binary_name() const override { return "agents_sidebar"; }

		Ram_allocator &session_md_ram() override { return _env.ram(); }

		Pd_account            &ref_account()           override { return _env.pd(); }
		Capability<Pd_account> ref_account_cap() const override { return _env.pd_session_cap(); }

		void init(Pd_session &pd, Pd_session_capability pd_cap) override
		{
			pd.ref_account(_env.pd_session_cap());
			ref_account().transfer_quota(pd_cap, _cap_quota);
			ref_account().transfer_quota(pd_cap, _ram_quota);
		}

		void _with_route(Service::Name     const &name,
		                 Session_label     const &label,
		                 With_route::Ft    const &fn,
		                 With_no_route::Ft const &) override
		{
			char const *const stripped = skip_name_prefix(label.string(),
			                                              label.length());

			/* the Gui session is our own service (no parent round-trip);
			 * everything else relays to the parent */
			if (name == "Gui")
				fn(Route { .service = _gui_service,
				           .label   = Session_label(stripped) });
			else
				fn(Route { .service = _matching_service(name),
				           .label   = Session_label(stripped) });
		}

		Id_space<Parent::Server> &server_id_space() override { return _server_ids; }
	};


	struct Main
	{
		Main(Main const &)              = delete;
		Main &operator = (Main const &) = delete;

		/* Step 2: the per-slot decoration state. ACTIVE follows the focused
		 * slot; the PAUSED state overrides the border (see Step 3). Declared
		 * early because _win()'s signature takes it. */
		enum Cell_state { CELL_ACTIVE, CELL_INACTIVE, CELL_PAUSED };

		Env &_env;

		Framebuffer::Connection _fb { _env, Framebuffer::Mode { { 1024, 768 }, false } };

		Attached_dataspace _fb_ds { _env.rm(), _fb.dataspace() };

		Pixel *_px { _fb_ds.local_addr<Pixel>() };

		/* a graphics driver took over the screen: from now on the picture goes into other memory */
		Constructible<Attached_dataspace> _fb_ds_new { };
		bool _own_graphics { false };
		Signal_handler<Main> _fb_mode_sigh { _env.ep(), *this, &Main::_handle_fb_mode };

		void _handle_fb_mode()
		{
			Dataspace_capability const ds = _fb.dataspace();
			if (!ds.valid() || Dataspace_client(ds).size() < size_t(_w) * size_t(_h) * 4) return;
			_fb_ds_new.construct(_env.rm(), ds);
			_px = _fb_ds_new->local_addr<Pixel>();
			_own_graphics = true; _clean_valid = false;
			log("HermOS: a graphics driver has taken over the screen");
			_render();
		}

		int    _w   { 0 };
		int    _h   { 0 };

		/* modern stb renderers: font + PNG icons loaded from the /assets VFS */
		Genode::Heap  _asset_heap { _env.ram(), _env.rm() };

		/* the native VFS front-end (the <vfs> node in our config) replaces
		 * the libc open/read path. The config is applied in the constructor
		 * body (Node cannot be built from Node directly). */
		Attached_rom_dataspace _config { _env, "config" };
		Root_directory _vfs { _env, _asset_heap, Hermos::empty_vfs_config() };
		void         *_font_data { nullptr };
		size_t        _font_size { 0 };
		FontRenderer _font { };

		/* PNG icons (loaded from /assets) */
		Icon _icons[6] {
			{ "search", "/assets/icon_search.png" },
			{ "mic",    "/assets/icon_mic.png"    },
			{ "folder", "/assets/icon_folder.png" },
			{ "user",   "/assets/icon_user.png"   },
			{ "logo",   "/assets/logo.png"        },
			{ "leaf",   "/assets/icon_leaf.png"   },
		};

		/* Step 4: the cell-icon paths from the theme (the icons node) + the
		 * raw PNG bytes loaded from those paths */
		char _icon_close[64]    { "/assets/icon_close.png" };
		char _icon_minimize[64] { "/assets/icon_minimize.png" };
		char _icon_mic[64]      { "/assets/icon_mic.png" };
		char _icon_pause[64]    { "/assets/icon_pause.png" };

		struct Theme_icon { void *data { nullptr }; size_t size { 0 }; };
		Theme_icon _ti_close { }, _ti_minimize { }, _ti_mic { }, _ti_pause { };

		Icon *_find_icon(char const *name)
		{
			for (Icon &ic : _icons)
				if (Genode::strcmp(ic.name, name) == 0)
					return &ic;
			return nullptr;
		}

		/* the real wallpaper image, loaded from /assets/wallpaper.png and
		 * scaled to the screen at boot. Kept pristine in this buffer so the
		 * glassmorphism blur can sample the untouched wallpaper behind cells. */
		uint8_t *_wall_rgb { nullptr };   /* _w * _h * 3 bytes */

		/* ---- the immediate-mode scene (see scene.h) ---- */
		Scene::Fonts  _sfonts  { };
		Scene::Assets _sassets { };
		Scene::State  _sstate  { };
		Scene::Hits   _shits   { };
		uint32_t     *_scene_px   { nullptr };   /* cached composed frame */
		Pixel        *_back_px    { nullptr };   /* frame is composed here, then copied to the scanout in one go */
		bool          _scene_ready { false };
		bool          _scene_valid { false };
		unsigned      _scene_hash  { 0 };
		Genode::String<48> _sclock { };
		unsigned long _last_tick_ms { 0 };

		/* ---- what the desktop really knows (see _sync_sysinfo) ---- */
		Constructible<Attached_rom_dataspace> _platform_info { };
		/* the hardware cell's inventory (doc/HARDWARE.md); opened only with config hardware="yes" */
		bool _hardware_enabled { false };
		Constructible<Attached_rom_dataspace> _hardware_rom { };

		/*
		 * Network, the way Sculpt OS does it (doc/HARDWARE.md): the drivers subsystem runs the
		 * wired NIC driver and, with config wifi="yes", Genode's wifi driver; both are interfaces
		 * of the nic_router's uplink domain, which gets its address by DHCP. The desktop is the
		 * wifi driver's manager: it reads 'wifi_accesspoints' and 'wifi_state', and reports
		 * 'wifi_config' with at most one network (the README's "externally managed" mode).
		 * 'network_state' is the nic_router's state report (address, gateway, DNS, link state).
		 */
		bool _wifi_enabled { false };
		Constructible<Attached_rom_dataspace> _net_state_rom  { };
		/*
		 * Two radios: the built-in chip (driver 'wifi') and a USB stick ('usb_wifi'). Both scan, the
		 * user picks a network of either, and only the radio of that network ever gets it: two
		 * interfaces in the uplink domain would fight for its one address.
		 */
		enum { BUILT_IN = 0, STICK = 1, RADIOS = 2 };
		Constructible<Attached_rom_dataspace> _wifi_aps_rom[RADIOS]   { };
		Constructible<Attached_rom_dataspace> _wifi_state_rom[RADIOS] { };
		Constructible<Attached_rom_dataspace> _wifi_dev_rom[RADIOS]   { };   /* <devices><nic mac_address/>: a device is driven */
		bool     _radio_dev[RADIOS] { };
		int      _radio            { BUILT_IN };   /* the one that joins */
		bool     _wifi_dev         { false };      /* any of them */
		Constructible<Attached_rom_dataspace> _drv_log_rom { };    /* log_tap: the Wi-Fi driver's messages */
		Constructible<Attached_rom_dataspace> _drv_state_rom { };  /* drivers' init: RAM, caps, exit of each */
		char     _wifi_proc[96]    { "" };     /* the wifi driver process, as init reports it */
		bool     _wifi_proc_bad    { false };
		enum { DRV_LOG = 14 };
		char     _drv_log[DRV_LOG][100] { };
		int      _drv_log_count    { 0 };
		char     _chip_log[40][150] { };   /* the built-in Wi-Fi chip's driver: its first and last lines */
		int      _chip_log_count   { 0 };
		char     _audio_log[60][150] { };  /* the sound driver: chip, levels, headphone socket */
		int      _audio_log_count  { 0 };
		char     _wifi_join_pass[200] { "" };  /* encoded passphrase of the join, for the settings */
		bool     _wifi_saved       { true };

		/*
		 * The keys of the AIs for MyKee (System > AI), one per provider. Only the key of the chosen AI
		 * is reported to mykee_router, through secret_rom (not logged). Kept in the settings block.
		 */
		Reporter _mykee_key_report { _env, "mykee_key", "mykee_key", 512 };
		char     _keys[Ai::COUNT][200] { };
		int      _ai               { -1 };   /* who answers: index of the provider, -1: the local Shiro */
		int      _key_for          { 0 };    /* the provider whose key is being typed */
		unsigned _ai_test          { 0 };    /* number of the last key test, its result below */
		bool     _ai_testing       { false }, _ai_tested_ok { false };
		char     _ai_result[104]   { "" };
		int      _ai_row[Ai::COUNT] { };
		int      _ai_who_row       { -1 }, _ai_test_row { -1 };
		Constructible<Attached_rom_dataspace> _ai_state_rom { };

		/* an AI that is asked now: chosen, and with a key */
		bool        _ai_ready() const { return _ai >= 0 && _keys[_ai][0]; }
		char const *_ai_name()  const { return _ai_ready() ? Ai::providers[_ai].name : "Shiro"; }
		bool     _key_edit         { false };
		bool     _key_shown        { false };  /* Tab: the key can be read while it is typed */
		char     _key_buf[200]     { "" };
		unsigned _key_buf_len      { 0 };

		/*
		 * Settings block: the last 4 KiB of the installed GENODE partition (V10.7+ installs make
		 * it 3 GiB, the system's ext2 filesystem fills only its start; the filesystem's size is
		 * checked in its superblock before anything is written). "HERMOSSET1\n" + key=value lines,
		 * CRC-32 in the last 4 bytes. An update rewrites only the filesystem's range, so it stays.
		 */
		enum { SET_BYTES = 4096 };
		Genode::String<16> _set_disk { };
		uint64_t           _set_off  { 0 };
		/* keyboard layout: chosen in the installer or in System > Users, applied by event_to_input */
		Reporter _keyboard_report { _env, "keyboard", "keyboard" };
		unsigned _kbd     { 0 };
		/* sound volume in percent: Settings > Sound volume, applied by the mixer to both channels */
		Reporter _mixer_report { _env, "config", "mixer_config", 4096 };
		unsigned _volume  { 100 };

		void _volume_apply()
		{
			_mixer_report.enabled(true);
			(void)_mixer_report.generate([&] (Generator &g) {
				static char const *const ch[] = { "left", "right", "mic_left", "mic_right" };
				g.attribute("jitter_ms", 10);
				for (char const *c : ch)
					g.node("mix", [&] {
						g.attribute("name", c);
						g.node("play", [&] { g.attribute("label_suffix", c); }); });
				for (char const *c : ch)
					g.node("policy", [&] {
						g.attribute("label_suffix", c);
						g.attribute("record",    c);
						g.attribute("period_ms", 12);
						g.attribute("jitter_ms", 20);
						g.attribute("volume", c[0] == 'm' ? Genode::String<8>("1.0")
						                    : Genode::String<8>(_volume / 100, ".", _volume % 100 < 10 ? "0" : "", _volume % 100)); });
			});
		}

		/* the last step before the sound chip (in the sound driver): small speakers get no deep bass */
		Reporter _tone_report { _env, "config", "tone", 4096 };
		bool     _speaker_safe { true };
		Sound::Choice _eq { };

		/* the mouse on the page System > Sound; x, y: canvas */
		bool _sound_mouse(int x, int y, bool pressed)
		{
			Scene::WinRect const wr { float(_win_x(1)), float(_win_y(1)), float(_cell_w(1)), float(_cell_h(1)) };
			float cx, cy; Scene::system_point(wr, float(x), float(y), cx, cy);
			int &held = _sstate.sound.held;
			if (pressed) {
				Sound::Hit const h = Sound::hit(cx, cy); held = -1;
				switch (h.part) {
				case Sound::VOLUME:  held = 10; break;
				case Sound::BAND:    held = h.index; break;
				case Sound::PRESET:  _eq.take(h.index); _tone_apply(); _settings_save(); log("HermOS sound: ", Sound::presets[h.index].name); break;
				case Sound::SPEAKER: _speaker_safe = !_speaker_safe; _tone_apply(); _settings_save(); break;
				case Sound::NOTHING: return false;
				}
			}
			if (held == 10) { unsigned const v = unsigned(Sound::volume_at(cx)); if (v != _volume) { _volume = v; _volume_apply(); } }
			else if (held >= 0) { int const v = Sound::db_at(cy); signed char const was = _eq.db[held]; _eq.set(held, v); if (_eq.db[held] != was) _tone_apply(); }
			_fill_sys_page(); _dirty = true;
			return true;
		}
		void _sound_release()
		{
			if (_sstate.sound.held < 0) return;
			char eq[Sound::BANDS * 4 + 1]; _eq.write(eq); log("HermOS sound: volume ", _volume, ", equaliser ", (char const *)eq);
			_sstate.sound.held = -1; _settings_save(); _dirty = true;
		}

		void _tone_apply()
		{
			_tone_report.enabled(true);
			char eq[Sound::BANDS * 4 + 1]; _eq.write(eq);
			(void)_tone_report.generate([&] (Generator &g) { g.attribute("speaker", _speaker_safe ? "yes" : "no"); g.attribute("eq", (char const *)eq); });
		}

		/* the volume keys of a keyboard */
		void _volume_key(int by)
		{
			int const v = int(_volume) + by;
			_volume = unsigned(v < 0 ? 0 : v > 100 ? 100 : v);
			_volume_apply();
			_volume_changed = _timer.elapsed_ms();        /* saved when no more key comes */
			if (_sstate.sys_page == 10 || _sstate.sys_page == 5) _fill_sys_page();
			_dirty = true;
		}
		uint64_t _volume_changed { 0 };

		void _volume_step()
		{
			_volume = _volume >= 100 ? 0 : _volume + 10;
			log("HermOS: sound volume ", _volume, " %");
			_volume_apply();
		}
		int      _kbd_row { -1 };

		void _keyboard_apply()
		{
			_keyboard_report.enabled(true);
			(void)_keyboard_report.generate([&] (Generator &g) {
				g.attribute("layout", Keyboard::layouts[_kbd].id); });
		}

		void _keyboard_select(int step)
		{
			int const n = int(Keyboard::num_layouts);
			_kbd = unsigned((int(_kbd) + step + n) % n);
			_keyboard_apply();
			_dirty = true;
		}

		char _saved_ssid[100] { "" }, _saved_prot[8] { "" }, _saved_pass[200] { "" };
		int  _saved_radio        { 0 };
		bool _wifi_from_settings { false };   /* the join comes from the settings, not from a click */
		Constructible<Reporter>               _wifi_config[RADIOS] { };
		struct Wifi_ap { char ssid[100]; char prot[8]; unsigned quality; int radio; };   /* ssid as reported (\xNN encoded) */
		enum { MAX_APS = 6 };
		Wifi_ap  _aps[MAX_APS] { };
		int      _ap_count     { 0 };
		bool     _aps_known    { false };
		char     _wifi_state[16]   { "" };     /* connected | connecting | disconnected | "" */
		char     _wifi_cur[100]    { "" };     /* ssid of the state report */
		bool     _wifi_auth_fail   { false };
		char     _wifi_join[100]   { "" };     /* the network the desktop asked to join */
		char     _wifi_join_prot[8] { "" };
		bool     _wifi_edit        { false };  /* passphrase entry is open for _wifi_edit_ap */
		Wifi_ap  _wifi_edit_ap     { };
		char     _wifi_pass[64]    { "" };
		unsigned _wifi_pass_len    { 0 };
		char     _net_addr[24]     { "" };     /* uplink IPv4/prefix, "" while none */
		char     _net_gw[16]       { "" };
		char     _net_dns[16]      { "" };
		int      _net_wired_link   { -1 };     /* -1 no wired interface, 0 down, 1 up */
		int      _net_wifi_link    { -1 };
		int      _row_ap[11]       { };        /* Network page: row -> access point, -1 none */
		bool _preview     { false };   /* test images: all Cells open at the start (config: preview="yes") */
		bool _ai_waiting  { false };   /* a prompt was sent and no answer has come back yet */

		/* where a newly launched app Cell opens, in pixels (theme `appcell`) */
		struct App_cell { bool valid { false }; int x { 0 }, y { 0 }, w { 0 }, h { 0 }, cascade { 0 }; };
		App_cell _appcell { };

		void _draw_icon(char const *name, int cx, int cy)
		{
			/* geometric placeholders — no asset pipeline for complex icons yet */
			if (Genode::strcmp(name, "folder") == 0)
				_fill_rrect(cx - 12, cy - 8, 24, 16, 3, _accent_r, _accent_g, _accent_b);
			else if (Genode::strcmp(name, "leaf") == 0)
				_disc(cx, cy, 10, 80, 200, 100);
			else
				_disc(cx, cy, 9, 120, 140, 160);
		}

		/* input */
		Input::Connection _input { _env, "desktop_builder" };
		Signal_handler<Main> _input_sigh { _env.ep(), *this, &Main::_handle_input };

		/* Gui server (hosted Cells) */
		Signal_handler<Main> _render_sigh { _env.ep(), *this, &Main::_handle_render };
		Sliced_heap          _heap { _env.ram(), _env.rm() };
		Cell_root            _gui_root { _env, _heap, _render_sigh };

		/* installer: Block session to read the target disk's geometry */
		Allocator_avl                   _block_alloc { &_heap };
		Constructible<Block::Connection<>> _block { };
		void _block_signal() { }
		Io_signal_handler<Main> _block_sigh { _env.ep(), *this, &Main::_block_signal };

		/* ---- target disks (from the drivers' ahci/nvme reports) ----
		 *
		 * The installer only ever opens a Block session for a disk that one of
		 * the drivers has actually reported. A session for a missing device
		 * would be denied, and Genode's client library then sleeps forever,
		 * freezing the whole desktop. Each disk has a pre-declared policy
		 * label (ahci<port> / nvme0) in the drivers' configuration. */
		struct Disk
		{
			bool                nvme { false };
			Genode::String<16>  label { };
			Genode::String<64>  model { };
			uint64_t            block_count { 0 };
			unsigned            block_size  { 0 };
			bool                existing_known { false };   /* partition table read */
			Installer::Existing existing { };               /* what an install would erase */
			bool                layout_known { false };     /* partitions + free gaps (the planner's view) */
			Installer::Disk_layout layout { };

			uint64_t bytes() const { return block_count * block_size; }
		};
		enum { MAX_DISKS = 12 };
		Disk _disks[MAX_DISKS] { };
		int  _disk_count { 0 };
		int  _disk_sel   { 0 };

		Constructible<Attached_rom_dataspace> _ahci_ports { };
		Constructible<Attached_rom_dataspace> _nvme_ctrl  { };
		Signal_handler<Main> _disks_sigh { _env.ep(), *this, &Main::_handle_disks };
		Signal_handler<Main> _net_sigh { _env.ep(), *this, &Main::_handle_net };

		/* clears a buffer that held a passphrase (volatile: the compiler may not drop it) */
		static void _wipe(char *p, size_t n) { volatile char *v = p; while (n--) *v++ = 0; }

		/* an SSID as the wifi driver reports it, readable: \xNN sequences become the character
		 * (non-printable ones a '?') */
		static void _wifi_decode(char *dst, size_t n, char const *src)
		{
			size_t o = 0;
			auto hex = [] (char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
			                                : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
			for (size_t i = 0; src[i] && o + 1 < n; ) {
				if (src[i] == '\\' && src[i + 1] == 'x' && src[i + 2] && src[i + 3]
				 && hex(src[i + 2]) >= 0 && hex(src[i + 3]) >= 0) {
					int const v = hex(src[i + 2]) * 16 + hex(src[i + 3]);
					dst[o++] = (v >= 32 && v < 127) ? char(v) : '?';
					i += 4;
				} else dst[o++] = src[i++];
			}
			dst[o] = 0;
		}

		/* the driver's encoded notion for a passphrase: non-printable, '&', '"', '|', '\\' as \xNN */
		static void _wifi_encode(char *dst, size_t n, char const *src)
		{
			static char const hx[] = "0123456789abcdef";
			size_t o = 0;
			for (size_t i = 0; src[i]; ++i) {
				unsigned char const c = (unsigned char)src[i];
				bool const esc = c < 32 || c >= 127 || c == '&' || c == '"' || c == '|' || c == '\\';
				if (esc) {
					if (o + 5 > n) break;
					dst[o++] = '\\'; dst[o++] = 'x'; dst[o++] = hx[c >> 4]; dst[o++] = hx[c & 15];
				} else {
					if (o + 2 > n) break;
					dst[o++] = char(c);
				}
			}
			dst[o] = 0;
		}

		/* ask the wifi driver to join one network (or, with an empty ssid, to leave it) */
		void _wifi_report(int radio, char const *ssid, char const *prot, char const *pass)
		{
			char enc[200] { };
			_wifi_encode(enc, sizeof enc, pass);
			_wifi_report_enc(radio, ssid, prot, enc);
			_wipe(enc, sizeof enc);
		}

		/* same with the passphrase already in the driver's encoding (as the settings keep it) */
		void _wifi_report_enc(int radio, char const *ssid, char const *prot, char const *enc)
		{
			_radio = radio;
			_cpy(_wifi_join, sizeof _wifi_join, ssid);
			_cpy(_wifi_join_prot, sizeof _wifi_join_prot, prot);
			_cpy(_wifi_join_pass, sizeof _wifi_join_pass, enc);
			_wifi_saved = !ssid[0];
			_wifi_auth_fail = false;
			/* the other radio leaves its network first */
			_wifi_generate(1 - radio, "", "", "");
			_wifi_generate(radio, ssid, prot, enc);
			log("HermOS Wi-Fi: ", ssid[0] ? "joining a network" : "leaving the network",
			    radio == STICK ? " (USB stick)" : "");
		}

		/*
		 * The driver calls every failed handshake a wrong passphrase, also one that the router answered too late,
		 * and then never tries again (N97, V11.20: no network after the update, with the right passphrase). A
		 * network from the settings has worked before: leave it, wait, join again, every second time through
		 * the other radio if that one sees it.
		 */
		enum { WIFI_TRIES = 6 };
		unsigned _wifi_try { 0 };
		uint64_t _wifi_try_at { 0 };

		void _wifi_retry()
		{
			if (!Genode::strcmp(_wifi_state, "connected")) { _wifi_try = 0; _wifi_try_at = 0; return; }
			if (!_wifi_from_settings || !_wifi_auth_fail || !_wifi_join[0] || _wifi_try >= WIFI_TRIES) return;
			uint64_t const now = _timer.elapsed_ms();
			if (!_wifi_try_at) {
				_wifi_try_at = now + 3000 + 2000*_wifi_try;
				_wifi_generate(_radio, "", "", "");
				return;
			}
			if (now < _wifi_try_at) return;
			_wifi_try_at = 0; ++_wifi_try;
			int radio = _radio;
			if (!(_wifi_try % 2) && _radio_dev[1 - _radio])
				for (int i = 0; i < _ap_count; ++i)
					if (_aps[i].radio != _radio && !Genode::strcmp(_aps[i].ssid, _saved_ssid)) radio = 1 - _radio;
			log("HermOS Wi-Fi: try ", _wifi_try, " of ", (int)WIFI_TRIES, " with the stored network");
			_wifi_report_enc(radio, _saved_ssid, _saved_prot, _saved_pass);
			_wifi_saved = true;
			if (_sstate.sys_page == 3) _fill_sys_page();
			_dirty = true;
		}

		void _wifi_generate(int radio, char const *ssid, char const *prot, char const *enc)
		{
			if (!_wifi_config[radio].constructed()) return;
			(void)_wifi_config[radio]->generate([&] (Generator &g) {
				g.attribute("scan_interval", 10);
				g.attribute("update_quality_interval", 30);
				g.attribute("rfkill", "no");
				if (!ssid[0]) return;
				g.node("network", [&] {
					g.attribute("ssid", ssid);
					g.attribute("protection", prot[0] ? prot : "NONE");
					if (prot[0] && Genode::strcmp(prot, "NONE")) g.attribute("passphrase", enc);
				});
			});
		}

		void _handle_net()
		{
			/* nic_router: the uplink domain's address and each interface's link state */
			if (_net_state_rom.constructed()) {
				_net_state_rom->update();
				_net_addr[0] = _net_gw[0] = _net_dns[0] = 0;
				_net_wired_link = _net_wifi_link = -1;
				_net_state_rom->node().for_each_sub_node("domain", [&] (Node const &d) {
					if (d.attribute_value("name", Genode::String<16>()) != "uplink") return;
					_cpy(_net_addr, sizeof _net_addr, d.attribute_value("ipv4", Genode::String<24>()).string());
					if (!Genode::strcmp(_net_addr, "0.0.0.0", 7)) _net_addr[0] = 0;   /* the router's "none" */
					_cpy(_net_gw,   sizeof _net_gw,   d.attribute_value("gw",   Genode::String<16>()).string());
					bool dns_done = false;
					d.for_each_sub_node("dns", [&] (Node const &n) {
						if (dns_done) return; dns_done = true;
						_cpy(_net_dns, sizeof _net_dns, n.attribute_value("ip", Genode::String<16>()).string()); });
					d.for_each_sub_node("interface", [&] (Node const &i) {
						Genode::String<96> const label = i.attribute_value("label", Genode::String<96>());
						int const up = i.attribute_value("link_state", false) ? 1 : 0;
						char const *ls = label.string();
						bool wifi = false;
						for (size_t k = 0; ls[k]; ++k) if (!Genode::strcmp(ls + k, "wifi", 4)) wifi = true;
						if (wifi) _net_wifi_link = up; else _net_wired_link = up;
					});
				});
			}
			for (int radio = 0; radio < RADIOS; ++radio) {
				if (!_wifi_dev_rom[radio].constructed()) continue;
				_wifi_dev_rom[radio]->update();
				_radio_dev[radio] = false;
				_wifi_dev_rom[radio]->node().for_each_sub_node("nic", [&] (Node const &) { _radio_dev[radio] = true; });
			}
			_ap_count = 0; _aps_known = false;
			for (int radio = 0; radio < RADIOS; ++radio) {
				if (!_wifi_aps_rom[radio].constructed()) continue;
				_wifi_aps_rom[radio]->update();
				/* the driver keeps its last list when the stick is pulled out */
				if (radio == STICK && _wifi_dev_rom[radio].constructed() && !_radio_dev[radio]) continue;
				Node const n = _wifi_aps_rom[radio]->node();
				if (n.has_type("accesspoints")) _aps_known = true;
				/* strongest first, one row per SSID */
				n.for_each_sub_node("accesspoint", [&] (Node const &a) {
					Genode::String<100> const ssid = a.attribute_value("ssid", Genode::String<100>());
					if (!ssid.length() || ssid.length() <= 1) return;   /* hidden */
					unsigned const q = a.attribute_value("quality", 0U);
					int same = -1;
					for (int i = 0; i < _ap_count; ++i) if (_aps[i].radio == radio && !Genode::strcmp(_aps[i].ssid, ssid.string())) same = i;
					Wifi_ap ap { };
					_cpy(ap.ssid, sizeof ap.ssid, ssid.string());
					_cpy(ap.prot, sizeof ap.prot, a.attribute_value("protection", Genode::String<8>("NONE")).string());
					ap.quality = q; ap.radio = radio;
					if (same >= 0) { if (q > _aps[same].quality) _aps[same] = ap; return; }
					int pos = _ap_count;
					while (pos > 0 && _aps[pos - 1].quality < q) --pos;
					if (pos >= MAX_APS) return;
					for (int i = (_ap_count < MAX_APS ? _ap_count : MAX_APS - 1); i > pos; --i) _aps[i] = _aps[i - 1];
					_aps[pos] = ap;
					if (_ap_count < MAX_APS) ++_ap_count;
				});
			}
			_wifi_dev = _radio_dev[BUILT_IN] || _radio_dev[STICK];

			/* the stored network, but its radio is missing (stick unplugged): the other one sees it, so use that */
			if (_wifi_from_settings && _wifi_join[0] && !_radio_dev[_radio] && _radio_dev[1 - _radio])
				for (int i = 0; i < _ap_count; ++i)
					if (_aps[i].radio != _radio && !Genode::strcmp(_aps[i].ssid, _saved_ssid)) {
						_wifi_report_enc(1 - _radio, _saved_ssid, _saved_prot, _saved_pass);
						_wifi_saved = true;
						break;
					}

			if (_wifi_state_rom[_radio].constructed()) {
				_wifi_state_rom[_radio]->update();
				_wifi_state[0] = _wifi_cur[0] = 0;
				_wifi_state_rom[_radio]->node().with_optional_sub_node("accesspoint", [&] (Node const &a) {
					_cpy(_wifi_state, sizeof _wifi_state, a.attribute_value("state", Genode::String<16>()).string());
					_cpy(_wifi_cur, sizeof _wifi_cur, a.attribute_value("ssid", Genode::String<100>()).string());
					if (a.attribute_value("auth_failure", false)) _wifi_auth_fail = true;
				});
			}
			if (_drv_state_rom.constructed()) {
				_drv_state_rom->update();
				_wifi_proc[0] = 0; _wifi_proc_bad = false;
				_drv_state_rom->node().for_each_sub_node("child", [&] (Node const &c) {
					if (c.attribute_value("name", Genode::String<16>()) != (_radio == STICK || (_radio_dev[STICK] && !_radio_dev[BUILT_IN]) ? "usb_wifi" : "wifi")) return;
					Genode::String<16> ru, rq, rr, cu, cq, cr;
					c.with_optional_sub_node("ram", [&] (Node const &r) {
						ru = r.attribute_value("used",  Genode::String<16>());
						rq = r.attribute_value("quota", Genode::String<16>());
						rr = r.attribute_value("requested", Genode::String<16>()); });
					c.with_optional_sub_node("caps", [&] (Node const &r) {
						cu = r.attribute_value("used",  Genode::String<16>());
						cq = r.attribute_value("quota", Genode::String<16>());
						cr = r.attribute_value("requested", Genode::String<16>()); });
					Genode::String<96> v;
					if (c.has_attribute("exited")) {
						v = Genode::String<96>("stopped (exit code ", c.attribute_value("exited", 0L),
						                       "), RAM ", ru, " of ", rq, ", caps ", cu, " of ", cq);
						_wifi_proc_bad = true;
					} else if (rr.length() > 1 || cr.length() > 1) {
						v = Genode::String<96>("out of resources: wants RAM ", rr, " caps ", cr,
						                       " (has ", rq, " / ", cq, ")");
						_wifi_proc_bad = true;
					} else
						v = Genode::String<96>("running, RAM ", ru, " of ", rq, ", caps ", cu, " of ", cq);
					_cpy(_wifi_proc, sizeof _wifi_proc, v.string());
				});
			}
			if (_drv_log_rom.constructed()) {
				_drv_log_rom->update();
				int n = 0;
				/* the log holds every driver's lines (input help needs them); this page is about Wi-Fi */
				auto wifi_line = [&] (Node const &l) {
					Genode::String<16> const t = l.attribute_value("text", Genode::String<160>());
					return !Genode::strcmp(t.string(), "wifi: ", 6) || !Genode::strcmp(t.string(), "usb_wifi: ", 10); };
				_drv_log_rom->node().for_each_sub_node("important", [&] (Node const &l) { if (wifi_line(l)) ++n; });
				int const skip = n > DRV_LOG ? n - DRV_LOG : 0;
				_chip_log_count = 0;
				_drv_log_rom->node().for_each_sub_node("wifi", [&] (Node const &l) {
					if (_chip_log_count < 40)
						_cpy(_chip_log[_chip_log_count++], sizeof _chip_log[0], l.attribute_value("text", Genode::String<150>()).string()); });
				_audio_log_count = 0;
				_drv_log_rom->node().for_each_sub_node("audio", [&] (Node const &l) {
					if (_audio_log_count < 60)
						_cpy(_audio_log[_audio_log_count++], sizeof _audio_log[0], l.attribute_value("text", Genode::String<150>()).string()); });
				int i = 0; _drv_log_count = 0;
				_drv_log_rom->node().for_each_sub_node("important", [&] (Node const &l) {
					if (!wifi_line(l) || i++ < skip) return;
					_cpy(_drv_log[_drv_log_count++], sizeof _drv_log[0],
					     l.attribute_value("text", Genode::String<160>()).string());
				});
			}
			/* a network joined with a passphrase: keep it for the next start */
			if (!_wifi_saved && !Genode::strcmp(_wifi_state, "connected") && _wifi_join[0]
			 && !Genode::strcmp(_wifi_cur, _wifi_join)) {
				_wifi_saved = true;
				_cpy(_saved_ssid, sizeof _saved_ssid, _wifi_join);
				_cpy(_saved_prot, sizeof _saved_prot, _wifi_join_prot);
				_cpy(_saved_pass, sizeof _saved_pass, _wifi_join_pass);
				_saved_radio = _radio;
				_settings_save();
			}
			if (_sstate.sys_page == 3 || _sstate.sys_page == 8) _fill_sys_page();
			_dirty = true;
		}

		/* ---- settings block (see _set_off) ---- */
		static uint32_t _le32(uint8_t const *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

		/* offset of the settings block on the disk that is open now, or 0 */
		uint64_t _settings_locate()
		{
			Installer::PartInfo g;
			if (!Installer::find_partition(_inst_io, "GENODE", g) || !g.found) return 0;
			if (g.bytes() < (2ull << 30)) { log("HermOS settings: system partition too small (installed before V10.7)"); return 0; }
			static uint8_t sb[1024];
			if (!_inst_io.read(_inst_io.ctx, g.first * 512 + 1024, sb, sizeof sb)) return 0;
			/* the block at the end of area A serves both system areas; during an update A can be empty */
			Installer::PartInfo b;
			if (Installer::find_partition(_inst_io, "GENODE-B", b) && b.found && g.bytes() >= Installer::SYS_RESERVE)
				return (g.last + 1) * 512 - SET_BYTES;
			if (sb[56] != 0x53 || sb[57] != 0xEF) { log("HermOS settings: system partition is not ext2"); return 0; }
			uint32_t const lbs = _le32(sb + 24);
			if (lbs > 6) return 0;
			uint64_t const fs_bytes = (uint64_t)_le32(sb + 4) * (1024ull << lbs);
			uint64_t const off = (g.last + 1) * 512 - SET_BYTES;
			if (g.first * 512 + fs_bytes > off) { log("HermOS settings: no room after the filesystem"); return 0; }
			return off;
		}

		void _settings_scan(Genode::String<16> const &label)
		{
			uint64_t const off = _settings_locate();
			if (!off) return;
			_set_disk = label; _set_off = off;

			static uint8_t buf[SET_BYTES];
			if (!_inst_io.read(_inst_io.ctx, off, buf, SET_BYTES)) return;
			if (Genode::strcmp((char const *)buf, "HERMOSSET1\n", 11)
			 || Installer::crc32(buf, SET_BYTES - 4) != _le32(buf + SET_BYTES - 4)) {
				log("HermOS settings: none stored yet"); return; }
			buf[SET_BYTES - 5] = 0;
			char const *line = (char const *)buf + 11;
			bool ai_named = false;
			while (*line) {
				char const *eq = line; while (*eq && *eq != '=' && *eq != '\n') ++eq;
				char const *nl = eq;   while (*nl && *nl != '\n') ++nl;
				if (*eq == '=') {
					char val[200] { }; size_t const n = Genode::min((size_t)(nl - eq - 1), sizeof val - 1);
					Genode::memcpy(val, eq + 1, n); val[n] = 0;
					auto is = [&] (char const *k) { return (size_t)(eq - line) == Genode::strlen(k) && !Genode::strcmp(line, k, eq - line); };
					if (is("key"))  { _cpy(_keys[_claude()], sizeof _keys[0], val); if (val[0] && !ai_named) _ai = _claude(); }   /* up to V11.20 */
					if (is("ai"))   { _ai = Ai::index_of(val); ai_named = true; }
					for (int i = 0; i < Ai::COUNT; ++i)
						if (is(Genode::String<24>("key-", Ai::providers[i].id).string())) _cpy(_keys[i], sizeof _keys[i], val);
					if (is("ssid")) _cpy(_saved_ssid, sizeof _saved_ssid, val);
					if (is("prot")) _cpy(_saved_prot, sizeof _saved_prot, val);
					if (is("pass")) _cpy(_saved_pass, sizeof _saved_pass, val);
					if (is("radio")) _saved_radio = val[0] == '1' ? STICK : BUILT_IN;
					if (is("kbd"))  _kbd = Keyboard::index_of(val);
					if (is("tz"))   _zone = Zone::index_of(val);
					if (is("look")) _look.read(val);
					if (is("two"))  _two_there = val[0] == '1';
					if (is("agents")) _hermes_saved = val[0] == '1';
					if (is("spk"))  _speaker_safe = val[0] != '0';
					if (is("eq"))   _eq.read(val);
					if (is("vol"))  { unsigned v = 100; Genode::ascii_to(val, v); _volume = Genode::min(100u, v); }
					_wipe(val, sizeof val);
				}
				line = *nl ? nl + 1 : nl;
			}
			_wipe((char *)buf, SET_BYTES);
			_look_apply();
			log("HermOS settings: loaded (", _ai_ready() ? "AI key" : "no AI key", _saved_ssid[0] ? ", a Wi-Fi network" : "", ")");
		}

		static int _claude() { return Ai::index_of("claude"); }

		char _eq_buf[Sound::BANDS * 4 + 1] { };
		char const *_eq_text() { _eq.write(_eq_buf); return _eq_buf; }

		bool _settings_save()
		{
			if (!_set_off || _block.constructed()) return false;
			static uint8_t buf[SET_BYTES];
			_wipe((char *)buf, sizeof buf);
			/* "key=" stays the Claude key: an older version next to this one reads the same block */
			Genode::String<2600> const text("HERMOSSET1\n", "key=", (char const *)_keys[_claude()], "\nai=", _ai >= 0 ? Ai::providers[_ai].id : "shiro", "\nssid=", (char const *)_saved_ssid,
			                               "\nprot=", (char const *)_saved_prot, "\npass=", (char const *)_saved_pass,
			                               "\nradio=", _saved_radio, "\nkbd=", Keyboard::layouts[_kbd].id,
			                               "\nvol=", _volume, "\nspk=", _speaker_safe ? 1 : 0, "\neq=", (char const *)_eq_text(), "\nagents=", _hermes_saved ? 1 : 0, "\ntwo=", _two_there ? 1 : 0,
			                               "\nlook=", Genode::String<24>(_look.colour, ",", _look.wall, ",", _look.glow, ",", _look.line), "\ntz=", Zone::list[_zone].id, "\n");
			_cpy((char *)buf, SET_BYTES - 8, text.string());
			{
				size_t n = Genode::strlen((char const *)buf);
				for (int i = 0; i < Ai::COUNT; ++i) if (i != _claude() && _keys[i][0]) {
					Genode::String<240> const k("key-", Ai::providers[i].id, "=", (char const *)_keys[i], "\n");
					_cpy((char *)buf + n, SET_BYTES - 8 - n, k.string()); n = Genode::strlen((char const *)buf);
				}
			}
			_settings_seal(buf);
			bool ok = false;
			try {
				_block.construct(_env, &_block_alloc, 256 * 1024, Genode::Session_label(_set_disk.string()));
				_block->sigh(_block_sigh);
				_blk_info = _block->info();
				ok = _inst_io.write(_inst_io.ctx, _set_off, buf, SET_BYTES);
				_block.destruct();
			} catch (...) { if (_block.constructed()) _block.destruct(); }
			_wipe((char *)buf, SET_BYTES);
			log("HermOS settings: ", ok ? "saved" : "could not be saved");
			return ok;
		}

		static void _settings_seal(uint8_t *buf)
		{
			uint32_t const crc = Installer::crc32(buf, SET_BYTES - 4);
			for (int i = 0; i < 4; ++i) buf[SET_BYTES - 4 + i] = uint8_t(crc >> (8 * i));
		}

		/*
		 * After an installation, with the target disk still open: write the keyboard layout into
		 * the settings block of the new system. An update keeps the other stored settings.
		 */
		void _settings_after_install()
		{
			Genode::String<16> const label = _disks[_disk_sel].label;
			bool const update = _where_count > 0 && _where[_where_sel].kind == Where::UPDATE;
			uint64_t const off = _settings_locate();

			/* the block found at the start may be gone or have moved: never write to the old place */
			if (_set_off && _set_disk == label) _set_off = 0;
			if (!off) { log("HermOS settings: keyboard layout not stored on the new system"); return; }

			static uint8_t old[SET_BYTES], buf[SET_BYTES];
			_wipe((char *)buf, SET_BYTES);
			size_t n = 0;
			auto put = [&] (char const *s, size_t len) {
				if (n + len < SET_BYTES - 8) { Genode::memcpy(buf + n, s, len); n += len; } };
			put("HERMOSSET1\n", 11);
			if (update && _inst_io.read(_inst_io.ctx, off, old, SET_BYTES)
			 && !Genode::strcmp((char const *)old, "HERMOSSET1\n", 11)
			 && Installer::crc32(old, SET_BYTES - 4) == _le32(old + SET_BYTES - 4)) {
				old[SET_BYTES - 5] = 0;
				for (char const *l = (char const *)old + 11; *l; ) {
					char const *nl = l; while (*nl && *nl != '\n') ++nl;
					if (Genode::strcmp(l, "kbd=", 4)) { put(l, size_t(nl - l)); put("\n", 1); }
					l = *nl ? nl + 1 : nl;
				}
			}
			put("kbd=", 4); put(Keyboard::layouts[_kbd].id, Genode::strlen(Keyboard::layouts[_kbd].id)); put("\n", 1);
			_settings_seal(buf);
			bool const ok = _inst_io.write(_inst_io.ctx, off, buf, SET_BYTES);
			if (ok) { _set_disk = label; _set_off = off; }
			_wipe((char *)old, SET_BYTES); _wipe((char *)buf, SET_BYTES);
			log("HermOS settings: keyboard layout '", Keyboard::layouts[_kbd].id, "' ", ok ? "stored" : "could not be stored", " on the new system");
		}

		/* hand the stored key to MyKee and rejoin the stored network */
		void _apply_settings()
		{
			_mykee_key_report.enabled(true);
			(void)_mykee_key_report.generate([&] (Generator &g) {
				g.attribute("ai", _ai >= 0 ? Ai::providers[_ai].id : "shiro");
				if (_ai_ready()) g.attribute("key", (char const *)_keys[_ai]);
				if (_ai_test)    g.attribute("test", _ai_test); });
			_keyboard_apply();
			if (_audio_enabled()) { _volume_apply(); _tone_apply(); }
			if (_saved_ssid[0] && _wifi_config[_saved_radio].constructed() && !_wifi_join[0]) {
				_wifi_report_enc(_saved_radio, _saved_ssid, _saved_prot, _saved_pass);
				_wifi_from_settings = true;
				_wifi_saved = true;
			}
		}


		void _add_disk(bool nvme, char const *label, char const *model, uint64_t count, unsigned bs)
		{
			if (_disk_count >= MAX_DISKS) return;
			Disk &d = _disks[_disk_count++];
			d.nvme = nvme; d.label = label; d.model = model; d.block_count = count; d.block_size = bs;
		}

		void _handle_disks()
		{
			if (_ahci_ports.constructed()) _ahci_ports->update();
			if (_nvme_ctrl.constructed())  _nvme_ctrl->update();

			Genode::String<16> const prev = (_disk_count > 0 && _disk_sel < _disk_count)
			                              ? _disks[_disk_sel].label : Genode::String<16>();
			_disk_count = 0;

			if (_ahci_ports.constructed())
				_ahci_ports->node().for_each_sub_node("port", [&] (Node const &port) {
					if (port.attribute_value("type", Genode::String<8>()) != "ATA") return;
					unsigned const num = port.attribute_value("num", 0u);
					Genode::String<16> const label("ahci", num);
					_add_disk(false, label.string(),
					          port.attribute_value("model", Genode::String<64>("SATA disk")).string(),
					          port.attribute_value("block_count", (uint64_t)0),
					          port.attribute_value("block_size", 0u));
				});

			if (_nvme_ctrl.constructed())
				_nvme_ctrl->node().with_optional_sub_node("namespace", [&] (Node const &ns) {
					Genode::String<64> const model =
						_nvme_ctrl->node().attribute_value("model", Genode::String<64>("NVMe disk"));
					_add_disk(true, "nvme0", model.string(),
					          ns.attribute_value("block_count", (uint64_t)0),
					          ns.attribute_value("block_size", 0u));
				});

			/* keep the same disk selected when the list changes */
			_disk_sel = 0;
			for (int i = 0; i < _disk_count; ++i)
				if (_disks[i].label == prev) _disk_sel = i;
			_scan_data_partition();
			_select_disk(_disk_sel);      /* after the scan: the choices come from each disk's GPT */
			log("HermOS installer: ", _disk_count, " installable disk(s) found");
			for (int i = 0; i < _disk_count; ++i)
				log("  ", _disks[i].label.string(), ": ", _disks[i].model.string(), ", ",
				    (unsigned)(_disks[i].bytes() / (1024ull * 1024 * 1024)), " GB, ",
				    _disks[i].block_size, " B/sector");
			_dirty = true;
		}

		/* ---- where on the selected disk HermOS goes (the installation planner's choice) ----
		 * Free space and replacing one partition keep every other partition of the disk;
		 * "whole disk" erases it. The options come from the disk's GPT as read when the disks
		 * were scanned; the executor reads the GPT again right before writing and refuses if
		 * it changed (Installer::Job::_read_existing_gpt). */
		struct Where
		{
			enum Kind { UPDATE, FREE, REPLACE, ERASE } kind { ERASE };
			bool     blocked { false };           /* UPDATE: the installed system partition is too small */
			uint64_t first { 0 }, last { 0 };     /* LBAs of the region (FREE, REPLACE) */
			uint32_t entry { 0 };                 /* REPLACE: 1-based GPT entry */
			char     name[37] { };                /* REPLACE: the partition's name */
			uint64_t bytes() const { return (last - first + 1) * 512; }
		};
		enum { MAX_WHERE = 10 };
		Where    _where[MAX_WHERE] { };
		int      _where_count { 0 }, _where_sel { 0 };
		static constexpr uint64_t MIN_REGION = 5ull << 30;   /* 5 GiB: boot, the 3 GiB system reserve, a useful data partition */

		void _build_where()
		{
			_where_count = 0; _where_sel = 0;
			if (_disk_count == 0) return;
			Disk const &d = _disks[_disk_sel];
			if (d.block_size != 512) return;
			Installer::Disk_layout const &l = d.layout;
			/* an installed HermOS on this disk: updating it (keeping the data partition) comes first */
			if (d.layout_known && l.gpt) {
				auto named = [&] (char const *n) -> Installer::Disk_layout::Part const * {
					for (unsigned i = 0; i < l.part_count; ++i)
						if (!Genode::strcmp(l.parts[i].name, n)) return &l.parts[i];
					return nullptr; };
				auto const *esp = named("GRUB2"), *sys = named("GENODE"), *data = named("HERMOS-DATA");
				if (esp && sys && data) {
					Where &w = _where[_where_count++];
					w.kind = Where::UPDATE; w.first = sys->first; w.last = sys->last;
					uint8_t const *pl = _system_img.local_addr<uint8_t>();
					size_t  const ps  = _system_img.size();
					uint64_t const need_sys = Installer::payload_part_sectors(pl, ps, "GENODE");
					uint64_t const need_esp = Installer::payload_part_sectors(pl, ps, "GRUB2");
					w.blocked = !need_sys || need_sys > sys->last - sys->first + 1
					         || !need_esp || need_esp > esp->last - esp->first + 1;
				}
			}
			if (d.layout_known && l.gpt && l.usable_for_alongside) {
				for (unsigned i = 0; i < l.gap_count && _where_count < MAX_WHERE - 1; ++i) {
					if (l.gaps[i].bytes() < MIN_REGION) continue;
					Where &w = _where[_where_count++];
					w.kind = Where::FREE; w.first = l.gaps[i].first; w.last = l.gaps[i].last;
				}
				for (unsigned i = 0; i < l.part_count && _where_count < MAX_WHERE - 1; ++i) {
					auto const &p = l.parts[i];
					if (p.esp || p.msr || p.bytes() < MIN_REGION) continue;   /* never offer the boot or reserved ones */
					Where &w = _where[_where_count++];
					w.kind = Where::REPLACE; w.first = p.first; w.last = p.last; w.entry = p.entry;
					Genode::copy_cstring(w.name, p.name, sizeof w.name);
				}
			}
			Where &e = _where[_where_count++];
			e.kind = Where::ERASE;
		}

		/* two system areas, so that HermOS can update itself, if 4 GiB stay for the files (installer_disk.h) */
		static unsigned _system_areas(uint64_t bytes) { return bytes > 2 * Installer::SYS_RESERVE + (4ull << 30) + (256ull << 20) ? 2 : 1; }

		/* capacity limit of the chosen place: whole disk = disk minus 1 MiB in front, the boot
		 * partitions and the backup GPT; a region = its size minus the boot and system copy */
		void _select_where(int i)
		{
			if (_where_count == 0) { _where_sel = 0; _max_gb = 0; return; }
			_where_sel = i < 0 ? _where_count - 1 : (i >= _where_count ? 0 : i);
			Where const &w = _where[_where_sel];
			uint64_t usable = 0;
			if (w.kind == Where::ERASE) {
				uint64_t const bytes = _disks[_disk_sel].bytes();
				uint64_t const reserve = _system_areas(bytes) * Installer::SYS_RESERVE + 210ull * 1024 * 1024;
				usable = bytes > reserve ? bytes - reserve : 0;
			} else if (w.kind == Where::UPDATE) {
				usable = 1ull << 30;                         /* not used: the data partition stays */
			} else {
				uint64_t const reserve = _system_areas(w.bytes()) * Installer::SYS_RESERVE + 8ull * 1024 * 1024;
				usable = w.bytes() > reserve ? w.bytes() - reserve : 0;
			}
			_max_gb   = usable / (1024ull * 1024 * 1024);
			_alloc_gb = _max_gb;
		}

		void _select_disk(int i)
		{
			if (_disk_count == 0) { _disk_sel = 0; _max_gb = 0; _where_count = 0; return; }
			_disk_sel = i < 0 ? _disk_count - 1 : (i >= _disk_count ? 0 : i);
			_build_where();
			_select_where(0);
		}

		/* The ROM "hermos-system.img" is the system image the installer copies to
		 * disk: a complete GPT disk image of this very system. Images built
		 * without a payload carry a short stub instead. */
		bool _payload_ok() const
		{
			if (_system_img.size() < (1u << 20)) return false;
			char const *p = _system_img.local_addr<char>() + 512;
			char const sig[8] = { 'E','F','I',' ','P','A','R','T' };
			for (int i = 0; i < 8; ++i) if (p[i] != sig[i]) return false;
			return true;
		}

		/* the installer's disk layout code addresses the disk in 512-byte sectors */
		bool _install_ready() const
		{
			if (_where_count > 0 && _where[_where_sel].kind == Where::UPDATE && _where[_where_sel].blocked) return false;
			return _payload_ok() && _disk_count > 0 && _disks[_disk_sel].block_size == 512 && _max_gb >= 1;
		}

		/* Connect the Block session of the selected disk (on install start). */
		bool _connect_block()
		{
			if (_block.constructed()) return true;
			if (!_install_ready()) return false;
			Disk const &d = _disks[_disk_sel];
			log("HermOS block: connecting to ", d.label.string(), " (", d.model.string(), ")");
			try {
				_block.construct(_env, &_block_alloc, 4 * 1024 * 1024,
				                 Genode::Session_label(d.label.string()));
				_block->sigh(_block_sigh);
				_blk_info = _block->info();
				{ unsigned long const bsz = _blk_info.block_size, bcn = _blk_info.block_count; log("HermOS block: block_size=", bsz, " block_count=", bcn); }
				return _blk_info.block_size == 512 && _blk_info.block_count == d.block_count;
			} catch (...) {
				log("HermOS block: connecting to ", d.label.string(), " failed");
				return false;
			}
		}

		/* ---- the persistent data partition (HERMOS-DATA, written by the installer) ----
		 * Found by name in the GPT of every reported disk; nothing here knows which
		 * disk or port it is on. The scan opens one short-lived Block session per
		 * disk, only for disks the drivers have reported. */
		Genode::String<16> _data_label { };      /* "ahci1", "nvme0", ... empty = none */
		Genode::String<64> _data_model { };
		unsigned           _data_part  { 0 };
		bool               _data_hold  { false };  /* data services released while the installer writes disks */
		uint64_t           _install_go_ms { 0 };   /* installer waits until the data services are gone */
		uint64_t           _data_bytes { 0 };

		void _scan_data_partition()
		{
			_data_label = ""; _data_model = ""; _data_part = 0; _data_bytes = 0;
			if (_block.constructed()) return;                  /* the installer owns a disk right now */
			/* every disk once: also note what is on it, so the installer can say what
			 * it would erase (the first HERMOS-DATA found becomes /home) */
			for (int i = 0; i < _disk_count; ++i) {
				Disk &d = _disks[i];
				d.existing_known = false;
				if (d.block_size != 512) continue;
				try {
					_block.construct(_env, &_block_alloc, 256 * 1024, Genode::Session_label(d.label.string()));
					_block->sigh(_block_sigh);       /* without this the I/O acknowledgement never arrives */
					_blk_info = _block->info();
					d.existing_known = Installer::existing_partitions(_inst_io, d.existing);
					d.layout_known   = Installer::scan_disk(_inst_io, _blk_info.block_count, d.layout);
					Installer::PartInfo pi;
					/* a look-only image (--hermos-allow-install no) leaves an installed HermOS alone: no files, no settings */
					bool const gpt = _blk_info.writeable && !_data_part && Installer::find_partition(_inst_io, "HERMOS-DATA", pi);
					if (!_blk_info.writeable) log("HermOS disk ", d.label.string(), ": locked by the driver, nothing can be written");
					if (gpt && pi.found && !_set_off) _settings_scan(d.label);
					if (gpt && pi.found) _areas_scan();
					_block.destruct();
					if (d.existing_known)
						log("HermOS disk ", d.label.string(), ": ", d.existing.count, " partition(s)",
						    d.existing.names[0] ? " - " : "", (char const *)d.existing.names);
					if (gpt && pi.found) {
						_data_label = d.label; _data_model = d.model;
						_data_part = pi.number; _data_bytes = pi.bytes();
						log("HermOS data partition: ", d.label.string(), " partition ", pi.number,
						    " (", (unsigned)(pi.bytes() >> 20), " MiB) on ", d.model.string());
					}
				} catch (...) {
					if (_block.constructed()) _block.destruct();
					log("HermOS data partition: could not read the GPT of ", d.label.string());
				}
			}
			if (!_data_part) log("HermOS data partition: none found, /home stays in RAM");
			_apply_settings();
			if (_hermes_saved) _hermes_start();
		}

		/* ---- online update (updates.h, V11.15) ----
		 * The person clicks, three programs work: update_load fetches the file into the folder
		 * Updates, update_write writes it into the system area that is not running and reads it
		 * back, update_switch tells GRUB to try that area once. All of them run in "apps". */
		Updates::Step  _upd         { Updates::IDLE };
		Updates::Info  _upd_info    { };
		Updates::State _upd_state   { };
		char           _upd_error[24] { };
		unsigned       _upd_run     { 0 };       /* reports of earlier starts are ignored */
		bool           _upd_fresh   { false };   /* throw the damaged download away */
		bool           _upd_complete { false };  /* the changes did not fit: load the complete system */
		bool _upd_small() const { return _upd_info.valid && _upd_info.small.valid && !_upd_complete; }
		uint64_t _upd_load_size() const { return _upd_small() ? _upd_info.small.size : _upd_info.size; }
		bool           _upd_failed_start { false };   /* the last update did not come up */
		int            _upd_row     { -1 };
		/* HermOS 12 (Genode's own kernel) next to HermOS 11: it lies in the area that is not in use and
		 * starts only when chosen; what starts by itself stays HermOS 11 */
		static constexpr unsigned TWELVE = 12000;
		int            _two_row     { -1 };
		bool           _two_job     { false };   /* the steps below are about HermOS 12, not an update */
		bool           _two_there   { false };   /* it lies in the other area (settings: two=1) */
		bool _is_twelve()
		{
			if (!_platform_info.constructed()) { try { _platform_info.construct(_env, "platform_info"); } catch (...) { return false; } }
			bool hw = false;
			_platform_info->node().with_optional_sub_node("kernel", [&] (Node const &k) {
				hw = k.attribute_value("name", Genode::String<16>("")) == "hw"; });
			return hw;
		}
		Installer::Grub_env _areas  { };         /* a, b: partition numbers, 0: installed without areas */
		uint32_t       _part_boot   { 0 };
		uint64_t       _area_bytes  { 0 };
		Constructible<Attached_rom_dataspace> _upd_info_rom { }, _upd_state_rom { };
		Signal_handler<Main> _upd_sigh { _env.ep(), *this, &Main::_handle_update };
		Signal_handler<Main> _ai_state_sigh { _env.ep(), *this, &Main::_handle_ai_state };

		bool _upd_works() const { return _upd == Updates::LOOK || _upd == Updates::LOAD || _upd == Updates::INSTALL || _upd == Updates::SWITCH; }
		bool _upd_needs_disk() const { return _upd == Updates::LOAD || _upd == Updates::INSTALL || _upd == Updates::SWITCH; }
		bool _upd_possible() const { return _areas.a && _areas.b && _areas.booted && _areas.active == _areas.booted && _data_part; }

		/* on the open disk, at every start from a disk: this desktop runs, so the area that GRUB
		 * started becomes the one that starts from now on. Never from a USB stick. */
		void _areas_scan()
		{
			_areas = Installer::Grub_env(); _part_boot = 0;
			if (_payload_ok()) return;
			Installer::PartInfo esp, a, b;
			if (!Installer::find_partition(_inst_io, "GRUB2", esp) || !esp.found
			 || !Installer::find_partition(_inst_io, "GENODE", a) || !a.found
			 || !Installer::find_partition(_inst_io, "GENODE-B", b) || !b.found) {
				log("HermOS update: this installation has one system area"); return; }

			static uint8_t buf[64*1024], check[Installer::ENV_SIZE];
			uint64_t at = 0;
			uint64_t const end = Genode::min(esp.bytes(), (uint64_t)(256u << 20)) & ~uint64_t(sizeof buf - 1);
			for (uint64_t off = 0; !at && off < end; off += sizeof buf) {
				if (!_inst_io.read(_inst_io.ctx, esp.first * 512 + off, buf, sizeof buf)) break;
				for (size_t i = 0; i + Installer::ENV_SIZE <= sizeof buf; i += 512)
					if (Installer::is_grubenv(buf + i)) { at = esp.first * 512 + off + i; break; }
			}
			Installer::Grub_env env;
			if (!at || !_inst_io.read(_inst_io.ctx, at, buf, Installer::ENV_SIZE) || !env.read_from(buf)
			 || env.a != a.number || env.b != b.number || !env.booted) {
				log("HermOS update: no usable start settings on the boot partition"); return; }

			_upd_failed_start = (env.pending && env.pending != env.booted) || env.fell;
			bool const was_update = env.pending == env.booted;
			if ((env.active != env.booted && !_is_twelve()) || env.pending || env.trying || env.starting || env.fell) {
				Installer::Grub_env now = env;
				if (!_is_twelve()) now.active = env.booted;   /* HermOS 12 is only a guest beside HermOS 11 */
				now.pending = now.trying = 0;   /* write_to leaves starting and fell out */
				now.write_to(buf);
				if (_inst_io.write(_inst_io.ctx, at, buf, Installer::ENV_SIZE)
				 && _inst_io.read(_inst_io.ctx, at, check, Installer::ENV_SIZE)
				 && !Genode::memcmp(buf, check, Installer::ENV_SIZE)) env = now;
			}
			_areas = env; _part_boot = esp.number;
			_area_bytes = Genode::min(a.bytes(), b.bytes()) - SET_BYTES;
			log("HermOS update: running from area ", Genode::Char(env.booted), was_update ? ", the update came up" : "",
			    env.fell ? ", the other area failed twice" : _upd_failed_start ? ", the updated system did not come up" : "",
			    env.active == env.booted ? "" : _is_twelve() ? ", only this once" : ", start settings could not be written");
		}

		void _upd_start(Updates::Step step)
		{
			_upd = step; ++_upd_run; _upd_state = Updates::State(); _upd_error[0] = 0;
			log("HermOS update: step ", (int)step, " run ", _upd_run);
			_emit_apps_config();
			if (_sstate.sys_page == 7) _fill_sys_page();
			_dirty = true;
		}

		void _upd_end(Updates::Step step, char const *error)
		{
			_upd = step; _cpy(_upd_error, sizeof _upd_error, error);
			log("HermOS update: ", step == Updates::FAILED ? "failed: " : "ended ", error);
			_emit_apps_config();
		}

		/* a click on the action row of the Updates page */
		void _upd_click()
		{
			switch (_upd) {
			case Updates::IDLE: case Updates::CURRENT: _two_job = false; _upd_start(Updates::LOOK); break;
			case Updates::AVAILABLE: if (_upd_possible()) _upd_start(Updates::LOAD); break;
			case Updates::FAILED:    _upd_start(_upd_info.valid && _upd_possible() ? Updates::LOAD : Updates::LOOK); break;
			case Updates::READY:     _reboot(); break;
			default: break;
			}
		}

		/* the row "HermOS 12": start it, or look for it, load it and put it next to this one */
		void _two_click()
		{
			if (_upd_works() || !_upd_possible() || _is_twelve()) return;
			_two_job = true; _upd_info = Updates::Info();
			_upd_start(_two_there ? Updates::SWITCH : Updates::LOOK);
		}

		void _handle_update()
		{
			if (!_upd_info_rom.constructed() || !_upd_state_rom.constructed()) return;
			_upd_info_rom->update(); _upd_state_rom->update();
			if (!_upd_works() || !_upd_state_rom->valid()) return;

			/* reports end with a zero only by chance: copy with a limit */
			static char text[8*1024];
			auto copy = [&] (Attached_rom_dataspace const &rom) {
				size_t const n = Genode::min(rom.size(), sizeof text - 1);
				Genode::memcpy(text, rom.local_addr<char const>(), n); text[n] = 0; };
			copy(*_upd_state_rom);
			if (!_upd_state.read(text, _upd_run)) return;

			if (_upd_state.done) {
				if (!_upd_state.ok) {
					_upd_fresh = !Genode::strcmp(_upd_state.arg, "damaged_file");
					if (_upd_small() && (!Genode::strcmp(_upd_state.arg, "other_system") || !Genode::strcmp(_upd_state.arg, "not_found")))
						_upd_complete = true;
					_upd_end(Updates::FAILED, _upd_state.arg);
				}
				else if (_upd == Updates::LOOK) {
					copy(*_upd_info_rom);
					unsigned run = 0; size_t i = Genode::ascii_to(text, run);
					while (text[i] == ' ') ++i;
					_upd_info = Updates::Info(); _upd_complete = false;
					if (run == _upd_run && text[i] == '\n') _upd_info.read(text + i + 1);
					if (!_upd_info.valid) _upd_end(Updates::FAILED, "not_found");
					else if (_two_job && Updates::number(_upd_info.version) < TWELVE) { _upd_info = Updates::Info(); _upd_end(Updates::FAILED, "not_found"); }
					else if (!_two_job && Updates::number(_upd_info.version) >= TWELVE) _upd_end(Updates::CURRENT, HERMOS_VERSION);   /* never by itself */
					else _upd_end(Updates::number(_upd_info.version) > Updates::number(HERMOS_VERSION)
					              ? Updates::AVAILABLE : Updates::CURRENT, _upd_info.version);
				}
				else if (_upd == Updates::LOAD) {
					/* from the first byte on, what lay in the other area is gone */
					_upd_fresh = false; if (_two_there) { _two_there = false; _settings_save(); }
					_upd_start(Updates::INSTALL); }
				else if (_upd == Updates::INSTALL && _two_job) {
					_two_there = true; _settings_save(); _two_job = false; _upd_end(Updates::IDLE, "HermOS 12 is there"); }
				else if (_upd == Updates::INSTALL) _upd_start(Updates::SWITCH);
				else if (_upd == Updates::SWITCH)  _upd_end(Updates::READY, _upd_info.version);
			}
			if (_sstate.sys_page == 7) _fill_sys_page();
			_dirty = true;
		}

		/* the program of the current step; each sees only what its step needs */
		void _emit_update(Generator &g)
		{
			if (!_upd_works()) return;
			bool const net = _upd == Updates::LOOK || _upd == Updates::LOAD;
			char const free_area = _areas.booted == 'a' ? 'b' : 'a';

			auto to_parent = [&] (char const *s) { g.node("service", [&] { g.attribute("name", s); g.node("parent"); }); };
			auto files = [&] (bool writeable) {
				g.node("dir", [&] { g.attribute("name", "updates");
					g.node("fs", [&] { g.attribute("label", "Updates -> /"); g.attribute("writeable", writeable ? "yes" : "no"); }); }); };
			/* before the folder: the ROM comes from "folders" once the folder exists */
			auto ready = [&] { g.node("rom", [&] { g.attribute("name", "ready"); g.attribute("binary", "no"); }); };
			auto libc = [&] {
				g.node("libc", [&] {
					g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log"); g.attribute("rtc", "/dev/rtc");
					if (net) { g.attribute("socket", "/socket"); g.attribute("rng", "/dev/random"); g.attribute("pipe", "/pipe"); }
				}); };

			g.node("start", [&] {
				g.attribute("name", Genode::String<24>(net ? "update_net" : "update_disk", _upd_run));
				g.attribute("priority", -1);
				g.attribute("caps", net ? 1500 : 300);
				g.attribute("ram",  net ? "48M" : "16M");
				g.node("binary", [&] { g.attribute("name", net ? "update_fetch" : "update_writer"); });
				g.node("config", [&] {
					g.attribute("run", _upd_run);
					Genode::String<160> const base = _config.node().attribute_value("update_url",
						Genode::String<160>("https://github.com/shiro2021/HermOS-Home-Pro/releases/"));
					if (_upd == Updates::LOOK) {
						g.attribute("url", Genode::String<256>(base, _two_job ? "download/HermOS-V12-first/hermos-update.txt" : "latest/download/hermos-update.txt"));
					} else if (_upd == Updates::LOAD) {
						g.attribute("url",  Genode::String<256>(base, "download/", (char const *)(_upd_small() ? _upd_info.small.file : _upd_info.file)));
						g.attribute("size", _upd_load_size());
						g.attribute("name", (char const *)(_upd_small() ? _upd_info.small.sha256 : _upd_info.sha256));   /* a part of another file is thrown away */
						g.attribute("fresh", _upd_fresh);
					} else if (_upd == Updates::INSTALL) {
						g.attribute("size",   _upd_info.size);
						g.attribute("area",   _area_bytes);
						g.attribute("sha256", (char const *)_upd_info.sha256);
						if (_upd_small()) {
							g.attribute("change_size",   _upd_info.small.size);
							g.attribute("change_sha256", (char const *)_upd_info.small.sha256);
						}
					} else
						g.attribute("switch", free_area == 'a' ? "a" : "b");
					libc();
					g.node("vfs", [&] {
						g.node("dir", [&] { g.attribute("name", "dev");
							g.node("log"); g.node("null"); g.node("rtc");
							if (net) g.node("jitterentropy", [&] { g.attribute("name", "random"); });
							if (_upd == Updates::INSTALL) g.node("block", [&] { g.attribute("name", "area"); g.attribute("label", "area"); g.attribute("writeable", "yes"); g.attribute("io_buffer", "1M"); });
							if (_upd == Updates::INSTALL && _upd_small()) g.node("block", [&] { g.attribute("name", "old"); g.attribute("label", "old"); g.attribute("writeable", "no"); g.attribute("io_buffer", "1M"); });
							if (_upd == Updates::SWITCH)  g.node("block", [&] { g.attribute("name", "boot"); g.attribute("label", "boot"); g.attribute("writeable", "yes"); });
						});
						if (net) {
							g.node("dir", [&] { g.attribute("name", "socket"); g.node("lwip", [&] { g.attribute("dhcp", "yes"); }); });
							g.node("dir", [&] { g.attribute("name", "pipe"); g.node("pipe"); });
							g.node("dir", [&] { g.attribute("name", "etc"); g.node("dir", [&] { g.attribute("name", "ssl");
								g.node("rom", [&] { g.attribute("name", "ca-bundle.crt"); g.attribute("binary", "no"); }); }); });
						}
						if (_upd == Updates::LOAD) { ready(); files(true); }
						if (_upd == Updates::INSTALL) { ready(); files(false); }
					});
				});
				g.node("route", [&] {
					if (_upd == Updates::LOAD || _upd == Updates::INSTALL) {
						g.node("service", [&] { g.attribute("name", "File_system"); g.node("child", [&] { g.attribute("name", "data_fs"); }); });
						g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "ready");
							g.node("child", [&] { g.attribute("name", "folders"); }); });
					}
					if (_upd == Updates::INSTALL || _upd == Updates::SWITCH)
						g.node("service", [&] { g.attribute("name", "Block"); g.node("child", [&] { g.attribute("name", "data_part"); }); });
					if (net) to_parent("Nic");
					/* one name for every run, so the route in the run script and report_rom find it */
					g.node("service", [&] { g.attribute("name", "Report"); g.attribute("label", "info");
						g.node("parent", [&] { g.attribute("label", "update_info"); }); });
					g.node("service", [&] { g.attribute("name", "Report"); g.attribute("label", "state");
						g.node("parent", [&] { g.attribute("label", "update_state"); }); });
					static char const *const rest[] = { "ROM", "Timer", "Rtc", "PD", "CPU", "RM", "LOG" };
					for (char const *s : rest) to_parent(s);
				});
			});
		}

		/* ask the platform driver to reset the machine (ACPI reset register) */
		/*
		 * W1, the web reader (doc/W1.md): when the words in the ask bar contain a web address,
		 * web_reader fetches the page and W1 reads it in a cell of its own. The answer is plain
		 * text "<id>\n<working|done|failed>\n<text>". No AI is involved.
		 */
		Reporter _web_request_report { _env, "request", "web_request", 4096 };
		Constructible<Attached_rom_dataspace> _web_answer_rom { };
		Signal_handler<Main> _web_sigh { _env.ep(), *this, &Main::_handle_web_answer };
		unsigned _web_id = 0;
		bool     _web_open = false, _web_working = false;
		char     _web_text[2100] { };
		Scene::Rect _web_panel_rect { 0, 0, 0, 0 }, _web_close_rect { 0, 0, 0, 0 };   /* in pixels */

		bool _web_enabled() const { return _config.node().attribute_value("web_reader", false); }
		bool _audio_enabled() const { return _config.node().attribute_value("audio", false); }
		bool _w1_browser_enabled() const { return _config.node().attribute_value("w1_browser", false); }

		/* returns false if there is no web address in the prompt */
		bool _submit_web(char const *prompt)
		{
			if (!_web_enabled() || !W1::Ask(prompt).valid) return false;
			if (_service_asleep(15)) return true;
			_web_submit(prompt, false);
			return true;
		}

		/* 'search': the words are a question for the internet, not an address */
		void _web_submit(char const *prompt, bool search)
		{
			++_web_id;
			log("HermOS web reader: ", search ? "search " : "request ", _web_id);
			_web_open = _web_working = true;
			_cpy(_web_text, sizeof _web_text, "Web reader\nStarting...");
			_web_request_report.enabled(true);
			(void)_web_request_report.generate([&] (Generator &g) {
				g.attribute("id", _web_id);
				if (search) g.attribute("search", true);
				g.node("ask", [&] { g.append_quoted(prompt, Genode::strlen(prompt)); });
			});
		}

		void _handle_web_answer()
		{
			_web_answer_rom->update();
			if (!_web_answer_rom->valid()) return;

			char const *s = _web_answer_rom->local_addr<char const>();
			size_t const size = _web_answer_rom->size();
			unsigned id = 0;
			size_t i = Genode::ascii_to(s, id);
			if (!i || id != _web_id || !_web_id) return;   /* of an earlier request */

			auto starts = [&] (char const *what) { return Genode::strcmp(s + i + 1, what, Genode::strlen(what)) == 0; };
			bool const working = starts("working");
			for (i++; i < size && s[i] && s[i] != '\n'; i++);
			if (i >= size || !s[i]) return;
			i++;

			size_t n = 0;
			if (working) {
				char const *title = "Web reader\n";
				for (; title[n]; n++) _web_text[n] = title[n];
			}
			for (; i < size && s[i] && n + 1 < sizeof _web_text; i++) _web_text[n++] = s[i];
			_web_text[n] = 0;
			if (_web_working && !working) log("HermOS web reader: answer ", id, " shown");
			_web_working = working;
			_render();
		}

		/*
		 * The answer appears below the ask bar: title, source, text. Lines are wrapped at spaces
		 * by their real width, as the text can be in any script the font covers.
		 */
		void _draw_web_answer(Surface<Pixel> &surface)
		{
			_web_panel_rect = _web_close_rect = Scene::Rect { 0, 0, 0, 0 };
			if (!_web_open) return;

			enum { MAX_LINES = 26, LINE = 256, ROW = 21, PAD = 18 };
			struct Line { char text[LINE]; int par; };
			static Line lines[MAX_LINES];

			Scene::Map  const m   = Scene::map_for(_w, _h);
			Scene::Rect const bar = Scene::search_rect(_sstate);
			int const pw = _w - 40 < 660 ? _w - 40 : 660;
			int const px = int(m.X(bar.x + bar.w / 2)) - pw / 2 < 20 ? 20 : int(m.X(bar.x + bar.w / 2)) - pw / 2;
			int const py = int(m.Y(bar.y + bar.h)) + 14;
			int const fit = (_h - py - 2 * PAD - 40) / ROW;
			int const max_lines = fit < 3 ? 3 : fit > MAX_LINES ? int(MAX_LINES) : fit;

			int  n = 0, par = 0;
			bool more = false;
			for (char const *p = _web_text; *p; ) {
				if (n == max_lines) { more = true; break; }
				Line &l = lines[n];
				size_t len = 0, space = 0;
				int const max_w = pw - 2 * PAD - (n == 0 ? 30 : 0);
				for (;;) {
					if (!p[len] || p[len] == '\n') break;
					size_t next = len + 1;                 /* one whole UTF-8 character */
					while ((p[next] & 0xc0) == 0x80) next++;
					if (next >= LINE) break;
					for (size_t k = len; k < next; k++) l.text[k] = p[k];
					l.text[next] = 0;
					if (len && _font.text_width(16.0f, l.text) > max_w) break;
					if (p[len] == ' ') space = len;
					len = next;
				}
				bool const wrapped = p[len] && p[len] != '\n';
				if (wrapped && space) len = space;
				l.text[len] = 0;
				l.par = par;
				n++;
				p += len;
				if (*p == '\n') { p++; par++; } else while (*p == ' ') p++;
			}
			while (n && !lines[n - 1].text[0]) n--;
			if (more && n) _cpy(lines[n - 1].text, LINE, "...");

			int const ph = 2 * PAD + n * ROW;
			_fill_rrect_glass(px, py, pw, ph, 12, 18, 20, 24, 240);
			_stroke_rrect(px, py, pw, ph, 12, _accent_r, _accent_g, _accent_b);
			_draw_text(surface, px + pw - 28, py + 10, _white(), "x");

			for (int k = 0; k < n; ++k)
				_draw_text(surface, px + PAD, py + PAD + k * ROW,
				           lines[k].par == 0 ? _solar() : lines[k].par == 1 && !_web_working ? _muted() : _white(),
				           lines[k].text);

			_web_panel_rect = Scene::Rect { float(px), float(py), float(pw), float(ph) };
			_web_close_rect = Scene::Rect { float(px + pw - 40), float(py), 40.0f, 36.0f };
		}

		/* returns true when the click belongs to the answer panel */
		bool _web_click(int x, int y)
		{
			auto inside = [&] (Scene::Rect const &r) {
				return float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h; };
			if (!_web_open || !inside(_web_panel_rect)) return false;
			if (inside(_web_close_rect)) _web_open = false;
			_dirty = true;
			return true;
		}

		Reporter _system_report { _env, "system", "system", 256 };
		void _power(char const *state)
		{
			log("HermOS: power: ", state);
			_system_report.enabled(true);
			(void)_system_report.generate([&] (Generator &g) { g.attribute("state", state); });
		}

		void _reboot() { _power("reset"); }

		/*
		 * Settings > Restart, Switch off: the second click counts. The programs are closed first, so
		 * that they save, and the disk gets the time to write what it still holds in memory.
		 */
		enum { POWER_WAIT_MS = 8*1000 };
		int      _power_asked { 0 };            /* 1 restart, 2 switch off: clicked once */
		int      _power_going { 0 };
		uint64_t _power_since { 0 };

		void _power_click(int what)
		{
			if (_power_going) return;
			if (_power_asked != what) { _power_asked = what; return; }
			_power_going = what; _power_asked = 0; _power_since = _timer.elapsed_ms();
			log("HermOS: closing the programs before ", what == 1 ? "the restart" : "switching off");
			for (int i = 0; i < MAX_APPS; ++i) if (_app_kind[i] != APP_NONE) {
				_win_open[i] = false; _gui_root.close_cell(i); _close_app(i); }
		}

		void _power_tick()
		{
			if (!_power_going) return;
			uint64_t const ms = _timer.elapsed_ms() - _power_since;
			if (ms < (_data_part ? POWER_WAIT_MS : 1000)) return;
			int const what = _power_going; _power_going = 0;
			_power(what == 1 ? "reset" : "poweroff");
		}

		/* app launcher: report_rom-driven config for the nested "apps" init */
		/* with a data partition the file rules of six Cells alone need more than 6 KiB (V11.11 to V11.13
		 * had 4 KiB here: no program started on a computer with a HermOS disk) */
		Reporter _apps_report { _env, "config", "apps", 64*1024 };

		/* AI engine bridge: ui_intent report -> Rust agent, ai_command ROM <- agent */
		Reporter _ui_intent { _env, "ui_intent", "ui_intent", 4096 };
		unsigned _prompt_id = 0;
		Reporter _screen_state { _env, "screen_state", "screen_state", 256 };
		Constructible<Attached_rom_dataspace> _ai_command { };
		Signal_handler<Main> _ai_sigh { _env.ep(), *this, &Main::_handle_ai_command };
		Genode::String<2048> _ai_response { };

		/* animation timer: drives the bottom-panel slide + periodic re-render */
		Timer::Connection     _timer     { _env, "desktop_builder" };
		Signal_handler<Main>  _timer_sigh { _env.ep(), *this, &Main::_handle_timer };

		/* command bar text input */
		bool   _bar_focused { false };
		char   _prompt[256] { 0 };
		size_t _prompt_len  { 0 };

		int  _pointer_x { 0 }, _pointer_y { 0 };

		/*
		 * Pointer fast path (V10.1): a full frame at 1920x1080 is two 8 MiB copies plus the scene,
		 * far too slow to follow the mouse on a small CPU. The scene path leaves a clean frame
		 * (without the cursor) in _back_px; a pure pointer move then only restores the pixels under
		 * the old cursor from it and draws the cursor at the new place, refreshing two small rects.
		 */
		bool _pointer_moved { false };
		bool _clean_valid   { false };   /* _back_px holds exactly the scanout minus the cursor */
		int  _cur_x { 0 }, _cur_y { 0 }, _cur_w { 0 }, _cur_h { 0 };   /* last cursor rect on screen */
		bool _dirty     { false };
		bool _paused     { false };
		bool _panel_open { true };
	bool _installer_mode { false };   /* boot into the live desktop; installer launched on demand */
	bool _server_mode { false };     /* boot into a minimal server status GUI */
	int  _installer_step { 0 };
	bool _installer_confirm { false };
	Genode::String<32> _disk_size { "20 GB" };
	Genode::String<48> _mykee_key { "MK-V3-9F2C-7A4B" };   /* MyKee key for the AI router */
	unsigned _mykee_seq { 1 };
	/* installer: block-I/O state for the ext2 format + file copy */
	Block::Session::Info _blk_info { };
	enum { INST_IDLE = 0, INST_FORMATTING = 1, INST_COPYING = 2, INST_VERIFYING = 3, INST_DONE = 4, INST_FAILED = 5 };
	int      _install_phase { INST_IDLE };
	unsigned _install_pct { 0 };
	Attached_rom_dataspace _system_img { _env, "hermos-system.img" };
	/* Step 3: dynamic ext2 extraction state (geometry + staged writer buffers) */
	uint64_t _alloc_gb { 19 };   /* user-chosen HermOS data-partition size (GiB) */
	uint64_t _max_gb   { 19 };   /* largest data partition that fits on the disk (GiB) */
		bool _win_open[6] { true, true, true, true, true, true };
		App_kind _app_kind[MAX_APPS] { };

		/* app registry, populated from /apps/registry at startup */
		struct App_entry {
			Genode::String<32> name;
			App_kind           kind { APP_NONE };
			void              *icon_data { nullptr };
			size_t             icon_size { 0 };
		};
		App_entry _registry[MAX_APPS];
		int       _registry_count { 0 };

		/* command bar geometry: HARDCODED (X=212, Y=100, W=600, H=50) */
		int _bar_x()  const { return _w / 2 - _bar_w() / 2; }
		int _bar_y()  const { return 280; }
		int _bar_w()  const { return 600; }
		int _bar_h()  const { return  50; }
		int _bar_cy() const { return _bar_y() + _bar_h() / 2; }

		/* palette */
		static Color _glass() { return Color::rgb(19, 29, 42); }
		static Color _muted() { return Color::rgb(206, 216, 226); }
		static Color _white() { return Color::rgb(245, 248, 251); }
		Color _solar() const { return Color::rgb(_accent_r, _accent_g, _accent_b); }

		void _set(int x, int y, uint8_t r, uint8_t g, uint8_t b)
		{
			if (x < 0 || y < 0 || x >= _w || y >= _h) return;
			_px[y * _w + x] = Pixel(r, g, b);
		}

		/* ---- octagonal geometry (8 sides) ---- */

		void _fill_oct(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b)
		{
			int const c = Ui::oct_corner_inset(w, h);
			for (int row = 0; row < h; ++row) {
				int const ins = Ui::oct_inset_at(row, h, c);
				for (int col = ins; col < w - ins; ++col)
					_set(x + col, y + row, r, g, b);
			}
		}

		void _fill_oct_glass(int x, int y, int w, int h,
		                     uint8_t tr, uint8_t tg, uint8_t tb, unsigned alpha)
		{
			int const c = Ui::oct_corner_inset(w, h);
			for (int row = 0; row < h; ++row) {
				int const ins = Ui::oct_inset_at(row, h, c);
				for (int col = ins; col < w - ins; ++col) {
					int const px = x + col, py = y + row;
					if (px < 0 || py < 0 || px >= _w || py >= _h) continue;
					Pixel const dst = _px[py * _w + px];
					_set(px, py,
					     uint8_t((unsigned(dst.r()) * (255 - alpha) + unsigned(tr) * alpha) / 255),
					     uint8_t((unsigned(dst.g()) * (255 - alpha) + unsigned(tg) * alpha) / 255),
					     uint8_t((unsigned(dst.b()) * (255 - alpha) + unsigned(tb) * alpha) / 255));
				}
			}
		}

		void _stroke_oct(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b)
		{
			int const c = Ui::oct_corner_inset(w, h);
			for (int row = 0; row < h; ++row) {
				int const ins = Ui::oct_inset_at(row, h, c);
				for (int t = 0; t < 2; ++t) {
					_set(x + ins + t, y + row, r, g, b);
					_set(x + w - 1 - ins - t, y + row, r, g, b);
				}
			}
			for (int col = c; col < w - c; ++col)
				for (int t = 0; t < 2; ++t) {
					_set(x + col, y + t, r, g, b);
					_set(x + col, y + h - 1 - t, r, g, b);
				}
		}

		void _glass(int x, int y, int w, int h, uint8_t tr, uint8_t tg, uint8_t tb, unsigned alpha)
		{
			for (int row = 0; row < h; ++row)
				for (int col = 0; col < w; ++col) {
					int const px = x + col, py = y + row;
					if (px < 0 || py < 0 || px >= _w || py >= _h) continue;
					Pixel const dst = _px[py * _w + px];
					_set(px, py,
					     uint8_t((unsigned(dst.r()) * (255 - alpha) + unsigned(tr) * alpha) / 255),
					     uint8_t((unsigned(dst.g()) * (255 - alpha) + unsigned(tg) * alpha) / 255),
					     uint8_t((unsigned(dst.b()) * (255 - alpha) + unsigned(tb) * alpha) / 255));
				}
		}

		void _stroke_rect(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b)
		{
			for (int t = 0; t < 2; ++t) {
				_h_line(x, y + t, w, r, g, b);
				_h_line(x, y + h - 1 - t, w, r, g, b);
				_v_line(x + t, y, h, r, g, b);
				_v_line(x + w - 1 - t, y, h, r, g, b);
			}
		}

		/* ---- rounded-rectangle geometry ---- */

		bool _in_rrect(int x, int y, int w, int h, int r)
		{
			if (x < 0 || y < 0 || x >= w || y >= h) return false;
			int dx = r - x;          if (dx < 0) dx = 0;
			int ex = x - (w - 1 - r); if (ex < 0) ex = 0;
			if (ex > dx) dx = ex;
			int dy = r - y;          if (dy < 0) dy = 0;
			int ey = y - (h - 1 - r); if (ey < 0) ey = 0;
			if (ey > dy) dy = ey;
			return dx*dx + dy*dy <= r*r;
		}

		void _fill_rrect(int x, int y, int w, int h, int r, uint8_t cr, uint8_t cg, uint8_t cb)
		{
			for (int py = 0; py < h; ++py)
				for (int px = 0; px < w; ++px)
					if (_in_rrect(px, py, w, h, r))
						_set(x + px, y + py, cr, cg, cb);
		}

		void _fill_rrect_glass(int x, int y, int w, int h, int r,
		                       uint8_t cr, uint8_t cg, uint8_t cb, unsigned alpha)
		{
			for (int py = 0; py < h; ++py)
				for (int px = 0; px < w; ++px)
					if (_in_rrect(px, py, w, h, r)) {
						int const sx = x + px, sy = y + py;
						if (sx < 0 || sy < 0 || sx >= _w || sy >= _h) continue;
						Pixel const dst = _px[sy * _w + sx];
						_set(sx, sy,
						     uint8_t((unsigned(dst.r())*(255-alpha) + unsigned(cr)*alpha)/255),
						     uint8_t((unsigned(dst.g())*(255-alpha) + unsigned(cg)*alpha)/255),
						     uint8_t((unsigned(dst.b())*(255-alpha) + unsigned(cb)*alpha)/255));
					}
		}

		void _stroke_rrect(int x, int y, int w, int h, int r, uint8_t cr, uint8_t cg, uint8_t cb)
		{
			for (int py = 0; py < h; ++py)
				for (int px = 0; px < w; ++px) {
					if (!_in_rrect(px, py, w, h, r)) continue;
					if (_in_rrect(px - 2, py - 2, w - 4, h - 4, r - 2)) continue;
					_set(x + px, y + py, cr, cg, cb);
				}
		}

		/* ---- concept window shape: chamfered (45 deg) top-left corner,
		 *      rounded 12px corners everywhere else ---- */

		bool _in_win_shape(int x, int y, int w, int h, int c, int r)
		{
			if (x < 0 || y < 0 || x >= w || y >= h) return false;
			if (x + y < c) return false;               /* top-left chamfer   */
			if (x >= w - r && y < r) {                 /* top-right corner   */
				int dx = x - (w - r), dy = r - y;
				if (dx*dx + dy*dy > r*r) return false;
			}
			if (x >= w - r && y >= h - r) {            /* bottom-right corner */
				int dx = x - (w - r), dy = y - (h - r);
				if (dx*dx + dy*dy > r*r) return false;
			}
			if (x < r && y >= h - r) {                 /* bottom-left corner  */
				int dx = r - x, dy = y - (h - r);
				if (dx*dx + dy*dy > r*r) return false;
			}
			return true;
		}

		/* ---- dynamic octagon: the convex-polygon approach. The chamfer is a
		 * percentage of min(w, h), computed live per frame, so the shape
		 * survives arbitrary resizing without degenerating. ---- */

		struct Poly_pt { int x, y; };

		/* min helpers (the toolchain has no <algorithm>) */
		static int _min2(int a, int b) { return a < b ? a : b; }
		static int _max2(int a, int b) { return a > b ? a : b; }
		static int _min3(int a, int b, int c) { return _min2(_min2(a, b), c); }

		/* 1. The 8 vertices of the chamfered rectangle (clockwise).
		 *    The chamfer is clamped so it can never exceed half the width
		 *    or half the height. */
		static void get_octagon_vertices(int x, int y, int w, int h, int requested_chamfer,
		                                 Poly_pt pts[8])
		{
			int c = _min3(requested_chamfer, w / 2, h / 2);

			pts[0] = { x + c,     y         };  /* top edge, left       */
			pts[1] = { x + w - c, y         };  /* top edge, right      */
			pts[2] = { x + w,     y + c     };  /* right edge, top      */
			pts[3] = { x + w,     y + h - c };  /* right edge, bottom   */
			pts[4] = { x + w - c, y + h     };  /* bottom edge, right   */
			pts[5] = { x + c,     y + h     };  /* bottom edge, left    */
			pts[6] = { x,         y + h - c };  /* left edge, bottom    */
			pts[7] = { x,         y + c     };  /* left edge, top       */
		}

		/* 2. Scanline fill of the octagon (no gaps, fast) */
		void draw_filled_octagon(int x, int y, int w, int h, int chamfer,
		                         Pixel_rgb888 fill_color, Pixel_rgb888 *pixels,
		                         int screen_w, int screen_h)
		{
			Poly_pt vertices[8];
			get_octagon_vertices(x, y, w, h, chamfer, vertices);

			int const min_y = y, max_y = y + h;

			for (int py = min_y; py <= max_y; ++py) {
				int intersections[8];
				int n = 0;

				/* the scanline's intersections with every edge */
				for (int i = 0; i < 8; ++i) {
					Poly_pt p1 = vertices[i];
					Poly_pt p2 = vertices[(i + 1) % 8];

					if ((p1.y <= py && p2.y > py) || (p2.y <= py && p1.y > py)) {
						int const px = p1.x + (py - p1.y) * (p2.x - p1.x) / (p2.y - p1.y);
						intersections[n++] = px;
					}
				}

				/* insertion sort (<= 8 values) */
				for (int i = 1; i < n; ++i) {
					int const v = intersections[i];
					int j = i - 1;
					while (j >= 0 && intersections[j] > v) { intersections[j + 1] = intersections[j]; --j; }
					intersections[j + 1] = v;
				}

				/* fill between the pairs */
				for (int i = 0; i + 1 < n; i += 2) {
					int const x_start = intersections[i];
					int const x_end   = intersections[i + 1];

					for (int px = x_start; px <= x_end; ++px)
						if (px >= 0 && px < screen_w && py >= 0 && py < screen_h)
							pixels[py * screen_w + px] = fill_color;
				}
			}
		}

		/* 3. Hit-testing: point-in-polygon via the even-odd (ray casting) rule */
		bool is_inside_octagon(int px, int py, int x, int y, int w, int h, int chamfer) const
		{
			Poly_pt vertices[8];
			get_octagon_vertices(x, y, w, h, chamfer, vertices);
			bool inside = false;

			for (int i = 0, j = 7; i < 8; j = i++) {
				if (((vertices[i].y > py) != (vertices[j].y > py)) &&
				    (px < (vertices[j].x - vertices[i].x) * (py - vertices[i].y) /
				          (vertices[j].y - vertices[i].y) + vertices[i].x)) {
					inside = !inside;
				}
			}
			return inside;
		}

		void _fill_win_glass(int x, int y, int w, int h,
		                     uint8_t tr, uint8_t tg, uint8_t tb, unsigned alpha)
		{
			for (int py = 0; py < h; ++py)
				for (int px = 0; px < w; ++px)
					if (_in_win_shape(px, py, w, h, 16, 12)) {
						int const sx = x + px, sy = y + py;
						if (sx < 0 || sy < 0 || sx >= _w || sy >= _h) continue;
						Pixel const dst = _px[sy * _w + sx];
						_set(sx, sy,
						     uint8_t((unsigned(dst.r())*(255-alpha) + unsigned(tr)*alpha)/255),
						     uint8_t((unsigned(dst.g())*(255-alpha) + unsigned(tg)*alpha)/255),
						     uint8_t((unsigned(dst.b())*(255-alpha) + unsigned(tb)*alpha)/255));
					}
		}

		/* window border stroke: `th` pixels thick, drawn inside the window edge.
		 * The active cell uses a thick orange border (3px), inactive cells a
		 * dark slate border (2px). */
		void _stroke_win(int x, int y, int w, int h, uint8_t cr, uint8_t cg, uint8_t cb, int th)
		{
			for (int py = 0; py < h; ++py)
				for (int px = 0; px < w; ++px) {
					if (!_in_win_shape(px, py, w, h, 16, 12)) continue;
					bool edge = false;
					for (int d = 1; d <= th; ++d)
						if (!_in_win_shape(px - d, py, w, h, 16, 12) ||
						    !_in_win_shape(px + d, py, w, h, 16, 12) ||
						    !_in_win_shape(px, py - d, w, h, 16, 12) ||
						    !_in_win_shape(px, py + d, w, h, 16, 12)) { edge = true; break; }
					if (edge) _set(x + px, y + py, cr, cg, cb);
				}
		}

		/* glassmorphism: box-blur the pristine wallpaper behind the cell,
		 * then tint it toward the glass colour (real background blur) */
		void _glass_blur_cell(int x, int y, int w, int h,
		                      uint8_t tr, uint8_t tg, uint8_t tb, unsigned alpha)
		{
			if (!_wall_rgb) { _fill_win_glass(x, y, w, h, tr, tg, tb, alpha); return; }

			for (int py = 0; py < h; ++py)
				for (int px = 0; px < w; ++px) {
					if (!_in_win_shape(px, py, w, h, 16, 12)) continue;
					int r = 0, g = 0, b = 0, n = 0;
					/* tight 3x3 box blur of the wallpaper (keeps the glass dark, not milky) */
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx) {
							int const sx = x + px + dx, sy = y + py + dy;
							if (sx < 0 || sy < 0 || sx >= _w || sy >= _h) continue;
							int const i = (sy * _w + sx) * 3;
							r += _wall_rgb[i]; g += _wall_rgb[i + 1]; b += _wall_rgb[i + 2];
							++n;
						}
					if (!n) continue;
					r /= n; g /= n; b /= n;
					r = (r * (255 - alpha) + tr * alpha) / 255;
					g = (g * (255 - alpha) + tg * alpha) / 255;
					b = (b * (255 - alpha) + tb * alpha) / 255;
					_set(x + px, y + py, uint8_t(r), uint8_t(g), uint8_t(b));
				}
		}

		/* ---- glyph primitives ---- */

		void _h_line(int x, int y, int len, uint8_t r, uint8_t g, uint8_t b)
		{ for (int i = 0; i < len; ++i) _set(x + i, y, r, g, b); }

		void _v_line(int x, int y, int len, uint8_t r, uint8_t g, uint8_t b)
		{ for (int i = 0; i < len; ++i) _set(x, y + i, r, g, b); }

		void _disc(int cx, int cy, int rad, uint8_t r, uint8_t g, uint8_t b)
		{
			for (int dy = -rad; dy <= rad; ++dy)
				for (int dx = -rad; dx <= rad; ++dx)
					if (dx * dx + dy * dy <= rad * rad)
						_set(cx + dx, cy + dy, r, g, b);
		}

		void _glyph_close(int cx, int cy)
		{
			for (int i = -4; i <= 4; ++i) {
				_set(cx + i, cy + i, 20, 26, 34);
				_set(cx + i, cy - i, 20, 26, 34);
			}
		}

		void _glyph_min(int cx, int cy)
		{ _h_line(cx - 5, cy, 11, 20, 26, 34); }

		void _glyph_resize(int cx, int cy)
		{
			_h_line(cx - 4, cy - 4, 9, 20, 26, 34);
			_h_line(cx - 4, cy + 4, 9, 20, 26, 34);
			_v_line(cx - 4, cy - 4, 9, 20, 26, 34);
			_v_line(cx + 4, cy - 4, 9, 20, 26, 34);
		}

		/* install = downward arrow into a tray (classic download/install glyph) */
		void _glyph_install(int cx, int cy)
		{
			_v_line(cx, cy - 13, 11, 255, 255, 255);
			for (int i = 0; i <= 6; ++i)
				_h_line(cx - (6 - i), cy - 2 + i, 2 * (6 - i) + 1, 255, 255, 255);
			_h_line(cx - 10, cy + 10, 21, 255, 255, 255);
		}

		/* pause = suspend the Cell (release CPU/RAM, keep state) */
		void _glyph_pause(int cx, int cy)
		{
			_v_line(cx - 4, cy - 4, 9, 245, 248, 251);
			_v_line(cx + 2, cy - 4, 9, 245, 248, 251);
		}

		/* microphone = voice commands */
		void _glyph_mic(int cx, int cy)
		{
			_v_line(cx - 1, cy - 4, 4, 245, 248, 251);
			_v_line(cx,     cy - 4, 4, 245, 248, 251);
			_v_line(cx + 1, cy - 4, 4, 245, 248, 251);
			_disc(cx, cy - 4, 2, 245, 248, 251);
			_v_line(cx, cy, 3, 245, 248, 251);
			_h_line(cx - 4, cy + 3, 9, 245, 248, 251);
		}

		void _line(int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b)
		{
			int const dx = x1 > x0 ? x1 - x0 : x0 - x1;
			int const dy = y1 > y0 ? y1 - y0 : y0 - y1;
			int const sx = x0 < x1 ? 1 : -1;
			int const sy = y0 < y1 ? 1 : -1;
			int err = dx - dy;
			for (;;) {
				_set(x0, y0, r, g, b);
				if (x0 == x1 && y0 == y1) break;
				int const e2 = 2 * err;
				if (e2 > -dy) { err -= dy; x0 += sx; }
				if (e2 <  dx) { err += dx; y0 += sy; }
			}
		}

		/* soft outward glow drawn behind a cell */
		void _glow_oct(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b)
		{
			for (int i = 14; i >= 2; i -= 2) {
				unsigned const alpha = unsigned(16 + 68 * (15 - i) / 14);
				_fill_oct_glass(x - i, y - i, w + 2 * i, h + 2 * i, r, g, b, alpha);
			}
		}

		/* icon pinned OUTSIDE the cell, on its left or right side */
		void _icon_pin(int cx, int cy, bool mic)
		{
			_disc(cx, cy, 9, 52, 70, 90);
			if (mic) _draw_icon("mic", cx, cy); else _glyph_pause(cx, cy);
		}

		void _ring(int cx, int cy, int r, uint8_t r_, uint8_t g_, uint8_t b_)
		{
			int const rr = r * r, r1 = (r - 1) * (r - 1);
			for (int dy = -r; dy <= r; ++dy)
				for (int dx = -r; dx <= r; ++dx) {
					int const d = dx * dx + dy * dy;
					if (d >= r1 && d <= rr) _set(cx + dx, cy + dy, r_, g_, b_);
				}
		}

		void _glyph_mag(int cx, int cy)
		{
			_ring(cx - 2, cy - 2, 5, 245, 248, 251);
			_line(cx + 2, cy + 2, cx + 7, cy + 7, 245, 248, 251);
		}

		void _glyph_chev(int cx, int cy)
		{
			_line(cx - 2, cy - 5, cx + 3, cy, 255, 160, 70);
			_line(cx + 3, cy, cx - 2, cy + 5, 255, 160, 70);
		}

		void _glyph_chev_left(int cx, int cy)
		{
			_line(cx + 2, cy - 5, cx - 3, cy, 255, 160, 70);
			_line(cx - 3, cy, cx + 2, cy + 5, 255, 160, 70);
		}

		/* right-pointing triangle */
		void _glyph_play(int cx, int cy)
		{
			for (int y = -4; y <= 4; ++y) {
				int const lx = (y <= 0) ? (cx - 4 + 2 * (y + 4)) : (cx - 4 + 2 * (4 - y));
				_h_line(lx, cy + y, (cx + 4) - lx + 1, 245, 248, 251);
			}
		}

		void _glyph_ellipsis(int cx, int cy)
		{
			_disc(cx - 6, cy, 1, 245, 248, 251);
			_disc(cx,     cy, 1, 245, 248, 251);
			_disc(cx + 6, cy, 1, 245, 248, 251);
		}

		void _badge(int cx, int cy)
		{
			_disc(cx, cy, 6, 255, 160, 70);
			_disc(cx, cy, 1, 255, 255, 255);
		}

		void _glyph_gear(int cx, int cy)
		{
			_ring(cx, cy, 5, 245, 248, 251);
			_disc(cx, cy, 2, 245, 248, 251);
		}

		void _glyph_folder(int cx, int cy)
		{
			_h_line(cx - 6, cy - 5, 5, 245, 248, 251);
			_h_line(cx - 6, cy - 2, 12, 245, 248, 251);
			_h_line(cx - 6, cy + 4, 12, 245, 248, 251);
			_v_line(cx - 6, cy - 5, 10, 245, 248, 251);
			_v_line(cx + 5, cy - 2, 7, 245, 248, 251);
		}

		void _glyph_globe(int cx, int cy)
		{
			_ring(cx, cy, 6, 245, 248, 251);
			_h_line(cx - 5, cy, 11, 245, 248, 251);
			_v_line(cx, cy - 6, 13, 245, 248, 251);
		}

		void _glyph_monitor(int cx, int cy)
		{
			_h_line(cx - 6, cy - 5, 13, 245, 248, 251);
			_h_line(cx - 6, cy + 5, 13, 245, 248, 251);
			_v_line(cx - 6, cy - 5, 11, 245, 248, 251);
			_v_line(cx + 6, cy - 5, 11, 245, 248, 251);
			_v_line(cx, cy + 6, 3, 245, 248, 251);
			_h_line(cx - 3, cy + 9, 7, 245, 248, 251);
		}

		void _glyph_flame(int cx, int cy)
		{
			_disc(cx, cy - 2, 3, 255, 160, 70);
			_disc(cx, cy + 1, 4, 255, 160, 70);
			_disc(cx, cy + 4, 3, 255, 160, 70);
		}

		void _glyph_check(int cx, int cy)
		{
			_line(cx - 5, cy, cx - 1, cy + 4, 245, 248, 251);
			_line(cx - 1, cy + 4, cx + 5, cy - 4, 245, 248, 251);
		}

		void _glyph_plus(int cx, int cy)
		{
			_h_line(cx - 5, cy, 11, 245, 248, 251);
			_v_line(cx, cy - 5, 11, 245, 248, 251);
		}

		/* a floating window: the dynamic octagon fill + border (from the theme),
		 * plus the header bar with the title and window controls */
		void _win(Surface<Pixel> &s, int x, int y, int w, int h, int chamfer,
		          char const *title, Cell_state state)
		{
			/* Step 3: the border color + thickness from the slot's CellState.
			 * All colors arrive via the theme_state report. */
			Pixel_rgb888 border;
			int t;
			switch (state) {
			case CELL_PAUSED:
				border = Pixel_rgb888(_paused_r, _paused_g, _paused_b);
				t = 5;
				break;
			case CELL_ACTIVE:
				border = Pixel_rgb888(_active_r, _active_g, _active_b);
				t = 5;
				break;
			case CELL_INACTIVE:
			default:
				border = Pixel_rgb888(_inactive_r, _inactive_g, _inactive_b);
				t = 5;
				break;
			}
			draw_filled_octagon(x, y, w, h, chamfer, border, _px, _w, _h);
			draw_filled_octagon(x + t, y + t, w - 2 * t, h - 2 * t,
			                    chamfer > t ? chamfer - t : 0,
			                    Pixel_rgb888(_glass_r, _glass_g, _glass_b),
			                    _px, _w, _h);

			/* the title bar (matching the mockup): a thin peach top border,
			 * the dark navy fill, a white divider, and the title text inside.
			 * The mockup's title bars carry no window controls. */
			_h_line(x, y, w, _accent_r, _accent_g, _accent_b);
			_glass(x, y + 1, w, 36, 7, 10, 11, 220);
			_h_line(x, y + 37, w, 255, 255, 255);
			_text(s, x + 20, y + 11, 11.0f, _white(), title);
		}

		/* the hideable bottom panel: a glass strip with branding + running apps */
		void _panel(Surface<Pixel> &s, int y)
		{
			_glass(0, y, _w, _panel_h, 15, 22, 33, 235);
			_h_line(0, y,     _w, _accent_r, _accent_g, _accent_b);   /* accent top edge */
			_h_line(0, y + 1, _w, _accent_r, _accent_g, _accent_b);
			_draw_emblem(28, y + 30, 26);
			_draw_text(s, 60, y + 14, _white(), "HermOS");
			_draw_text(s, 60, y + 40, _muted(), "A More Human Computer");

			/* running cells as chips */
			int chip_x = 260;
			for (int i = 0; i < NUM_CELLS; ++i) {
				Cell_session *hosted = _gui_root.cells().at(i);
				if (!hosted) continue;
				_fill_rrect(chip_x, y + 22, 110, 24, 8, 25, 35, 50);
				_draw_text(s, chip_x + 10, y + 27, _white(),
				           _short_label(hosted->label().string()));
				chip_x += 122;
			}

			_draw_text(s, _w - 230, y + 14, _muted(), _clock());
			_draw_text(s, _w - 230, y + 40, _solar(), "move cursor away to hide");
		}

		/* window content lines, drawn below the title bar */
		void _win_lines(Surface<Pixel> &s, int x, int y, char const *lines[], int n)
		{
			for (int i = 0; i < n; ++i)
				_draw_text(s, x + 14, y + 38 + i * 18, _muted(), lines[i]);
		}

		/* a single agent entry in the right panel */
		void _agent_cell(Surface<Pixel> &s, int x, int y, int w, int h,
		                 char const *name, char const *status, bool running)
		{
			_fill_rrect(x, y, w, h, 8, running ? 40 : 46, running ? 54 : 50, running ? 66 : 56);
			_stroke_rrect(x, y, w, h, 8, 120, 135, 155);
			_disc(x + 20, y + h / 2, 7, running ? 255 : 90, running ? 140 : 110, running ? 40 : 120);
			_draw_text(s, x + 36, y + h / 2 - 8, _white(), name);
			_draw_text(s, x + 36, y + h / 2 + 8, _muted(), status);
			if (running)
				_glyph_ellipsis(x + w - 16, y + h / 2);
			else {
				_glyph_play(x + w - 38, y + h / 2);
				_glyph_ellipsis(x + w - 16, y + h / 2);
			}
		}

		/* ---- Phase 1d UI primitives ---- */

		void _text(Surface<Pixel> &s, int x, int y, float px, Color c, char const *t)
		{
			px *= 1.2f;   /* +20% base font size */
			_font.draw_text(s, x, y, px, c, t);
			if (px < 20.0f) _font.draw_text(s, x, y, px, c, t);  /* thicken tiny glyphs */
		}

		/* draw text, truncating with a trailing "..." to fit max_w pixels */
		void _clip_text(Surface<Pixel> &s, int x, int y, float px, int max_w,
		                Color c, char const *text)
		{
			px *= 1.2f;   /* +20% base font size */
			if (_font.text_width(px, text) <= max_w) {
				_font.draw_text(s, x, y, px, c, text);
				if (px < 20.0f) _font.draw_text(s, x, y, px, c, text);
				return;
			}
			size_t const n = Genode::strlen(text);
			size_t const cap = n < 63 ? n : 63;
			char buf[66];
			for (size_t len = cap; len > 0; --len) {
				Genode::memcpy(buf, text, len);
				buf[len] = '.'; buf[len + 1] = '.'; buf[len + 2] = '.'; buf[len + 3] = 0;
				if (_font.text_width(px, buf) <= max_w) {
					_font.draw_text(s, x, y, px, c, buf);
					if (px < 20.0f) _font.draw_text(s, x, y, px, c, buf);
					return;
				}
			}
		}

		void _button(Surface<Pixel> &s, int x, int y, int w, int h,
		             char const *label, bool accent)
		{
			_fill_rrect(x, y, w, h, h / 2, accent ? 255 : 40, accent ? 150 : 48, accent ? 40 : 60);
			_stroke_rrect(x, y, w, h, h / 2, accent ? 255 : 110, accent ? 170 : 135, accent ? 60 : 155);
			_text(s, x + 10, y + h / 2 - 8, 16.0f, accent ? Color::rgb(30, 16, 4) : _muted(), label);   /* dark on orange: white was not legible */
		}

		/* a round accent button with a crisp, centred +/- glyph (text glyphs are
		 * too faint at this size and the button label is left-aligned) */
		void _stepper_btn(Surface<Pixel> &s, int x, int y, int w, int h, bool plus)
		{
			_fill_rrect(x, y, w, h, h / 2, 255, 150, 40);
			_stroke_rrect(x, y, w, h, h / 2, 255, 170, 60);
			int const cx = x + w / 2, cy = y + h / 2;
			int const len = 14, bar = 3;
			_fill_rrect(cx - len / 2, cy - bar / 2, len, bar, bar / 2, 245, 248, 251);
			if (plus) _fill_rrect(cx - bar / 2, cy - len / 2, bar, len, bar / 2, 245, 248, 251);
		}

		void _progress(int x, int y, int w, int h, int pct)
		{
			_fill_rrect(x, y, w, h, h / 2, 46, 52, 58);
			_stroke_rrect(x, y, w, h, h / 2, 120, 135, 155);
			int const fw = w * pct / 100;
			if (fw >= 4) _fill_rrect(x + 2, y + 2, fw - 4, h - 4, (h - 4) / 2, 255, 150, 40);
		}

		void _check_row(Surface<Pixel> &s, int x, int y, int max_w, char const *label, bool done)
		{
			_disc(x + 6, y + 9, 7, done ? 255 : 52, done ? 150 : 60, done ? 40 : 70);
			if (done) _glyph_check(x + 6, y + 9);
			_clip_text(s, x + 22, y, 18.0f, max_w, done ? _white() : _muted(), label);
		}

		/* left sidebar menu inside a window */
		void _menu(Surface<Pixel> &s, int x, int y, int w, char const *items[], int n, int sel)
		{
			for (int i = 0; i < n; ++i) {
				int const iy = y + 36 + i * 20;
				if (i == sel) {
					_fill_rrect_glass(x + 8, iy - 15, w - 16, 23, 6, 255, 150, 40, 40);
					_clip_text(s, x + 12, iy - 9, 13.0f, w - 22, _white(), items[i]);
				} else {
					_clip_text(s, x + 12, iy - 9, 13.0f, w - 22, _muted(), items[i]);
				}
			}
		}

		/* a single agent card with an icon dot, status, optional progress bar */
		void _agent_card(Surface<Pixel> &s, int x, int y, int w, int h,
		                 char const *name, char const *status,
		                 uint8_t ir, uint8_t ig, uint8_t ib, int pct)
		{
			_fill_rrect(x, y, w, h, 8, 40, 54, 66);
			_stroke_rrect(x, y, w, h, 8, 120, 135, 155);
			_disc(x + 16, y + 16, 8, ir, ig, ib);
			_clip_text(s, x + 34, y + 8, 9.5f, w - 62, _white(), name);
			_clip_text(s, x + 34, y + 26, 8.0f, w - 62, _muted(), status);
			if (pct >= 0) _progress(x + 34, y + 44, w - 56, 6, pct);
			_glyph_play(x + w - 32, y + h - 14);
			_glyph_ellipsis(x + w - 14, y + h - 14);
		}

		/* ===================================================================
		 * ImGui-derived widget toolkit (REA-extracted from imgui v1.91.5).
		 *   GetFrameHeight() = FontSize + 2*FramePadding.y     (imgui.cpp:11038)
		 *   ButtonEx size    = text_size + 2*FramePadding      (widgets:731)
		 *   Text align       = min + (avail - text_size)*align (imgui.cpp:3576)
		 *   Checkbox square  = GetFrameHeight(); label_x = square + ItemInnerSpacing.x;
		 *   Checkmark pad    = square/6                        (widgets:1149/1199/1203)
		 *   Vertical rhythm  = next_y = y + h + ItemSpacing.y  (imgui.cpp:10805)
		 * =================================================================== */
		static constexpr int kFramePaddingX   = 4;   /* FramePadding.x     */
		static constexpr int kFramePaddingY   = 3;   /* FramePadding.y     */
		static constexpr int kItemSpacingY    = 4;   /* ItemSpacing.y      */
		static constexpr int kItemInnerSpaceX = 4;   /* ItemInnerSpacing.x */

		struct Widget { int x, y, w, h; };

		static int im_next_y(int y, int h) { return y + h + kItemSpacingY; }

		/* draw_rect: the RenderFrame primitive (filled rounded rect) */
		void draw_rect(Widget const &w, int radius, uint8_t r, uint8_t g, uint8_t b)
		{
			_fill_rrect(w.x, w.y, w.w, w.h, radius, r, g, b);
		}

		/* draw_text: RenderTextClippedEx's align step, verbatim:
		 *   pos = pos_min + (pos_max - pos_min - text_size) * align */
		void draw_text(Surface<Pixel> &s, Widget const &w, int px, Color c,
		               char const *text, float ax, float ay)
		{
			float const sp = (float)px * 1.2f;   /* +20% base font size */
			int const tw = _font.text_width(sp, text);
			int const tx = w.x + int((w.w - tw) * ax);
			int const ty = w.y + int((w.h - (int)sp) * ay);
			_text(s, tx, ty, (float)px, c, text);
		}

		/* draw_button: ButtonEx math — size = text + 2*FramePadding, text centered */
		Widget draw_button(Surface<Pixel> &s, char const *label, int x, int y,
		                   int px, bool accent)
		{
			int const bw = _font.text_width((float)px, label) + 2 * kFramePaddingX;
			int const bh = px + 2 * kFramePaddingY;      /* GetFrameHeight */
			Widget bb { x, y, bw, bh };
			draw_rect(bb, bh / 2, accent ? 255 : 40, accent ? 150 : 48, accent ? 40 : 60);
			draw_text(s, bb, px, _white(), label, 0.5f, 0.5f);   /* ButtonTextAlign */
			return bb;
		}

		/* draw_checklist_item: Checkbox math — square=FrameHeight, label at
		 * square + ItemInnerSpacing.x, checkmark pad = square/6 */
		Widget draw_checklist_item(Surface<Pixel> &s, char const *label, int x, int y,
		                           int px, bool checked)
		{
			int const square = px + 2 * kFramePaddingY;      /* GetFrameHeight */
			_fill_rrect(x, y, square, square, 4, 40, 48, 60);
			_stroke_rrect(x, y, square, square, 4, 120, 135, 155);
			if (checked)
				_glyph_check(x + square / 2, y + square / 2);
			int const lx = x + square + kItemInnerSpaceX;
			_text(s, lx, y + (square - px) / 2, (float)px, _white(), label);
			return Widget { x, y, square + kItemInnerSpaceX + _font.text_width((float)px, label), square };
		}

		/* ---- the two spec'd cell bodies (Welcome, System) ---- */

		void draw_welcome_cell(int x, int y, int w, int h)
		{
			Surface<Pixel> s(_px, Area(unsigned(_w), unsigned(_h)));

			/* the HermOS logo (PNG from /assets/logo.png) */
			_draw_icon("logo", x + 28, y + 58);

			/* the heading + subtitle */
			_text(s, x + 20, y + 42, 12.0f, _white(), "Welcome to HermOS");
			_text(s, x + 20, y + 58, 9.0f, _muted(), "A More Human Computer");

			/* the checklist via the ImGui checkbox math + ItemSize rhythm */
			char const *steps[5] = { "Detect your computer", "Choose installation target",
			                         "Review installation plan", "Install HermOS", "Complete" };
			int iy = y + 78;
			for (int i = 0; i < 5; ++i) {
				Widget it = draw_checklist_item(s, steps[i], x + 50, iy, 11, i < 1);
				iy = im_next_y(iy, it.h);
			}

			/* the Continue button (ButtonEx math) */
			draw_button(s, "Continue +", x + w - 96, y + h - 31, 11, true);
		}

		void draw_system_cell(int x, int y, int w, int h)
		{
			Surface<Pixel> s(_px, Area(unsigned(_w), unsigned(_h)));

			/* the left navigation list */
			char const *menu[10] = { "System", "Hardware", "Storage", "Network", "Displays",
			                         "Audio", "Users", "Updates", "Security", "About" };
			_menu(s, x + 8, y + 26, 76, menu, 10, 0);

			/* the vertical separator between the list and the content */
			_v_line(x + 84, y + 32, h - 74, 90, 105, 125);

			/* the right column via the ImGui text-align math (left-aligned) */
			char const *lines[7] = { "HermOS 0.1 (Prototype)", "Architecture  x86_64 (NOVA)",
			                         "Memory  6.1 GB / 16 GB", "CPU  8 cores (QEMU)",
			                         "Graphics  Virtio-GPU", "Disk  20 GB",
			                         "Uptime  2 hours 14 min" };
			int ly = y + 44;
			for (int i = 0; i < 7; ++i) {
				Widget line { x + 96, ly, w - 108, 16 };
				draw_text(s, line, 11, _white(), lines[i], 0.0f, 0.0f);
				ly = im_next_y(ly, 16);
			}
		}

		/* blit the pristine wallpaper (aspect-fill, centered crop) into a rect */
		void _blit_wallpaper_region(int dx, int dy, int dw, int dh)
		{
			if (!_wall_rgb || dw <= 0 || dh <= 0) return;
			int sw = _w, sh = _h, sx = 0, sy = 0;
			if (sw * dh > sh * dw) { int const nw = sh * dw / dh; sx = (sw - nw) / 2; sw = nw; }
			else                  { int const nh = sw * dh / dw; sy = (sh - nh) / 2; sh = nh; }
			for (int py = 0; py < dh; ++py) {
				int const wy = sy + py * sh / dh;
				for (int px = 0; px < dw; ++px) {
					int const wx = sx + px * sw / dw;
					uint8_t const *src = _wall_rgb + (wy * _w + wx) * 3;
					_set(dx + px, dy + py, src[0], src[1], src[2]);
				}
			}
		}

		/* ---- the six concept windows (2x3 grid) ---- */

		void _win_welcome(Surface<Pixel> &s, int x, int y, int w, int h)
		{
			/* LEFT pane (visual half): the scenic background + big emblem + wordmark */
			int const pw = w * 46 / 100;
			int const pcx = x + pw / 2;
			_blit_wallpaper_region(x + 4, y + 4, pw - 6, h - 8);
			_draw_emblem(pcx, y + h * 40 / 100, 42);
			_text(s, pcx - _font.text_width(22.0f, "HermOS") / 2, y + h * 58 / 100, 22.0f, _white(), "HermOS");
			_text(s, pcx - _font.text_width(11.0f, "A MORE HUMAN COMPUTER") / 2, y + h * 70 / 100, 11.0f, _muted(), "A MORE HUMAN COMPUTER");

			/* RIGHT pane: the title + the checklist + the Continue button */
			int const rx = x + pw + 10;
			_text(s, rx, y + 20, 24.0f, _white(), "Welcome to HermOS");
			char const *steps[5] = { "Detect your computer", "Choose installation target",
			                         "Review installation plan", "Install HermOS", "Complete" };
			for (int i = 0; i < 5; ++i)
				_check_row(s, rx, y + 52 + i * 26, w - pw - 22, steps[i], i < 1);

			_button(s, x + w - 100, y + h - 36, 90, 24, "Continue", true);
		}

		void _win_system(Surface<Pixel> &s, int x, int y, int w, int h)
		{
			char const *menu[10] = { "Overview", "Hardware", "Storage", "Network", "Displays",
			                         "Audio", "Users", "Updates", "Security", "About" };
			_menu(s, x + 8, y + 26, 76, menu, 10, 0);
			_v_line(x + 84, y + 32, h - 74, 90, 105, 125);

			int const cx = x + 96;
			char const *specs[7] = { "Version 0.1", "Arch  x86_64", "Uptime  2h 14m",
			                         "CPU  6.1/16 GB", "Cores  8", "GPU  VirtIO", "Disk  20 GB" };
			for (int i = 0; i < 7; ++i)
				_clip_text(s, cx, y + 42 + i * 20, 14.0f, w - 108, _white(), specs[i]);
		}

		/* draw the real wallpaper image (or a dark fallback if it failed to load) */
		void _blit_wallpaper()
		{
			if (!_wall_rgb) {
				for (int y = 0; y < _h; ++y) {
					uint8_t const v = uint8_t(12 + y * 40 / _h);
					for (int x = 0; x < _w; ++x) _set(x, y, v, uint8_t(v + 8), uint8_t(v + 16));
				}
				return;
			}
			for (int y = 0; y < _h; ++y)
				for (int x = 0; x < _w; ++x) {
					int const i = (y * _w + x) * 3;
					_set(x, y, _wall_rgb[i], _wall_rgb[i + 1], _wall_rgb[i + 2]);
				}
		}

		void _draw_text(Surface<Pixel> &s, int x, int y, Color c, char const *text)
		{
			_font.draw_text(s, x, y, 16.0f, c, text);
		}

		/* per-cell geometry: HARDCODED (theme engine bypassed).
		 * Exact pixel values for a 1920x1080 layout. */
		static constexpr int NUM_CELLS = 6;
		static constexpr int MIN_CELL_W = 120, MIN_CELL_H = 90;

		struct Cell_geom { int x, y, w, h; };
		bool      _maxed[NUM_CELLS]   { };    /* the Cell is maximized (a second press restores it) */
		Cell_geom _pre_max[NUM_CELLS] { };    /* its geometry before it was maximized */
		Cell_geom _geom[NUM_CELLS] {
			{  150, 300, 450, 300 },  /* 0: Welcome          */
			{  630, 300, 450, 300 },  /* 1: System           */
			{ 1110, 300, 380, 300 },  /* 2: Files            */
			{  150, 630, 450, 300 },  /* 3: Hydroponics      */
			{  630, 630, 450, 300 },  /* 4: Create Worker    */
			{ 1110, 630, 380, 300 },  /* 5: Updates          */
		};
		int _chamfer[NUM_CELLS] { 15, 15, 15, 15, 15, 15 };  /* % of min(w,h) */

		/* Step 2: the per-slot decoration state (see the enum below). */
		Cell_state _cell_state[NUM_CELLS] {
			CELL_ACTIVE, CELL_INACTIVE, CELL_INACTIVE,
			CELL_INACTIVE, CELL_INACTIVE, CELL_INACTIVE };

		/* Phase A: the dynamic Cell tiling. The Cells stay the octagonal,
		 * resizable, dynamic units; the tiling is one managed arrangement of
		 * them (the master-stack), toggled with Meta+T. The region comes from
		 * the theme's slot grid — no hardcoded geometry. */
		bool _tiled { false };
		bool _meta_down { false }, _meta_alone { false };   /* alone: no other key while it is down */
		bool _tile_snapshot { false };
		Cell_geom _tile_orig[NUM_CELLS] { };
		int _tile_rx { 0 }, _tile_ry { 0 }, _tile_rw { 0 }, _tile_rh { 0 };

		/* KDE-style quick-tile: configurable split ratios + a stable work-area
		 * snapshot so Meta+R restores the theme grid. */
		int  _quick_hsplit { 50 }, _quick_vsplit { 50 };
		bool _quick_snapped { false };
		Cell_geom _quick_orig[NUM_CELLS] { };
		int  _quick_rx { 0 }, _quick_ry { 0 }, _quick_rw { 0 }, _quick_rh { 0 };

		/*
		 * The work area Cells may use (Plasma clientArea()): the screen minus the struts of the
		 * panels that are permanently shown, minus the right pane (and its slim bar). Maximise,
		 * quick-tile and the edge snap all use this one rectangle, so a Cell never reaches under a panel.
		 */
		Cell_geom _work_area() const
		{
			Scene::Map const m = Scene::map_for(_w, _h);
			Scene::Rect const area = Scene::client_area(
				{ 0, 0, float(_w), float(_h) },
				{ Scene::Edge::Left,   _sstate.left.mode,   _sstate.left.thickness * m.k,   _sstate.left.t,   _sstate.left.pinned,   false },
				{ Scene::Edge::Bottom, _sstate.bottom.mode, _sstate.bottom.thickness * m.k, _sstate.bottom.t, _sstate.bottom.pinned, false });
			return Cell_geom { int(area.x), int(area.y), int(area.w) - _sb_w_live(), int(area.h) - _dock_y_offset };
		}

		/* the tiling region = the work area */
		void _tile_snapshot_region()
		{
			Cell_geom const wa = _work_area();
			_tile_rx = wa.x; _tile_ry = wa.y;
			_tile_rw = wa.w; _tile_rh = wa.h;
		}

		/* the master-stack: the focused Cell owns the master (the left 55%),
		 * the remaining Cells stack on the right, heights divided evenly */
		void _apply_tile_layout()
		{
			if (!_tile_snapshot) {
				for (int i = 0; i < NUM_CELLS; ++i) _tile_orig[i] = _geom[i];
				_tile_snapshot_region();
				_tile_snapshot = true;
			}

			int const gap    = 10;
			int const master = _focus_idx();
			int const mw     = _tile_rw * 55 / 100 - gap / 2;

			_geom[master].x = _tile_rx;
			_geom[master].y = _tile_ry;
			_geom[master].w = mw;
			_geom[master].h = _tile_rh;

			int n = 0;
			for (int i = 0; i < NUM_CELLS; ++i) if (i != master) ++n;
			if (!n) return;

			int const sx = _tile_rx + mw + gap;
			int const sw = _tile_rw - mw - gap;
			int const sh = (_tile_rh - (n - 1) * gap) / n;

			int y = _tile_ry;
			for (int i = 0; i < NUM_CELLS; ++i) {
				if (i == master) continue;
				_geom[i].x = sx;
				_geom[i].y = y;
				_geom[i].w = sw;
				_geom[i].h = sh;
				y += sh + gap;
			}
		}

		void _toggle_tile()
		{
			_tiled = !_tiled;
			if (_tiled) {
				_apply_tile_layout();
				log("HermOS: Cells tiled (master-stack)");
			} else if (_tile_snapshot) {
				for (int i = 0; i < NUM_CELLS; ++i) _geom[i] = _tile_orig[i];
				_tile_snapshot = false;
				log("HermOS: Cells restored to the theme grid");
			}
			_dirty = true;
		}

		/* KDE quick-tile: snap the focused Cell to a fraction of the work area.
		 * modes: 0 left, 1 right, 2 top, 3 bottom, 4 tl, 5 tr, 6 bl, 7 br,
		 *        8 maximize, 9 restore. Split ratios are % of the work area. */
		void _quick_tile(int mode)
		{
			int const idx = _focus_idx();
			if (idx < 0 || idx >= NUM_CELLS) return;

			if (mode == 9) {   /* restore the theme grid */
				if (_quick_snapped) {
					for (int i = 0; i < NUM_CELLS; ++i) _geom[i] = _quick_orig[i];
					_quick_snapped = false;
					_dirty = true;
					log("HermOS: quick-tile restore");
				}
				return;
			}

			if (!_quick_snapped) {
				for (int i = 0; i < NUM_CELLS; ++i) _quick_orig[i] = _geom[i];
				_tile_snapshot_region();   /* the work area = the slot-grid bbox */
				_quick_rx = _tile_rx; _quick_ry = _tile_ry;
				_quick_rw = _tile_rw; _quick_rh = _tile_rh;
				_quick_snapped = true;
			}

			_tile_snapshot_region();
			_quick_rx = _tile_rx; _quick_ry = _tile_ry; _quick_rw = _tile_rw; _quick_rh = _tile_rh;
			int const rx = _quick_rx, ry = _quick_ry, rw = _quick_rw, rh = _quick_rh;
			if (rw <= 0 || rh <= 0) return;
			int const gap = 10;
			int const hs  = _quick_hsplit, vs = _quick_vsplit;   /* % */

			Cell_geom g { rx, ry, rw, rh };
			switch (mode) {
			case 0: g.w = rw*hs/100 - gap/2; break;                                    /* left   */
			case 1: g.x = rx + rw*hs/100 + gap/2; g.w = rw - rw*hs/100 - gap/2; break; /* right  */
			case 2: g.h = rh*vs/100 - gap/2; break;                                    /* top    */
			case 3: g.y = ry + rh*vs/100 + gap/2; g.h = rh - rh*vs/100 - gap/2; break; /* bottom */
			case 4: g.w = rw*hs/100 - gap/2; g.h = rh*vs/100 - gap/2; break;           /* tl     */
			case 5: g.x = rx + rw*hs/100 + gap/2; g.w = rw - rw*hs/100 - gap/2;
			        g.h = rh*vs/100 - gap/2; break;                                    /* tr     */
			case 6: g.w = rw*hs/100 - gap/2;
			        g.y = ry + rh*vs/100 + gap/2; g.h = rh - rh*vs/100 - gap/2; break; /* bl     */
			case 7: g.x = rx + rw*hs/100 + gap/2; g.w = rw - rw*hs/100 - gap/2;
			        g.y = ry + rh*vs/100 + gap/2; g.h = rh - rh*vs/100 - gap/2; break; /* br     */
			case 8: break;   /* maximize = the full work area */
			default: return;
			}
			_geom[idx] = g;
			_dirty = true;
			log("HermOS: quick-tile mode ", mode, " -> (", g.x, ",", g.y, " ",
			    g.w, "x", g.h, ")");
		}

		int _draw_order[NUM_CELLS] { 0, 1, 2, 3, 4, 5 };  /* bottom -> top */

		/* drag / resize state */
		enum Drag_mode { DRAG_NONE = 0, DRAG_MOVE, DRAG_RESIZE };
		int       _drag_mode { DRAG_NONE };
		int       _drag_cell { -1 };
		int       _drag_edge { 0 };   /* bitmask: 1=left 2=right 4=top 8=bottom */
		int       _drag_off_x { 0 }, _drag_off_y { 0 };  /* move grab offset */
		int       _drag_sx { 0 }, _drag_sy { 0 };        /* resize grab origin */
		Cell_geom _drag_orig { };

		/* hideable bottom panel (slides up when the cursor hits the bottom edge) */
		bool _bottom_panel_visible { false };
		int  _panel_y { 0 };          /* top Y of the panel; init to _h in the ctor */

		/* theme state: BYPASSED. These are the hardcoded colors.
		 * Glass: RGB(13, 18, 30) at alpha 220. Active border: RGB(253, 173, 85).
		 * Inactive border: RGB(252, 252, 253). */
		uint8_t _active_r   { 254 }, _active_g   { 186 }, _active_b   { 121 };
		unsigned _active_a  { 255 };
		uint8_t _inactive_r { 252 }, _inactive_g { 252 }, _inactive_b { 253 };
		unsigned _inactive_a { 255 };
		uint8_t _paused_r   { 150 }, _paused_g   { 150 }, _paused_b   { 150 };
		unsigned _paused_a  { 255 };
		uint8_t _glass_r    {  13 }, _glass_g    {  18 }, _glass_b    {  30 };
		unsigned _glass_a   { 220 };
		uint8_t _dock_r     {  46 }, _dock_g     {  50 }, _dock_b     {  56 };
		int _sb_x { 901 }, _sb_y { 77 }, _sb_w { 102 }, _sb_h { 614 };
		/* width the right group (pane or slim bar, plus the rail) takes right now: Cells keep clear of it */
		int _sb_w_live() const
		{
			/* the rail's left edge is at x 1082 of the design, and the group stands at the real right
			 * edge: m.ox further right than the centred design on wide screens (1920x1080) */
			Scene::Map const m = Scene::map_for(_w, _h);
			float const open   = float(_w) - m.X(1080.0f) - m.ox;                                    /* pane and rail */
			float const closed = float(_w) - m.X(Scene::DW - _sstate.right_slim) - m.ox;             /* the slim bar stays */
			float const t      = _sstate.right.t;
			return int(open * t + closed * (1.0f - t));
		}

		/* Step 3: the normalized snap slots from the theme_state report */
		enum { MAX_SNAPS = 4 };
		struct Snap_def { char id[16]; int x_pct, w_pct; bool valid; };
		Snap_def _snaps[MAX_SNAPS] { };
		int      _snap_count { 0 };
		uint8_t _sidebar_r  {  19 }, _sidebar_g  {  29 }, _sidebar_b  {  42 };
		uint8_t _accent_r   { 254 }, _accent_g   { 186 }, _accent_b   { 121 };
		int     _panel_h    { 150 };
		int     _theme_font {  12 };

		Constructible<Attached_rom_dataspace> _theme_state { };
		Signal_handler<Main> _theme_sigh { _env.ep(), *this, &Main::_handle_theme };

		/* Step 1: theme_engine as a child of the desktop (the spawn policy) */
		Constructible<Theme_child_policy> _theme_child { };

		/* Step 5b: agents_sidebar as a child of the desktop */
		Constructible<Sidebar_child_policy> _sidebar_child { };

		/* the dock: the bottom_dock's dock_state ROM drives the Y-offset.
		 * When visible (height H), every slot renders H pixels higher:
		 * final_y = cell.y - _dock_y_offset */
		Attached_rom_dataspace _dock_state_rom { _env, "dock_state" };
		Signal_handler<Main> _dock_sigh { _env.ep(), *this, &Main::_handle_dock };
		int _dock_y_offset { 0 };

		int _cell_w(int i) const { return _geom[i].w; }
		int _cell_h(int i) const { return _geom[i].h; }
		int _win_x(int i) const { return _geom[i].x; }
		int _win_y(int i) const { return _geom[i].y - _dock_y_offset; }

		/* dynamic grid math: 3 cols x 2 rows in the bottom band.
		 * cell_w = (W - padding) / 3 ; cell_h = (available_h - padding) / 2 */
		void _compute_grid()
		{
			int const pad = 24, gap = 14;
			int const cell_w = (_w - pad * 2 - gap * 2) / 3;
			int const top    = _h * 54 / 100;
			int const bot    = _h - 8;
			int const cell_h = (bot - top - gap) / 2;
			for (int i = 0; i < NUM_CELLS; ++i) {
				int const c = i % 3, r = i / 3;
				_geom[i].x = pad + c * (cell_w + gap);
				_geom[i].y = top + r * (cell_h + gap);
				_geom[i].w = cell_w;
				_geom[i].h = cell_h;
				_chamfer[i] = 10;
			}
		}
		int _focus_idx() const { int i = _gui_root.cells().focused_index(); return i < 0 ? 0 : i; }
		int _focus_cy() const { return _win_y(_focus_idx()) + _cell_h(_focus_idx()) / 2; }
		int _ctrl_lx()  const { return _win_x(_focus_idx()) + 16; }
		int _ctrl_rx()  const { return _win_x(_focus_idx()) + _cell_w(_focus_idx()) - 16; }

		/* RTC-backed wall clock for the taskbar */
		Constructible<Rtc::Connection> _rtc { };
		Genode::String<48> _clock_buf { };

		static char const *_month_name(unsigned m)
		{
			static char const *names[12] = {
				"Jan","Feb","Mar","Apr","May","Jun",
				"Jul","Aug","Sep","Oct","Nov","Dec" };
			return (m >= 1 && m <= 12) ? names[m - 1] : "---";
		}

		int _zone { 0 }, _tz { 0x7fff };     /* Zone::list; minutes the programs know about */

		/* the clock of the computer runs in UTC: the time on the wall. Tells the programs when it changes */
		Zone::Time _wall()
		{
			Rtc::Timestamp const t = _rtc->current_time();
			int64_t const utc = Zone::unix_time({ int(t.year), int(t.month), int(t.day), int(t.hour), int(t.minute), int(t.second) });
			int const m = Zone::offset(Zone::list[_zone], utc);
			if (m != _tz) { _tz = m; _tz_changed = true; }
			return Zone::time(utc + m * 60);
		}
		bool _tz_changed { false };

		char const *_clock()
		{
			if (_rtc.constructed()) {
				Zone::Time const ts = _wall();
				_clock_buf = Genode::String<48>(
					ts.day, " ", _month_name(unsigned(ts.month)), " ", ts.year, "  ",
					ts.hour, ":", (ts.minute < 10 ? "0" : ""), ts.minute);
			} else {
				_clock_buf = Genode::String<48>("-- --- ---- --:--");
			}
			return _clock_buf.string();
		}

		static char const *_short_label(char const *l)
		{
			char const *last = l;
			for (char const *p = l; *p; ++p)
				if (p[0] == '-' && p[1] == '>' && p[2] == ' ') last = p + 3;
			return last;
		}

		/* arrow cursor mask, built once per screen height: fill and outline coverage 0..255 */
		enum { CUR_MAX_W = 40, CUR_MAX_H = 56 };
		uint8_t _cur_fill[CUR_MAX_H][CUR_MAX_W] { };
		uint8_t _cur_line[CUR_MAX_H][CUR_MAX_W] { };
		int     _cur_mw { 0 }, _cur_mh { 0 }, _cur_for_h { -1 };

		static bool _in_arrow(float x, float y)
		{
			static float const P[7][2] = { { 0, 0 }, { 0, 17 }, { 4.2f, 13.2f }, { 7.0f, 19.6f },
			                               { 9.7f, 18.5f }, { 6.9f, 12.4f }, { 12.2f, 12.4f } };
			bool in = false;
			for (int i = 0, j = 6; i < 7; j = i++) {
				float const xi = P[i][0], yi = P[i][1], xj = P[j][0], yj = P[j][1];
				if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi) + xi)) in = !in;
			}
			return in;
		}

		void _build_cursor_mask()
		{
			float const sc = _h >= 1400 ? 2.0f : (_h >= 1000 ? 1.5f : 1.0f);
			_cur_mw = _min2(CUR_MAX_W, int(13.0f * sc) + 4);
			_cur_mh = _min2(CUR_MAX_H, int(21.0f * sc) + 4);
			float const r = 1.15f / sc;   /* outline width: about one screen pixel */
			for (int py = 0; py < _cur_mh; ++py)
				for (int px = 0; px < _cur_mw; ++px) {
					int f = 0, o = 0;
					for (int sy = 0; sy < 4; ++sy)
						for (int sx = 0; sx < 4; ++sx) {
							float const x = (float(px - 1) + (float(sx) + 0.5f) / 4.0f) / sc;
							float const y = (float(py - 1) + (float(sy) + 0.5f) / 4.0f) / sc;
							if (_in_arrow(x, y)) { f++; continue; }
							if (_in_arrow(x - r, y) || _in_arrow(x + r, y) || _in_arrow(x, y - r) || _in_arrow(x, y + r)
							 || _in_arrow(x - r * 0.7f, y - r * 0.7f) || _in_arrow(x + r * 0.7f, y - r * 0.7f)
							 || _in_arrow(x - r * 0.7f, y + r * 0.7f) || _in_arrow(x + r * 0.7f, y + r * 0.7f)) o++;
						}
					_cur_fill[py][px] = uint8_t(f * 255 / 16);
					_cur_line[py][px] = uint8_t(o * 255 / 16);
				}
			_cur_for_h = _h;
		}

		/* draws the cursor into _px; colours are blended over the clean frame when there is one */
		void _cursor()
		{
			if (_cur_for_h != _h) _build_cursor_mask();
			int const x0 = _pointer_x - 1, y0 = _pointer_y - 1;
			Pixel const *base = _clean_valid ? _back_px : _px;
			for (int py = 0; py < _cur_mh; ++py) {
				int const y = y0 + py;
				if (y < 0 || y >= _h) continue;
				for (int px = 0; px < _cur_mw; ++px) {
					int const x = x0 + px;
					if (x < 0 || x >= _w) continue;
					unsigned const f = _cur_fill[py][px], o = _cur_line[py][px];
					if (!f && !o) continue;
					Pixel const b = base[y * _w + x];
					unsigned r = b.r(), g = b.g(), bl = b.b();
					/* dark outline, then Solar Orange fill */
					r  = (r  * (255 - o) + 18 * o) / 255;
					g  = (g  * (255 - o) + 14 * o) / 255;
					bl = (bl * (255 - o) + 10 * o) / 255;
					r  = (r  * (255 - f) + 255 * f) / 255;
					g  = (g  * (255 - f) + 138 * f) / 255;
					bl = (bl * (255 - f) +  31 * f) / 255;
					_px[y * _w + x] = Pixel(uint8_t(r), uint8_t(g), uint8_t(bl));
				}
			}
			_cur_x = x0; _cur_y = y0; _cur_w = _cur_mw; _cur_h = _cur_mh;
		}

		/* ---- the greeting when another AI answers (greeting.h) ----
		 * It lies over everything but the pointer and never touches the clean frame: each step
		 * brings back what is below it and draws the figure again. */
		Constructible<Attached_rom_dataspace> _greet_rom { };
		Greeting::Show _greet_show { };
		bool     _greeting   { false };
		uint64_t _greet_t0   { 0 };
		Greeting::Look _greet_look { -1, 0, 0, 0 };
		Png_rgba _greet_pic  { nullptr, 0, 0 }, _greet_say { nullptr, 0, 0 };
		int      _greet_pic_at { -1 };

		int _greet_x() const { return _w - _sb_w_live() - int(Greeting::W) - int(Greeting::SLIDE) - 8; }
		int _greet_y() const { return _h - int(Greeting::H) - 44; }

		void _greet_free(Png_rgba &p) { if (p.px) _stb_free(p.px); p = { nullptr, 0, 0 }; }

		void _greet_start()
		{
			_greet_end();
			if (!_scene_ready || !_back_px || _w < 900 || _h < 600) return;
			try {
				if (!_greet_rom.constructed()) _greet_rom.construct(_env, "greetings.bin");
				if (!_greet_rom->valid() || !_greet_show.open(_greet_rom->local_addr<unsigned char const>(), _greet_rom->size())) return;
			} catch (...) { log("HermOS: no greetings"); return; }
			using namespace Greeting;
			char const *const id = _ai_ready() ? Ai::providers[_ai].id : "";
			bool const mistral = Ai::same(id, "mistral");
			_greet_show.who  = !*id ? SHIRO : mistral ? MADAME : MONSIEUR;
			_greet_show.says = !*id ? HELLO : mistral ? FRANCE : Ai::same(id, "deepseek") ? CHINESE : AMERICAN;
			unsigned const again = _greet_show.costume;
			_greet_show.costume = unsigned(_timer.elapsed_ms()/7 % COSTUMES);
			if (_greet_show.costume == again) _greet_show.costume = (again + 1) % COSTUMES;
			Picture const say = _greet_show.picture(_greet_show.says_picture());
			if (say.png) _greet_say = load_png_rgba(say.png, say.size);
			_greet_t0 = _timer.elapsed_ms(); _greet_look = { -1, 0, 0, 0 }; _greeting = true;
			log("HermOS: greeting ", unsigned(_greet_show.who), " in costume ", _greet_show.costume);
		}

		void _greet_blend(Png_rgba const &p, int X, int Y, int alpha)
		{
			if (!p.px || alpha <= 0) return;
			for (int y = _max2(0, -Y); y < p.h && Y + y < _h; ++y) for (int x = _max2(0, -X); x < p.w && X + x < _w; ++x) {
				unsigned char const *const s = p.px + 4*(size_t(y)*size_t(p.w) + size_t(x));
				unsigned const a = unsigned(s[3])*unsigned(alpha)/255;
				if (!a) continue;
				Pixel &d = _px[size_t(Y + y)*size_t(_w) + size_t(X + x)];
				d = Pixel(uint8_t((s[0]*a + d.r()*(255 - a))/255), uint8_t((s[1]*a + d.g()*(255 - a))/255), uint8_t((s[2]*a + d.b()*(255 - a))/255));
			}
		}

		/* the figure over what is there now */
		void _greet_draw()
		{
			if (!_greeting || _greet_look.picture < 0) return;
			if (_greet_pic_at != _greet_look.picture) {
				_greet_free(_greet_pic);
				Greeting::Picture const p = _greet_show.picture(_greet_look.picture);
				if (p.png) _greet_pic = load_png_rgba(p.png, p.size);
				_greet_pic_at = _greet_look.picture;
			}
			Greeting::Picture const p = _greet_show.picture(_greet_look.picture), b = _greet_show.picture(_greet_show.says_picture());
			int const X = _greet_x() + _greet_look.shift, Y = _greet_y();
			_greet_blend(_greet_pic, X + int(p.x), Y + int(p.y), _greet_look.alpha);
			_greet_blend(_greet_say, X + int(b.x), Y + int(b.y), _greet_look.says_alpha);
		}

		/* what is below it comes back */
		void _greet_erase()
		{
			if (!_clean_valid || !_back_px) return;
			int const x0 = _max2(0, _greet_x()), x1 = _min2(_w, _greet_x() + int(Greeting::W) + int(Greeting::SLIDE));
			for (int y = _max2(0, _greet_y()); y < _min2(_h, _greet_y() + int(Greeting::H)); ++y)
				if (x1 > x0) Genode::memcpy(_px + size_t(y)*size_t(_w) + x0, _back_px + size_t(y)*size_t(_w) + x0, size_t(x1 - x0) * 4);
		}

		void _greet_refresh()
		{
			int const x0 = _max2(0, _greet_x()), y0 = _max2(0, _greet_y());
			_fb.refresh(Rect(Point(x0, y0), Area(unsigned(_min2(_w, x0 + int(Greeting::W) + int(Greeting::SLIDE)) - x0), unsigned(_min2(_h, y0 + int(Greeting::H)) - y0))));
		}

		void _greet_end()
		{
			if (_greeting) { _greeting = false; if (_clean_valid) { _greet_erase(); _cursor(); _greet_refresh(); } }
			_greet_free(_greet_pic); _greet_free(_greet_say); _greet_pic_at = -1;
		}

		void _greet_tick()
		{
			if (!_greeting || !_clean_valid) return;
			uint64_t const t = _timer.elapsed_ms() - _greet_t0;
			if (t >= _greet_show.length() || _installer_mode) { _greet_end(); return; }
			Greeting::Look const l = _greet_show.at(unsigned(t));
			if (l.picture == _greet_look.picture && l.shift == _greet_look.shift && l.alpha == _greet_look.alpha && l.says_alpha == _greet_look.says_alpha) return;
			_greet_look = l;
			_greet_erase(); _greet_draw(); _cursor(); _greet_refresh();
		}

		bool _greet_click(int x, int y)
		{
			if (!_greeting || x < _greet_x() || y < _greet_y() || x >= _greet_x() + int(Greeting::W) + int(Greeting::SLIDE) || y >= _greet_y() + int(Greeting::H)) return false;
			_greet_end(); return true;
		}

		/* pointer moved and nothing else changed: repair the old cursor rect, draw the new one */
		void _move_cursor()
		{
			if (!_clean_valid || !_back_px) { _render(); return; }
			int const ox = _cur_x, oy = _cur_y, ow = _cur_w, oh = _cur_h;
			for (int y = _max2(0, oy); y < _min2(_h, oy + oh); ++y) {
				int const x = _max2(0, ox), xe = _min2(_w, ox + ow);
				if (xe > x) Genode::memcpy(_px + y * _w + x, _back_px + y * _w + x, size_t(xe - x) * 4);
			}
			if (_greeting) { _greet_erase(); _greet_draw(); }
			_cursor();
			if (_greeting) _greet_refresh();
			auto refresh = [&] (int x, int y, int w, int h) {
				int const x1 = _max2(0, x), y1 = _max2(0, y), x2 = _min2(_w, x + w), y2 = _min2(_h, y + h);
				if (x2 > x1 && y2 > y1) _fb.refresh(Rect(Point(x1, y1), Area(unsigned(x2 - x1), unsigned(y2 - y1))));
			};
			refresh(ox, oy, ow, oh);
			refresh(_cur_x, _cur_y, _cur_w, _cur_h);
		}

		/*
		 * Content area of Cell i, derived from the Cell's own octagon: the side and
		 * title margins are fixed frame furniture, the bottom margin grows with the
		 * chamfer so the lower corners keep clear of the diagonal edges.
		 */
		struct Content { int l, t, r, b, c, x, y, w, h; };

		Content _content(int i) const
		{
			Content k;
			k.w = _cell_w(i); k.h = _cell_h(i);
			k.x = _win_x(i);  k.y = _win_y(i);
			k.c = int(Scene::win_corner(float(k.w), float(k.h)));      /* same chamfer as the frame the scene draws */
			/* inscribed rectangle: with the strip height as top and bottom margin, the side margin
			 * that keeps all four corners clear of the diagonals (plus one border width) */
			int const border = 14, title = 38;
			int const side = _max2(border, k.c + border + 6 - title);
			k.l = k.x + side;   k.r = k.x + k.w - side;
			k.t = k.y + title;  k.b = k.y + k.h - title;
			return k;
		}

		/* horizontal extent of the inner octagon at screen row py (inside the frame border) */
		void _content_span(Content const &k, int py, int &xl, int &xr) const
		{
			/* the diagonal's inner edge sits one border-width (measured along x) inside the chamfer line */
			int const from_top = py - k.y, from_bot = k.y + k.h - 1 - py;
			int const d = from_top < from_bot ? from_top : from_bot;
			int const ins = _max2(0, k.c + 14 - d);
			xl = _max2(k.l, k.x + ins);
			xr = _min2(k.r, k.x + k.w - ins);
		}

		/* composite one hosted app's framebuffer into Cell i */
		void _blit_cell(int i, Cell_session *hosted)
		{
			if (!hosted || !hosted->fb_valid()) return;

			Pixel const *src = hosted->fb_pixels();
			int const sw = hosted->fb_w(), sh = hosted->fb_h();
			if (sw <= 0 || sh <= 0) return;

			Content const k = _content(i);
			if (k.r <= k.l || k.b <= k.t) return;

			/* the app lays itself out to the Cell (1:1); while a drag is running it is only stretched */
			if (_drag_mode == DRAG_NONE) hosted->set_content_size(unsigned(k.r - k.l), unsigned(k.b - k.t));

			/* The app lays out into the inscribed rectangle k.l..k.r x k.t..k.b, so the octagon's
			 * diagonals never cut its text. The band between that rectangle and the octagon is
			 * filled per side with the most common colour along that edge of the app (its
			 * background), so the app reaches the Cell's frame on every side: one shape, no
			 * rectangle inside the octagon (V10.5 on the N97). One colour per side, not the edge
			 * pixel per row: a per-row copy smeared Terminal text into the margin (V10.6 test). */
			struct Mode {
				uint32_t col[12] { }; unsigned cnt[12] { }; unsigned n { 0 };
				void add(uint32_t c) {
					for (unsigned i = 0; i < n; ++i) if (col[i] == c) { ++cnt[i]; return; }
					if (n < 12) { col[n] = c; cnt[n++] = 1; }
				}
				uint32_t best() const {
					unsigned b = 0; for (unsigned i = 1; i < n; ++i) if (cnt[i] > cnt[b]) b = i;
					return n ? col[b] : 0;
				}
			};
			auto rgb = [&] (int x, int y) {
				Pixel const &p = src[y * sw + x];
				return (uint32_t(p.r()) << 16) | (uint32_t(p.g()) << 8) | uint32_t(p.b());
			};
			int const ix = sw > 8 ? 2 : 0, iy = sh > 8 ? 2 : 0;
			Mode ml, mr, mt, mb;
			for (int y = 0; y < sh; y += 3) { ml.add(rgb(ix, y)); mr.add(rgb(sw - 1 - ix, y)); }
			for (int x = 0; x < sw; x += 3) { mt.add(rgb(x, iy)); mb.add(rgb(x, sh - 1 - iy)); }
			uint32_t const cl = ml.best(), cr = mr.best(), ct = mt.best(), cb = mb.best();

			Content full = k;
			full.l = k.x; full.r = k.x + k.w;             /* the span function clips to the octagon */
			int const top = k.t, bottom = k.y + k.h - 14;
			int const kw = k.r - k.l, kh = k.b - k.t;
			auto put = [&] (int px, int py, uint32_t c) {
				_set(px, py, uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)); };
			for (int py = top; py < bottom; ++py) {
				int xl, xr; _content_span(full, py, xl, xr);
				if (py >= k.b) { for (int px = xl; px < xr; ++px) put(px, py, cb); continue; }
				int const sy = (py - k.t) * sh / kh;
				Pixel const *row = src + sy * sw;
				int px = xl;
				for (; px < xr && px < k.l; ++px) put(px, py, cl);
				for (; px < xr && px < k.r; ++px) {
					Pixel const &p = row[(px - k.l) * sw / kw];
					_set(px, py, uint8_t(p.r()), uint8_t(p.g()), uint8_t(p.b()));
				}
				for (; px < xr; ++px) put(px, py, cr);
			}
			(void)ct;   /* the top edge meets the title strip directly (content starts at k.t) */

			/* the client's popups (menus, completer) on top, at their place relative to its window */
			_gui_root.cells().for_each_popup(i, [&] (Cell_session &p) {
				int dx, dy, dw, dh;
				if (!_popup_rect(k, *hosted, p, dx, dy, dw, dh)) return;
				Pixel const *ps = p.fb_pixels();
				int const pw = p.fb_w(), ph = p.fb_h();
				for (int py = dy; py < dy + dh; ++py) {
					if (py < k.t || py >= k.b) continue;
					Pixel const *row = ps + ((py - dy) * ph / dh) * pw;
					for (int px = dx; px < dx + dw; ++px) {
						if (px < k.l || px >= k.r) continue;
						Pixel const &c = row[(px - dx) * pw / dw];
						_set(px, py, uint8_t(c.r()), uint8_t(c.g()), uint8_t(c.b()));
					}
				}
			});
		}

		/* screen rectangle of a popup inside the Cell whose content rectangle is k */
		bool _popup_rect(Content const &k, Cell_session &main, Cell_session &p,
		                 int &dx, int &dy, int &dw, int &dh)
		{
			if (!p.fb_valid() || !p.has_view() || !main.fb_valid()) return false;
			int const sw = main.fb_w(), sh = main.fb_h(), kw = k.r - k.l, kh = k.b - k.t;
			if (sw <= 0 || sh <= 0 || kw <= 0 || kh <= 0) return false;
			auto const m = main.view_rect();   /* empty when the main window has no view yet */
			auto const r = p.view_rect();
			dx = k.l + (r.at.x - m.at.x) * kw / sw;
			dy = k.t + (r.at.y - m.at.y) * kh / sh;
			dw = int(r.area.w) * kw / sw;
			dh = int(r.area.h) * kh / sh;
			return dw > 0 && dh > 0;
		}

		/* the Cell's popup under a screen point, with the point in its buffer coordinates */
		Cell_session *_popup_at(int idx, Cell_session &main, int sx, int sy, int &ax, int &ay)
		{
			Cell_session *hit = nullptr;
			Content const k = _content(idx);
			_gui_root.cells().for_each_popup(idx, [&] (Cell_session &p) {
				int dx, dy, dw, dh;
				if (!_popup_rect(k, main, p, dx, dy, dw, dh)) return;
				if (sx < dx || sy < dy || sx >= dx + dw || sy >= dy + dh) return;
				hit = &p;
				ax = (sx - dx) * p.fb_w() / dw;
				ay = (sy - dy) * p.fb_h() / dh;
			});
			return hit;
		}

		/* composite every hosted app into its Cell */
		void _blit_all()
		{
			for (int i = 0; i < NUM_CELLS; ++i)
				_blit_cell(i, _gui_root.cells().at(i));
		}

		/* map a screen point into the hosted app's framebuffer coordinate space */
		void _cell_point(int sx, int sy, int idx, Cell_session *h, int &ax, int &ay)
		{
			Content const k = _content(idx);
			int const left = k.l, right = k.r, top = k.t, bottom = k.b;
			int const sw = h->fb_w(), sh = h->fb_h();
			if (right <= left || bottom <= top || sw <= 0 || sh <= 0) { ax = ay = 0; return; }
			int const cx = sx < left ? left : (sx >= right ? right - 1 : sx);
			int const cy = sy < top  ? top  : (sy >= bottom ? bottom - 1 : sy);
			ax = (cx - left) * sw / (right - left);
			ay = (cy - top)  * sh / (bottom - top);
		}

		/* forward a desktop input event into the hosted Cell (translated) */
		void _forward_input(Input::Event const &ev)
		{
			/* only the program in front gets mouse and keys, never one that is hidden or lies below another window */
			int const idx = _front_cell();
			Cell_session *h = idx < 0 ? nullptr : _gui_root.cells().at(idx);
			if (!h || _paused || !h->fb_valid() || _bar_focused || _installer_mode) return;
			if (idx != _gui_root.cells().focused_index()) { _gui_root.cells().focus(idx); _pointer_target = nullptr; }
			if (idx >= 0 && idx < MAX_APPS && _app_held[idx]) return;   /* on hold: keys must not pile up */

			/* pointer events go to a popup when the pointer is over it, keys to the main window */
			auto pointer_to = [&] (int sx, int sy) {
				int ax, ay;
				if (Cell_session *p = _popup_at(idx, *h, sx, sy, ax, ay)) {
					_pointer_target = p;
					p->submit_input(Input::Event(Input::Absolute_motion { ax, ay }));
					return;
				}
				/* tell the program that the pointer left it: the small apps save then, as the next click
				 * may close them */
				Content const k = _content(idx);
				bool const inside = sx >= k.l && sx < k.r && sy >= k.t && sy < k.b && _top_cell(sx, sy) == idx;
				if (!inside && _pointer_target) h->submit_input(Input::Event(Input::Hover_leave { }));
				_pointer_target = inside ? h : nullptr;
				_cell_point(sx, sy, idx, h, ax, ay);
				h->submit_input(Input::Event(Input::Absolute_motion { ax, ay }));
			};
			auto button = [] (Input::Keycode k) {
				return k == Input::BTN_LEFT || k == Input::BTN_RIGHT || k == Input::BTN_MIDDLE; };
			auto target = [&] (Input::Keycode k) -> Cell_session & {
				if (!button(k) || !_pointer_target) return *h;
				bool popup_alive = false;
				_gui_root.cells().for_each_popup(idx, [&] (Cell_session &p) {
					if (&p == _pointer_target) popup_alive = true; });
				return popup_alive ? *_pointer_target : *h;
			};

			ev.handle_absolute_motion([&] (int x, int y) {
				pointer_to(x * (_w - 1) / 32767, y * (_h - 1) / 32767);
			});
			ev.handle_press([&] (Input::Keycode key, Input::Codepoint cp) {
				if (button(key) && !_pointer_target) return;          /* a click beside it is not for the program */
				target(key).submit_input(Input::Event(Input::Press_char { key, cp }));
			});
			ev.handle_release([&] (Input::Keycode key) {
				target(key).submit_input(Input::Event(Input::Release { key }));
			});
			ev.handle_wheel([&] (int x, int y) {
				if (!_pointer_target) return;
				Cell_session &t = target(Input::BTN_LEFT);
				t.submit_input(Input::Event(Input::Wheel { x, y }));
			});
			ev.handle_relative_motion([&] (int x, int y) {
				h->submit_input(Input::Event(Input::Relative_motion { x, y }));
				/* mice and touchpads move relatively; apps that place a pointer (NetSurf) need
				 * the desktop pointer's position inside the Cell as well (QEMU input test,
				 * 2026-12-22: the click on NetSurf's URL field landed nowhere) */
				pointer_to(_pointer_x, _pointer_y);
			});
		}

		Cell_session *_pointer_target = nullptr;   /* main window or one of its popups */

		/*
		 * The small apps: one binary (hermos_app), but each runs as a component of its own that sees
		 * only the folders named here. 'scene' is the kind number of Scene::AppEntry.
		 */
		struct Small_app { App_kind kind; char const *name, *title, *sub; int scene; char const *folders[5]; char const *ram; unsigned caps; };

		static Small_app const *_small_app(App_kind k)
		{
			static Small_app const all[] = {
				{ APP_NOTES,      "notes",      "Notes",      "Notes and PDF files",      7,  { "Notes", "Documents", "Downloads", "Trash", nullptr }, "290M", 1200 },
				{ APP_CALENDAR,   "calendar",   "Calendar",   "Days and appointments",     8,  { "Calendar" }, "28M", 400 },
				{ APP_CLOCK,      "clock",      "Clock",      "Clock, stopwatch, timer",   9,  { nullptr },    "28M", 400 },
				{ APP_LYRA,       "lyra",       "Lira",       "Films and music",           11, { "Videos", "Music", "Downloads" }, "450M", 1500 },
				{ APP_CALCULATOR, "calculator", "Calculator", "Calculate",                 10, { nullptr },    "28M", 400 },
			};
			for (Small_app const &a : all) if (a.kind == k) return &a;
			return nullptr;
		}

		static App_kind _kind_of_scene(int kind)
		{
			switch (kind) {
			case 0: return APP_FILES;     case 1: return APP_TERMINAL; case 6:  return APP_W1_BROWSER;
			case 7: return APP_NOTES;     case 8: return APP_CALENDAR; case 9:  return APP_CLOCK;
			case 10: return APP_CALCULATOR; case 11: return APP_LYRA;
			default: return APP_NONE;
			}
		}

		int _slot_of(App_kind k) const
		{
			for (int i = 0; i < MAX_APPS; ++i) if (_app_kind[i] == k) return i;
			return -1;
		}

		/* an icon was clicked: bring the running program forward, or start it */
		void _open_program(int scene_kind)
		{
			if (scene_kind == 2) { _open_installer(); return; }
			App_kind const k = _kind_of_scene(scene_kind);
			if (k == APP_NONE) return;
			int const slot = _slot_of(k);
			if (slot < 0) { _launch_app(k); return; }
			_win_open[slot] = true; _bar_focused = false;
			_bring_to_front(slot); _dirty = true;
		}

		/* map an App_kind to the binary the nested init should spawn */
		static char const *_app_binary(App_kind k)
		{
			if (Small_app const *a = _small_app(k)) return a->name;
			switch (k) {
			case APP_TERMINAL: return "terminal";
			case APP_FILES:    return "files";
			case APP_NETSURF:  return "netsurf";
			case APP_W1_BROWSER: return "w1_browser";
			case APP_TESTNIT:  return "testnit";
			default:           return "testnit";
			}
		}

		/*
		 * Capability Broker (from V4): every app kind has a manifest (what it may reach, what it
		 * may use). A launch whose manifest does not validate is refused. The manifests state what
		 * the nested init really grants: the apps sandbox has no block access of its own; only the
		 * NetSurf Cell gets a Nic session (nic_router downlink domain), so only its manifest says nic: downlink.
		 */
		static char const *_manifest_for(App_kind k)
		{
			switch (k) {
			case APP_FILES:
				return "+ manifest\n name: Files\n kind: system\n + caps\n  vfs: /apps/files,rw\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 40M\n  cpu: 25";
			case APP_TERMINAL:
				return "+ manifest\n name: Terminal\n kind: system\n + caps\n  vfs: /apps/terminal,ro\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 32M\n  cpu: 25";
			case APP_NETSURF:
				return "+ manifest\n name: NetSurf\n kind: system\n + caps\n  vfs: /netsurf,ro\n  nic: downlink\n  block: none\n  gui: cell\n + quotas\n  ram: 192M\n  cpu: 50";
			case APP_W1_BROWSER:   /* the browser has no network; its page_fetch child has */
				return "+ manifest\n name: Iris\n kind: system\n + caps\n  vfs: /apps/w1_browser,ro\n  nic: downlink\n  block: none\n  gui: cell\n + quotas\n  ram: 256M\n  cpu: 50";
			case APP_NOTES:
				return "+ manifest\n name: Notes\n kind: system\n + caps\n  vfs: /Notes,rw\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 290M\n  cpu: 25";
			case APP_LYRA:
				return "+ manifest\n name: Lira\n kind: system\n + caps\n  vfs: /Videos,rw\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 430M\n  cpu: 80";
			case APP_CALENDAR:
				return "+ manifest\n name: Calendar\n kind: system\n + caps\n  vfs: /Calendar,rw\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 28M\n  cpu: 25";
			case APP_CLOCK:
				return "+ manifest\n name: Clock\n kind: system\n + caps\n  vfs: /none,ro\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 28M\n  cpu: 25";
			case APP_CALCULATOR:
				return "+ manifest\n name: Calculator\n kind: system\n + caps\n  vfs: /none,ro\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 28M\n  cpu: 25";
			case APP_TESTNIT:
				return "+ manifest\n name: TestNit\n kind: system\n + caps\n  vfs: /apps/testnit,ro\n  nic: none\n  block: none\n  gui: cell\n + quotas\n  ram: 16M\n  cpu: 25";
			default:
				return nullptr;
			}
		}

		/*
		 * Files: a double click on a film, a song or a PDF. The name comes from a program, so it only
		 * selects among files the other program can see anyway; that one looks for it in its own list.
		 */
		Constructible<Attached_rom_dataspace> _open_in { };
		unsigned _open_nr = 0;
		struct Open { unsigned nr; Genode::String<224> path; } _open_file[2] { };   /* 0 Lira, 1 Notes */
		void _handle_open_request()
		{
			_open_in->update();
			Node const &n = _open_in->node();
			unsigned const nr = n.attribute_value("nr", 0u);
			if (!n.has_type("open") || !nr) return;
			Genode::String<16>  const program = n.attribute_value("program", Genode::String<16>());
			Genode::String<224> const path    = n.attribute_value("path", Genode::String<224>());
			int const which = program == "lyra" ? 0 : program == "notes" ? 1 : -1;
			if (which < 0 || path.length() < 2) return;
			_open_file[which] = { ++_open_nr, path };
			App_kind const k = which ? APP_NOTES : APP_LYRA;
			int const slot = _slot_of(k);
			if (slot < 0) _launch_app(k);
			else { _win_open[slot] = true; _bar_focused = false; _bring_to_front(slot); _emit_apps_config(); }
			_dirty = true;
		}
		Signal_handler<Main> _open_sigh { _env.ep(), *this, &Main::_handle_open_request };

		/* a download of Iris has ended: say so where Shiro answers, whatever is on the screen */
		Constructible<Attached_rom_dataspace> _load_in { };
		void _handle_load_done()
		{
			_load_in->update();
			Node const &n = _load_in->node();
			if (!n.has_type("load_done") || !n.attribute_value("nr", 0u)) return;
			Genode::String<160> const name = n.attribute_value("name", Genode::String<160>());
			char const *const s = name.string();
			bool const media = !Genode::strcmp(s, "Videos/", 7) || !Genode::strcmp(s, "Music/", 6);
			if (n.attribute_value("ok", false))
				_ai_response = Genode::String<2048>("Your download is ready: ", name, ". ",
				                                    media ? "Double-click it in Files and Lira plays it." : "You find it in Files.");
			else
				_ai_response = Genode::String<2048>("The download did not finish: ", name, ". Iris says why.");
			_web_open = false; _last_question[0] = 0; _dirty = true;
		}
		Signal_handler<Main> _load_sigh { _env.ep(), *this, &Main::_handle_load_done };

		/* spawn an app into the first free Cell slot via the nested init */
		void _launch_app(App_kind kind)
		{
			char const *mtxt = _manifest_for(kind);
			if (!mtxt) { log("HermOS broker: launch REJECTED, no manifest for this app kind"); return; }
			{
				Hermos::Manifest m;
				bool const parsed = Hermos::parse_manifest(mtxt, Genode::strlen(mtxt), m);
				char reason[128] { };
				int const code = parsed ? Hermos::validate_manifest(m, reason, sizeof(reason)) : -1;
				if (code != 0) {
					log("HermOS broker: launch REJECTED '", _app_binary(kind), "': ",
					    parsed ? (char const *)reason : "manifest does not parse");
					return;
				}
				log("HermOS broker: manifest ok '", _app_binary(kind), "' nic=", (int)m.nic, " block=",
				    (int)m.block, " ram=", m.ram_mb, "M cpu=", m.cpu);
			}
			int slot = -1;
			/* a minimised Welcome or System keeps its place in the bar as long as another one is free */
			for (int pass = 0; pass < 2 && slot < 0; ++pass)
				for (int i = 0; i < MAX_APPS; ++i)
					if (_app_kind[i] == APP_NONE && !_win_open[i] && (pass || !_win_min[i])) { slot = i; break; }
			/* the mock-up Cells (preview) hold no app: an app takes over the last of them */
			if (slot < 0)
				for (int i = MAX_APPS - 1; i >= 2; --i)
					if (_app_kind[i] == APP_NONE && !_gui_root.cells().at(i)) { slot = i; break; }
			if (slot < 0) { log("HermOS: all Cell slots busy"); return; }
			_app_kind[slot] = kind;
			_win_open[slot] = true;
			_maxed[slot]    = false;

			/* open large, from the theme: later Cells cascade so none hides another's title */
			if (_appcell.valid) {
				int running = 0;
				for (int i = 0; i < MAX_APPS; ++i) if (i != slot && _app_kind[i] != APP_NONE) ++running;
				/* the 2nd Cell opens at the right edge, so the 1st one's title and left part stay
				 * visible (V10 bare-metal test: Files opened exactly over Terminal); later Cells
				 * cascade from there. Always kept on screen. */
				int x = _appcell.x + running * _appcell.cascade;
				int y = _appcell.y + running * _appcell.cascade;
				if (running >= 1) {
					x = int(_w) - _appcell.w - _appcell.x - (running - 1) * _appcell.cascade;
					y = _appcell.y + (running - 1) * _appcell.cascade + _appcell.cascade / 2;
				}
				if (x + _appcell.w > int(_w)) x = int(_w) - _appcell.w;
				if (y + _appcell.h > int(_h)) y = int(_h) - _appcell.h;
				if (x < 0) x = 0;
				if (y < 0) y = 0;
				_geom[slot] = { x, y, _appcell.w, _appcell.h };
				_bring_to_front(slot);
			}
			else {   /* no theme (yet): the free part below the icons, left of the navigation rail */
				float const k  = Scene::minf(float(_w)/1536.0f, float(_h)/1024.0f);
				float const ox = (float(_w) - 1536.0f*k)*0.5f, oy = (float(_h) - 1024.0f*k)*0.5f;
				_geom[slot] = { int(ox + 60*k), int(oy + 200*k), int(980*k), int(620*k) };
				_bring_to_front(slot);
			}
			/* a browser wants room: it opens maximized (the maximize control restores it) */
			if (kind == APP_W1_BROWSER) {
				_pre_max[slot] = _geom[slot];
				_geom[slot]    = _work_area();
				_maxed[slot]   = true;
				_bring_to_front(slot);
				_web_open = false; _ai_response = Genode::String<2048>();   /* no old answer over the page */
			}
			/* pages and films want room too, but the icon row stays visible */
			if (Small_app const *a = _small_app(kind)) {
				/* the free part of the picture (1536x1024, centred): below the icons, left of the
				 * navigation rail, above the bottom bar */
				float const k  = Scene::minf(float(_w)/1536.0f, float(_h)/1024.0f);
				float const ox = (float(_w) - 1536.0f*k)*0.5f, oy = (float(_h) - 1024.0f*k)*0.5f;
				int const x = int(8*k), y = int(oy + 108*k);
				Cell_geom g { x, y, int(ox + 1072*k) - x, int(oy + 990*k) - y };
				/* the programs without files are small: in the middle of it */
				if (!a->folders[0]) {
					int const w = Genode::min(g.w, int(760*k)), h = Genode::min(g.h, int(620*k));
					g = { g.x + (g.w - w)/2, g.y + (g.h - h)/2, w, h };
				}
				_geom[slot] = g;
				_bring_to_front(slot);
			}
			_web_open = false; _ai_response = Genode::String<2048>();   /* an old answer must not cover the new program */
			_bar_focused = false;   /* what is typed next goes to the new Cell, not to the ask bar */
			log("HermOS: launching '", _app_binary(kind), "' into slot ", slot);
			_emit_apps_config();
			_dirty = true;
		}

		void _open_installer()
		{
			if (!_payload_ok()) { log("HermOS: this image carries no installer payload"); return; }
			_installer_mode = true; _installer_step = 0; _installer_confirm = false;
			_select_disk(_disk_sel);
			log("HermOS: launching installer");
			_dirty = true;
		}

		/* destroy the app hosted in a Cell slot, returning its RAM/CPU quota */
		void _close_app(int slot)
		{
			if (slot < 0 || slot >= MAX_APPS) return;
			if (_app_kind[slot] == APP_NONE) return;
			if (_app_kind[slot] == APP_LYRA)  _open_file[0].nr = 0;     /* the next start is an empty one */
			if (_app_kind[slot] == APP_NOTES) _open_file[1].nr = 0;
			_app_kind[slot] = APP_NONE;
			_win_min[slot]  = false;
			_maxed[slot]    = false;
			_app_held[slot] = false;
			log("HermOS: slot ", slot, " released, init reconfigured (quota returned)");
			_emit_apps_config();
			_emit_hold();     /* after the program is gone from the list: it never runs on for a moment */
		}

		/* Kill Mode (Meta+K, from V4): tear down the focused Cell at once, destroying its sandbox and
		 * returning its quota. A desktop Cell without an app is just closed. */
		void _kill_focused()
		{
			int idx = -1;                                /* the front-most open Cell is the one in use */
			for (int oi = NUM_CELLS - 1; oi >= 0 && idx < 0; --oi)
				if (_win_open[_draw_order[oi]]) idx = _draw_order[oi];
			if (idx < 0) { log("HermOS kill mode: no open Cell"); return; }
			_win_open[idx] = false;
			_gui_root.close_cell(idx);
			_close_app(idx);
			_cell_state[idx] = CELL_INACTIVE;
			_dirty = true;
			log("HermOS kill mode: Cell ", idx, " killed (sandbox destroyed, quota returned)");
		}

		/* ---- start, hold, stop (V11.16) ----
		 * Programs live in the nested init "apps", the components behind them in "services". Stop
		 * removes the component from its init's configuration, which gives everything back. Hold is
		 * done by hold_cpu, their CPU service: all threads are paused, memory and sessions stay.
		 * What HermOS itself stands on (disk, screen, input, network, timer) has no icon: without
		 * it nobody could click "start" again. */
		enum Run_state { STOPPED, RUNNING, HELD };
		struct Service {
			char const *title;
			int         scene;             /* Scene::app_pic */
			char const *starts[3];
			bool        present;
			Run_state   state;
		} _services[4] {
			{ "MyKee",      12, { "mykee_router" }, false, RUNNING },
			{ "Hermes",     13, { "hermes_agent" }, false, RUNNING },
			{ "Local AI",   14, { "shiro_brain"  }, false, RUNNING },
			{ "Web reader", 15, { "web_reader", "web_cell", "page_fetch" }, false, RUNNING },
		};
		bool     _app_held[MAX_APPS] { };
		unsigned _agent_pause { 0 };       /* ticks until the agent starts again after MyKee was stopped */
		uint64_t _ai_since { 0 };
		Reporter _services_report { _env, "config", "services", 64*1024 };
		Reporter _hold_report     { _env, "config", "hold", 4096 };
		Constructible<Attached_rom_dataspace> _services_rom { };

		Service *_service(int scene) { for (Service &s : _services) if (s.scene == scene && s.present) return &s; return nullptr; }

		Run_state _service_state(int scene) { Service const *s = _service(scene); return s ? s->state : RUNNING; }

		/* true if the user stopped it or put it on hold; says so where the answer would be */
		bool _service_asleep(int scene)
		{
			Service const *s = _service(scene);
			if (!s || s->state == RUNNING) return false;
			_ai_response = Genode::String<2048>(s->title, s->state == HELD ? " is on hold." : " is stopped.",
			                                    " Click its icon at the top and ask again.");
			log("HermOS: no answer, ", s->title, s->state == HELD ? " is on hold" : " is stopped");
			_last_question[0] = 0;
			_dirty = true;
			return true;
		}

		void _init_services()
		{
			try { _services_rom.construct(_env, "services.config"); } catch (...) { }
			if (!_services_rom.constructed() || !_services_rom->valid()) { error("HermOS: no services.config"); return; }
			_services_rom->node().for_each_sub_node("start", [&] (Node const &n) {
				Genode::String<32> const name = n.attribute_value("name", Genode::String<32>());
				for (Service &s : _services) for (char const *st : s.starts) if (st && name == st) s.present = true; });
			_services_report.enabled(true); _hold_report.enabled(true);
			_emit_hold(); _emit_services();
		}

		void _emit_services()
		{
			if (!_services_rom.constructed()) return;
			_services_report.generate([&] (Generator &g) {
				_services_rom->node().for_each_sub_node([&] (Node const &n) {
					if (n.has_type("start")) {
						Genode::String<32> const name = n.attribute_value("name", Genode::String<32>());
						if (_agent_pause && name == "hermes_agent") return;
						for (Service const &s : _services) for (char const *st : s.starts)
							if (st && s.state == STOPPED && name == st) return;
					}
					g.append_node(n); });
			}).with_error([&] (Genode::Buffer_error) { error("HermOS: the services do not fit into their report"); });
		}

		void _emit_hold()
		{
			(void)_hold_report.generate([&] (Generator &g) {
				auto hold = [&] (auto const &...label) {
					g.node("hold", [&] { g.attribute("label", Genode::String<64>(label...)); }); };
				for (int i = 0; i < MAX_APPS; ++i) {
					if (!_app_held[i] || _app_kind[i] == APP_NONE) continue;
					if (Small_app const *a = _small_app(_app_kind[i])) { hold("apps -> ", a->name, i); if (a->kind == APP_LYRA) { hold("apps -> lyfind", i); hold("apps -> lyload", i); } continue; }
					switch (_app_kind[i]) {
					case APP_TERMINAL: hold("apps -> term", i); hold("apps -> bash", i); break;
					case APP_FILES:    hold("apps -> files", i); break;
					case APP_NETSURF:  hold("apps -> netsurf", i); break;
					case APP_W1_BROWSER:
						hold("apps -> app", i); hold("apps -> wbreader", i); hold("apps -> wbcell", i); hold("apps -> wbfetch", i);
						hold("apps -> wbload", i);
						break;
					default: hold("apps -> app", i); break;
					}
				}
				for (Service const &s : _services) if (s.present && s.state == HELD)
					for (char const *st : s.starts) if (st) hold("services -> ", st);
			});
		}

		void _set_state(int scene, Run_state state)
		{
			static char const *const word[] = { "stopped", "running", "on hold" };
			_dirty = true;
			if (Service *s = _service(scene)) {
				if (s->state == state) return;
				log("HermOS: ", s->title, " ", word[state]);
				s->state = state;
				if (state == STOPPED && scene != 15) {
					/* nobody answers any more; an old question must not be asked again after the next start.
					 * The agent passes the question to MyKee, so it starts afresh with it. */
					_ai_waiting = false;
					(void)_ui_intent.generate([&] (Generator &) { });
					if (scene == 12) _agent_pause = 30;
				}
				if (state == STOPPED && scene == 15) _web_open = _web_working = false;
				_emit_services();
				_emit_hold();
				return;
			}
			App_kind const kind = _kind_of_scene(scene);
			int const slot = kind == APP_NONE ? -1 : _slot_of(kind);
			if (slot < 0) return;
			log("HermOS: ", _app_binary(kind), " ", word[state]);
			if (state == STOPPED) { _win_open[slot] = false; _gui_root.close_cell(slot); _close_app(slot); return; }
			_app_held[slot] = state == HELD;
			_emit_hold();
		}

		/* a veil and two words over the frozen picture of a program */
		void _draw_held(int idx)
		{
			Content const k = _content(idx);
			for (int y = k.t; y < k.b; ++y) for (int x = k.l; x < k.r; ++x) {
				if (x < 0 || y < 0 || x >= _w || y >= _h) continue;
				Pixel &p = _px[y * _w + x];
				p = Pixel(p.r() / 2, p.g() / 2, p.b() / 2);
			}
			Surface<Pixel> s(_px, Area(unsigned(_w), unsigned(_h)));
			_text(s, (k.l + k.r) / 2 - 34, (k.t + k.b) / 2 - 10, 18.0f, _white(), "On hold");
		}

		/* ---- the command "hermos" of the Terminal (V11.16) ----
		 * The shell writes "<number> <words>" as a report and prints the lines that come back under
		 * that number. The desktop does the work, with the same functions as the mouse clicks. */
		Constructible<Report::Connection>     _shell_out { };
		Constructible<Attached_dataspace>     _shell_out_ds { };
		Constructible<Attached_rom_dataspace> _shell_in { };
		Signal_handler<Main> _shell_sigh { _env.ep(), *this, &Main::_handle_shell };
		enum { SHELL_MAX = 8*1024 };
		char     _shell_text[SHELL_MAX] { };
		size_t   _shell_len { 0 };
		unsigned _shell_id  { 0 };

		void _init_shell()
		{
			try {
				_shell_out.construct(_env, "shell_result", SHELL_MAX);
				_shell_out_ds.construct(_env.rm(), _shell_out->dataspace());
				_shell_in.construct(_env, "shell_request"); _shell_in->sigh(_shell_sigh);
			} catch (...) { error("HermOS: no shell command"); }
			try { _open_in.construct(_env, "open_request"); _open_in->sigh(_open_sigh); }
			catch (...) { error("HermOS: Files cannot open other programs"); }
			try { _load_in.construct(_env, "load_done"); _load_in->sigh(_load_sigh); }
			catch (...) { error("HermOS: no word when a download has ended"); }
		}

		void _shell_say(auto const &...args)
		{
			Genode::String<160> const line(args..., "\n");
			size_t const n = line.length() - 1;
			if (_shell_len + n >= SHELL_MAX) return;
			Genode::memcpy(_shell_text + _shell_len, line.string(), n); _shell_len += n;
			if (!_shell_out_ds.constructed()) return;
			Genode::memcpy(_shell_out_ds->local_addr<char>(), _shell_text, _shell_len);
			_shell_out->submit(_shell_len);
		}

		void _handle_shell()
		{
			_shell_in->update();
			if (!_shell_in->valid()) return;
			char text[120] { };
			Genode::memcpy(text, _shell_in->local_addr<char const>(), Genode::min(_shell_in->size(), sizeof text - 1));
			unsigned id = 0; size_t i = Genode::ascii_to(text, id);
			if (!i || !id || id == _shell_id || text[i] != ' ') return;
			char *const words = text + i + 1;
			for (char *p = words; *p; ++p) { if (*p == '\n') { *p = 0; break; } if (*p >= 'A' && *p <= 'Z') *p = char(*p + 32); }
			if (_test.on) _test_end("stopped by a new command");
			_shell_id = id; _shell_len = 0;
			_shell_say(id);
			log("HermOS shell command: ", _excerpt(words, Genode::strlen(words)));

			auto is = [&] (char const *w) { return !Genode::strcmp(words, w); };
			auto arg = [&] (char const *w) -> char const * { size_t const n = Genode::strlen(w); return Genode::strcmp(words, w, n) ? nullptr : words + n; };
			if (is("test")) { _test = Test(); _test.on = true; return; }
			if (is("wifi")) {
				if (!_chip_log_count) _shell_say("The driver of the built-in Wi-Fi chip said nothing.");
				for (int k = 0; k < _chip_log_count; ++k) _shell_say((char const *)_chip_log[k]);
				/* silence after the firmware's version: finished, waiting for memory, or stuck? */
				if (_drv_state_rom.constructed())
					_drv_state_rom->node().for_each_sub_node("child", [&] (Node const &c) {
						using V = Genode::String<16>;
						V const name = c.attribute_value("name", V());
						if (name != "wifi" && name != "usb_wifi" && name != "platform") return;
						Genode::String<128> line(name, ":", c.has_attribute("exited") ? " stopped" : " runs");
						static char const *const kinds[] = { "ram", "caps" };
						for (char const *what : kinds)
							c.with_optional_sub_node(what, [&] (Node const &r) {
								V const wants = r.attribute_value("requested", V());
								line = Genode::String<128>(line, ", ", what, " ", r.attribute_value("used", V()), " of ", r.attribute_value("quota", V()),
								                           wants.length() > 1 ? ", WANTS " : "", wants); });
						_shell_say(line.string());
					});
				_shell_say(_radio_dev[BUILT_IN] ? "network interface of the built-in chip: yes" : "network interface of the built-in chip: none");
				_shell_say("end"); return;
			}
			if (is("audio")) {
				if (!_audio_log_count) _shell_say("The sound driver said nothing.");
				for (int k = 0; k < _audio_log_count; ++k) _shell_say((char const *)_audio_log[k]);
				_shell_say("volume: ", _volume, " %, laptop speakers: ", _speaker_safe ? "protected from deep bass" : "full sound");
				_shell_say("end"); return;
			}
			if (is("status")) {
				for (int k = 0; k < _sstate.top_count; ++k) {
					auto const &t = _sstate.top[k];
					if (t.kind != 2) _shell_say(t.held ? "on hold   " : t.running ? "running   " : t.second_row ? "stopped   " : "not open  ", (char const *)t.name); }
				_shell_say("end"); return;
			}
			struct { char const *word; Run_state state; } const verbs[] { { "start ", RUNNING }, { "hold ", HELD }, { "stop ", STOPPED } };
			for (auto const &v : verbs) if (char const *name = arg(v.word)) {
				for (int k = 0; k < _sstate.top_count; ++k) {
					auto const t = _sstate.top[k];
					char low[16] { }; for (int c = 0; t.name[c] && c < 15; ++c) low[c] = t.name[c] >= 'A' && t.name[c] <= 'Z' ? char(t.name[c] + 32) : t.name[c];
					if (Genode::strcmp(low, name) || t.kind == 2) continue;
					if (v.state == RUNNING && !t.running && !t.second_row) _open_program(t.kind);
					else if (v.state != RUNNING && !t.running) { _shell_say((char const *)t.name, " is not running"); _shell_say("end"); return; }
					else _set_state(t.kind, v.state);
					_shell_say((char const *)t.name, v.state == RUNNING ? ": started" : v.state == HELD ? ": on hold" : ": stopped");
					_shell_say("end"); return;
				}
				break;
			}
			_shell_say("I do not know that. Type: hermos"); _shell_say("end");
		}

		/* ---- the test of everything: one step after the other, driven by the timer ---- */
		struct Test {
			bool on { false };
			int step { 0 }, phase { 0 }, good { 0 }, bad { 0 }, skipped { 0 };
			uint64_t since { 0 }, ready_ms { 0 };
			unsigned picture { 0 };
		} _test { };

		void _test_say(int result, auto const &...args)     /* 1 good, 0 bad, -1 not tested */
		{
			(result > 0 ? _test.good : result < 0 ? _test.skipped : _test.bad)++;
			_shell_say(result > 0 ? "PASS  " : result < 0 ? "----  " : "FAIL  ", args...);
		}
		void _test_next()  { ++_test.step; _test.phase = 0; _test.since = _timer.elapsed_ms(); }
		void _test_phase() { ++_test.phase; _test.since = _timer.elapsed_ms(); }
		void _test_end(char const *why)
		{
			_shell_say(why, ": ", _test.good, " passed, ", _test.bad, " failed, ", _test.skipped, " not tested");
			_shell_say("end"); _test.on = false;
			int const term = _slot_of(APP_TERMINAL);
			if (term >= 0) { _win_open[term] = true; _bar_focused = false; _bring_to_front(term); }
			_dirty = true;
		}

		/* what a program shows, 0: nothing yet or one flat colour */
		unsigned _test_picture(int slot)
		{
			Cell_session *const c = _gui_root.cells().at(slot);
			if (!c || !c->fb_valid()) return 0;
			Pixel const *const px = c->fb_pixels();
			size_t const n = size_t(c->fb_w()) * size_t(c->fb_h());
			if (!px || !n) return 0;
			unsigned h = 2166136261u; bool flat = true;
			for (size_t i = 0; i < n; ++i) {
				if (px[i].pixel != px[0].pixel) flat = false;
				h = (h ^ px[i].pixel) * 16777619u; }
			return flat ? 0 : h | 1;
		}

		/* start, picture, hold, stand still, continue, stop */
		void _test_program(char const *name, App_kind kind, bool moves)
		{
			uint64_t const ms = _timer.elapsed_ms() - _test.since;
			int const slot = _slot_of(kind);
			auto fail = [&] (char const *why) {
				_test_say(0, name, ": ", why);
				if (slot >= 0) { _win_open[slot] = false; _gui_root.close_cell(slot); _close_app(slot); }
				_test_next(); };
			if (_test.phase == 0) {
				if (slot >= 0) { _test_say(-1, name, ": is open, I leave it alone"); _test_next(); return; }
				_launch_app(kind); _test_phase(); return;
			}
			if (_test.phase < 6 && slot < 0) { fail(_test.phase == 1 ? "could not be opened" : "disappeared"); return; }
			switch (_test.phase) {
			case 1:
				if (ms % 100 < 30 && _test_picture(slot)) { _test.ready_ms = ms; _test_phase(); }
				else if (ms > 25000) fail("no picture after 25 seconds");
				break;
			case 2: if (ms > 1500) { _app_held[slot] = true; _emit_hold(); _dirty = true; _test_phase(); } break;
			case 3: if (ms > 700)  { _test.picture = _test_picture(slot); _test_phase(); } break;
			case 4:
				if (ms < 1500) break;
				if (_test_picture(slot) != _test.picture) { fail("moves although it is on hold"); break; }
				_app_held[slot] = false; _emit_hold(); _dirty = true; _test_phase(); break;
			case 5:
				if (moves && _test_picture(slot) == _test.picture) { if (ms > 5000) fail("does not go on after the hold"); break; }
				if (ms < 500) break;
				_win_open[slot] = false; _gui_root.close_cell(slot); _close_app(slot); _test_phase(); break;
			default:
				if (ms < 1000) break;
				_test_say(1, name, ": picture after ", _test.ready_ms / 1000, ".", (_test.ready_ms % 1000) / 100, " s, hold, continue, stop");
				_test_next();
			}
		}

		/* stop and start a component, then let it do its work */
		bool _test_restarted(int scene, char const *name)
		{
			uint64_t const ms = _timer.elapsed_ms() - _test.since;
			Service const *const s = _service(scene);
			if (!s) { _test_next(); return false; }
			if (_test.phase == 0) {
				if (s->state != RUNNING) { _test_say(-1, name, ": you stopped it or put it on hold"); _test_next(); return false; }
				_set_state(scene, STOPPED); _test_phase(); return false;
			}
			if (_test.phase == 1) { if (ms > 1500) { _set_state(scene, RUNNING); _test_phase(); } return false; }
			if (_test.phase == 2) { if (ms > 5000) _test_phase(); return false; }
			return true;
		}

		void _test_ask(char const *question) { _cpy(_prompt, sizeof _prompt, question); _prompt_len = int(Genode::strlen(_prompt)); _submit_prompt(); }

		void _test_tick()
		{
			if (!_test.on || _installer_mode) return;
			uint64_t const ms = _timer.elapsed_ms() - _test.since;
			bool const net = _net_addr[0] != 0;
			auto first_words = [&] (char const *s) { return _excerpt(s, Genode::min(Genode::strlen(s), size_t(70))); };
			switch (_test.step) {
			case 0:
				_shell_say("HermOS V" HERMOS_VERSION ", test of all parts. Please leave the mouse alone, it takes a few minutes.");
				_test_next(); break;
			case 1:
				if (_payload_ok()) _test_say(-1, "Disk: this is the live system, nothing is stored");
				else _test_say(_data_part && _data_mounted(), "Disk: ", (char const *)_sstate.sys.storage, _data_mounted() ? "" : ", your files are not reachable");
				if (net) _test_say(1, "Network: address ", (char const *)_net_addr);
				else     _test_say(0, "Network: no address, see System > Network");
				_test_next(); break;
			case 2:
				for (int i = 0; i < _sstate.hw_count; ++i) {
					auto const &h = _sstate.hw[i];
					bool const works = !Genode::strcmp(h.state, "working"), none = !Genode::strcmp(h.state, "no_driver");
					if (!works && !none && !Genode::strcmp(h.category, "display")) {
						_test_say(-1, "Hardware: ", (char const *)h.name, ": the picture comes from the firmware, no own driver yet");
						continue;
					}
					_test_say(works ? 1 : none ? -1 : 0, "Hardware: ", (char const *)h.name, works ? "" : none ? ": no driver yet" : ": found, but it does not run");
				}
				_test_next(); break;
			case 3: _test_program("Files",      APP_FILES,      false); break;
			case 4: _test_program("Notes",      APP_NOTES,      false); break;
			case 5: _test_program("Calendar",   APP_CALENDAR,   false); break;
			case 6: _test_program("Clock",      APP_CLOCK,      true);  break;
			case 7: _test_program("Calculator", APP_CALCULATOR, false); break;
			case 8: _test_program("Lira",       APP_LYRA,       false); break;
			case 9: if (_web_enabled() && _w1_browser_enabled()) _test_program("Iris", APP_W1_BROWSER, false); else _test_next(); break;
			case 10:
				if (!_test_restarted(13, "Hermes")) break;
				if (_test.phase == 3) { _test_ask("what is nitpicker"); _test_phase(); break; }
				if (!_ai_waiting && _ai_response.length() > 1) { _test_say(1, "Hermes: stop, start, answers: ", first_words(_ai_response.string())); _test_next(); }
				else if (ms > 20000) { _test_say(0, "Hermes: no answer after 20 seconds"); _ai_waiting = false; _test_next(); }
				break;
			case 11:
				if (!_test_restarted(12, "MyKee")) break;
				if (_test.phase == 3) {
					if (_ai_ready()) _shell_say("      MyKee: your key is set, so this one question goes to ", _ai_name());
					else if (_service(14)) _shell_say("      MyKee: asking the local AI, this can take a few minutes");
					_test_ask("What is bread?"); _test_phase(); break; }
				if (!_ai_waiting && _ai_response.length() > 1) {
					char const *const a = _ai_response.string();
					bool const no_ai = !_ai_ready() && !_service(14);
					bool const lost = !Genode::strcmp(a, "Shiro could not", 15) || !Genode::strcmp(a, "Shiro did not", 13);
					if (no_ai) _test_say(1, "MyKee: stop, start, answers. The live system has no AI model");
					else       _test_say(!lost, "MyKee and ", _ai_name(), ": ", first_words(a), " (", ms / 1000, " s)");
					_test_next();
				} else if (ms > 300000) { _test_say(0, "MyKee: no answer after 5 minutes"); _ai_waiting = false; _test_next(); }
				break;
			case 12:
				if (!_web_enabled()) { _test_next(); break; }
				if (!net) { _test_say(-1, "Web reader: needs the internet"); _test_next(); break; }
				if (!_test_restarted(15, "Web reader")) break;
				if (_test.phase == 3) { _web_submit("https://example.com", false); _test_phase(); break; }
				if (!_web_working) {
					bool found = false;
					for (char const *p = _web_text; *p && !found; ++p) found = !Genode::strcmp(p, "Example Domain", 14);
					_test_say(found, found ? "Web reader: stop, start, reads example.com" : "Web reader: ", found ? _excerpt("", 0) : first_words(_web_text));
					_web_open = false; _test_next();
				} else if (ms > 60000) { _test_say(0, "Web reader: no page after a minute"); _web_open = _web_working = false; _test_next(); }
				break;
			case 13:
				if (!net) { _test_say(-1, "Updates: need the internet"); _test_next(); break; }
				if (_test.phase == 0) {
					if (_upd_needs_disk() || _upd == Updates::READY) { _test_say(-1, "Updates: one is being installed"); _test_next(); break; }
					_upd_start(Updates::LOOK); _test_phase(); break; }
				if (_upd == Updates::LOOK && ms < 90000) break;
				if (_upd == Updates::CURRENT)        _test_say(1, "Updates: this is the newest version");
				else if (_upd == Updates::AVAILABLE) _test_say(1, "Updates: HermOS V", (char const *)_upd_info.version, " is ready in System > Updates");
				else                                 _test_say(0, "Updates: ", _upd == Updates::LOOK ? "no answer" : Updates::reason(_upd_error));
				_test_next(); break;
			default:
				_shell_say("      I cannot hear or see: play the film in Lira and listen.");
				_test_end("Done");
			}
		}

		/* map a registry stack name to an App_kind */
		App_kind _kind_from_stack(char const *stack)
		{
			if (Genode::strcmp(stack, "terminal") == 0) return APP_TERMINAL;
			if (Genode::strcmp(stack, "files")    == 0) return APP_FILES;
			if (Genode::strcmp(stack, "testnit")  == 0) return APP_TESTNIT;
			if (Genode::strcmp(stack, "netsurf")  == 0) return APP_NETSURF;
			if (Genode::strcmp(stack, "w1browser") == 0) return APP_W1_BROWSER;
			return APP_NONE;
		}

		/* load the app registry from /apps/registry (lines: name|stack|icon) */
		void _load_registry()
		{
			void *data = nullptr; size_t size = 0;
			if (!_read_file(_vfs, "/apps/registry", _asset_heap, data, size)) {
				log("HermOS: no /apps/registry (dock empty)");
				return;
			}

			char const *p = (char const *)data;
			char const *const end = p + size;

			while (p < end && _registry_count < MAX_APPS) {
				char const *le = p;
				while (le < end && *le != '\n' && *le != '\r') ++le;

				char const *b = p;                    /* name end (|) */
				while (b < le && *b != '|') ++b;
				if (b >= le) { p = le + 1; continue; }
				char const *d = b + 1;                /* stack end (|) */
				while (d < le && *d != '|') ++d;
				if (d >= le) { p = le + 1; continue; }
				char const *e = d + 1;                /* icon start */

				char stack[16];
				size_t const slen = (size_t)(d - b - 1);
				if (slen < 15) {
					Genode::memcpy(stack, b + 1, slen);
					stack[slen] = 0;
					App_kind const kind = _kind_from_stack(stack);

					char icon[64];
					size_t const ilen = (size_t)(le - e);
					if (kind != APP_NONE && ilen < 63) {
						Genode::memcpy(icon, e, ilen);
						icon[ilen] = 0;
						App_entry &entry = _registry[_registry_count];
						entry.name = Genode::String<32>(Cstring(p, (size_t)(b - p)));
						entry.kind = kind;
						if (_read_file(_vfs, icon, _asset_heap, entry.icon_data, entry.icon_size)) {
							log("HermOS: registry app '", entry.name, "' icon ",
							    static_cast<char const *>(icon));
							++_registry_count;
						} else {
							log("HermOS: registry icon missing: ",
							    static_cast<char const *>(icon));
						}
					}
				}
				p = (le < end) ? le + 1 : end;
			}
			log("HermOS: loaded ", _registry_count, " apps from /apps/registry");
		}

		/* blit a pre-loaded PNG icon centred at (cx, cy) */
		void _draw_icon_png(void *data, size_t size, int cx, int cy)
		{
			if (!data || !size) return;
			Surface<Pixel> s(_px, Area(unsigned(_w), unsigned(_h)));
			draw_png(s, cx - 10, cy - 10, data, size);
		}

		/* Step 4: copy a theme icon path (keep the default when empty) */
		static void _copy_icon_path(char *dst, char const *src)
		{
			if (!src || !src[0]) return;
			size_t const l = Genode::strlen(src);
			size_t const cp = l < 63 ? l : 63;
			Genode::memcpy(dst, src, cp);
			dst[cp] = 0;
		}

		/* Step 4: load one theme icon PNG from its path (keeps the previous
		 * data when the file is absent, so the glyph fallback stays usable) */
		void _load_theme_icon(char const *path, Theme_icon &ti)
		{
			void *data = nullptr; size_t size = 0;
			if (_read_file(_vfs, path, _asset_heap, data, size)) {
				if (ti.data) _asset_heap.free(ti.data, ti.size);
				ti.data = data;
				ti.size = size;
			}
		}

		/* emit a full terminal sandbox (terminal + vfs + fs_rom + bash) for slot i */
		void _emit_terminal_stack(Generator &g, int i)
		{
			Genode::String<16> const term  { "term", i };
			Genode::String<16> const vfs   { "vfs", i };
			Genode::String<16> const fsrom { "fs_rom", i };
			Genode::String<16> const bash  { "bash", i };

			/* terminal: GUI terminal, routed to the desktop's Gui root */
			g.node("start", [&] {
				g.attribute("name", term.string());
				g.attribute("priority", -1);
				g.attribute("caps", 110);
				g.attribute("ram", "16M");
				g.node("provides", [&] {
					g.node("service", [&] { g.attribute("name", "Terminal"); });
				});
				g.node("binary", [&] { g.attribute("name", "terminal"); });
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "ROM");
						g.attribute("label", "config");
						g.node("parent", [&] { g.attribute("label", "hermos_terminal.config"); });
					});
					g.node("service", [&] { g.attribute("name", "Gui"); g.node("parent"); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});

			/* vfs: bash + coreutils filesystem served to the shell */
			g.node("start", [&] {
				g.attribute("name", vfs.string());
				g.attribute("priority", -1);
				g.attribute("caps", 200);
				g.attribute("ram", "16M");
				g.node("provides", [&] {
					g.node("service", [&] { g.attribute("name", "File_system"); });
				});
				g.node("binary", [&] { g.attribute("name", "vfs"); });
				g.node("config", [&] {
					g.node("default-policy", [&] {
						g.attribute("root", "/");
						g.attribute("writeable", "yes");
					});
					g.node("vfs", [&] {
						g.node("tar", [&] { g.attribute("name", "bash.tar"); });
						g.node("tar", [&] { g.attribute("name", "coreutils.tar"); });
						g.node("dir", [&] {
							g.attribute("name", "dev");
							/* Genode 26.11: a terminal is a directory of pseudo files; "device" makes /dev/terminal of it */
							g.node("device", [&] { g.node("terminal"); });
							g.node("log");
							g.node("rtc");
						});
						g.node("dir", [&] {
							g.attribute("name", "pipe");
							g.node("pipe");
						});
						/* the command "hermos" (hermos_shell.rc): asks the desktop to test, start, hold, stop */
						g.node("dir", [&] {
							g.attribute("name", "hermos");
							g.node("rom", [&] { g.attribute("name", "rc"); g.attribute("label", "hermos_shell.rc"); g.attribute("binary", "no"); });
							g.node("report", [&] { g.attribute("name", "request"); g.attribute("label", "shell_request"); g.attribute("buffer", "4096"); });
							g.node("rom", [&] { g.attribute("name", "result"); g.attribute("label", "shell_result"); g.attribute("binary", "no"); });
						});
						g.node("dir", [&] {
							g.attribute("name", "tmp");
							g.node("ram");
						});
						g.node("dir", [&] {
							g.attribute("name", "home");
							if (_data_mounted()) g.node("fs", [&] { g.attribute("writeable", "yes"); });
							else                 g.node("ram");
						});
					});
				});
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "Terminal");
						g.node("child", [&] { g.attribute("name", term.string()); });
					});
					if (_data_mounted())
						g.node("service", [&] {
							g.attribute("name", "File_system");
							g.node("child", [&] { g.attribute("name", "data_fs"); });
						});
					/* one name for every slot, so that report_rom finds it */
					g.node("service", [&] { g.attribute("name", "Report"); g.attribute("label", "shell_request");
						g.node("parent", [&] { g.attribute("label", "shell_request"); }); });
					g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "shell_result");
						g.node("parent", [&] { g.attribute("label", "shell_result"); }); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});

			/* fs_rom: expose the shell's /bin (from the vfs) as ROMs */
			g.node("start", [&] {
				g.attribute("name", fsrom.string());
				g.attribute("priority", -1);
				g.attribute("caps", 200);
				g.attribute("ram", "8M");
				g.node("provides", [&] {
					g.node("service", [&] { g.attribute("name", "ROM"); });
				});
				g.node("binary", [&] { g.attribute("name", "fs_rom"); });
				g.node("config");
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "File_system");
						g.node("child", [&] { g.attribute("name", vfs.string()); });
					});
					g.node("any-service", [&] { g.node("parent"); });
				});
			});

			/* bash: the shell, stdin/stdout wired to the terminal */
			g.node("start", [&] {
				g.attribute("name", bash.string());
				g.attribute("priority", -1);
				g.attribute("caps", 1000);
				g.attribute("ram", "16M");
				g.node("binary", [&] { g.attribute("name", "/bin/bash"); });
				g.node("config", [&] {
					g.node("libc", [&] {
						g.attribute("pipe", "/pipe");
						g.attribute("stdin", "/dev/terminal");
						g.attribute("stdout", "/dev/terminal");
						g.attribute("stderr", "/dev/terminal");
						g.attribute("rtc", "/dev/rtc");
					});
					g.node("vfs", [&] { g.node("fs"); });
					g.node("arg", [&] { g.attribute("value", "bash"); });
					g.node("arg", [&] { g.attribute("value", "--rcfile"); });
					g.node("arg", [&] { g.attribute("value", "/hermos/rc"); });
					g.node("env", [&] { g.attribute("key", "TERM"); g.attribute("value", "screen"); });
					g.node("env", [&] { g.attribute("key", "PATH"); g.attribute("value", "/bin"); });
				});
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "File_system");
						g.node("child", [&] { g.attribute("name", vfs.string()); });
					});
					g.node("service", [&] {
						g.attribute("name", "ROM");
						g.attribute("label_suffix", ".lib.so");
						g.node("parent");
					});
					g.node("service", [&] {
						g.attribute("name", "ROM");
						g.attribute("label_last", "/bin/bash");
						g.node("child", [&] { g.attribute("name", fsrom.string()); });
					});
					g.node("service", [&] {
						g.attribute("name", "ROM");
						g.attribute("label_prefix", "/bin");
						g.node("child", [&] { g.attribute("name", fsrom.string()); });
					});
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		/* emit one of the small apps with its own folders, and nothing else */
		void _emit_small_app(Generator &g, Small_app const &a, int slot)
		{
			bool const files = a.folders[0] && _data_mounted();
			g.node("start", [&] {
				/* the Gui server puts a client into the Cell with the number in its name */
				g.attribute("name", Genode::String<24>(a.name, slot));
				g.attribute("priority", -1);
				g.attribute("caps", a.caps);
				g.attribute("ram", a.ram);
				g.node("binary", [&] { g.attribute("name", "hermos_app"); });
				g.node("config", [&] {
					g.attribute("app", a.name);
					g.attribute("tz", _tz == 0x7fff ? 0 : _tz);
					g.attribute("persistent", files ? "yes" : "no");
					g.attribute("ready",      files ? "yes" : "no");
					if (a.folders[0]) g.node("vfs", [&] {
						for (int i = 0; a.folders[i]; ++i) g.node("dir", [&] {
							g.attribute("name", a.folders[i]);
							if (files) g.node("fs", [&] {
								g.attribute("label", Genode::String<32>(a.folders[i], " -> /"));
								g.attribute("writeable", "yes"); });
							else g.node("ram");
						});
					});
					if (a.kind == APP_LYRA || a.kind == APP_NOTES) {
						Open const &o = _open_file[a.kind == APP_NOTES];
						if (o.nr) g.node("open", [&] { g.attribute("nr", o.nr); g.attribute("path", o.path); });
					}
					if (a.kind == APP_LYRA) g.node("media", [&] {
						g.attribute("sound", _audio_enabled() ? "yes" : "no");
						g.attribute("fs",    files ? "yes" : "no");
						g.attribute("demo",  "yes");
						g.attribute("threads", 0u); });      /* as many as Lira has processors */
				});
				g.node("route", [&] {
					g.node("service", [&] { g.attribute("name", "Gui"); g.node("parent"); });
					if (files) {
						g.node("service", [&] { g.attribute("name", "File_system");
							g.node("child", [&] { g.attribute("name", "data_fs"); }); });
						g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "ready");
							g.node("child", [&] { g.attribute("name", "folders"); }); });
					}
					if (a.kind == APP_LYRA && _audio_enabled())
						g.node("service", [&] { g.attribute("name", "Play"); g.node("parent"); });
					static char const *const list_1[] = { "ROM", "Timer", "Rtc", "PD", "CPU", "RM", "LOG" };
					for (char const * s : list_1)
						g.node("service", [&] { g.attribute("name", s); g.node("parent"); });
				});
			});
		}

		/* Lira's two helpers on the internet: one looks, one loads. Videos and Music and the network, nothing else */
		void _emit_lyra_online(Generator &g, char const *name, char const *role, int slot)
		{
			bool const load = role[0] == 'l';
			g.node("start", [&] {
				g.attribute("name", Genode::String<16>(name, slot));
				g.attribute("priority", -1);
				g.attribute("caps", 1500);
				g.attribute("ram", "64M");
				g.node("binary", [&] { g.attribute("name", "lyra_online"); });
				g.node("config", [&] {
					g.attribute("role", role);
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log");
						g.attribute("socket", "/socket");  g.attribute("rng", "/dev/random");
						g.attribute("pipe",   "/pipe");    g.attribute("rtc", "/dev/rtc");
					});
					g.node("vfs", [&] {
						/* first: it comes when the folders of a new disk exist */
						g.node("rom", [&] { g.attribute("name", "ready"); g.attribute("binary", "no"); });
						g.node("dir", [&] {
							g.attribute("name", "home");
							static char const *const folders[] = { "Videos", "Music" };
							for (int f = 0; f < (load ? 2 : 1); ++f) g.node("dir", [&] {
								g.attribute("name", folders[f]);
								g.node("fs", [&] { g.attribute("label", Genode::String<32>(folders[f], " -> /")); g.attribute("writeable", "yes"); }); });
						});
						g.node("dir", [&] {
							g.attribute("name", "dev");
							g.node("log"); g.node("null"); g.node("rtc");
							g.node("jitterentropy", [&] { g.attribute("name", "random"); });
						});
						g.node("dir", [&] { g.attribute("name", "socket");
							g.node("lwip", [&] { g.attribute("dhcp", "yes"); }); });
						g.node("dir", [&] { g.attribute("name", "pipe"); g.node("pipe"); });
						g.node("dir", [&] {
							g.attribute("name", "etc");
							g.node("dir", [&] {
								g.attribute("name", "ssl");
								g.node("rom", [&] { g.attribute("name", "ca-bundle.crt"); g.attribute("binary", "no"); });
							});
						});
					});
				});
				g.node("route", [&] {
					g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "ready");
						g.node("child", [&] { g.attribute("name", "folders"); }); });
					g.node("service", [&] { g.attribute("name", "File_system");
						g.node("child", [&] { g.attribute("name", "data_fs"); }); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		/* Files: the program of the small apps that sees the whole Home, and nothing else */
		void _emit_files_stack(Generator &g, int i)
		{
			Genode::String<16> const name { "files", i };
			g.node("start", [&] {
				g.attribute("name", name.string());
				g.attribute("priority", -1);
				g.attribute("caps", 400);
				g.attribute("ram", "40M");
				g.node("binary", [&] { g.attribute("name", "hermos_app"); });
				g.node("config", [&] {
					g.attribute("app", "files");
					g.attribute("tz", _tz == 0x7fff ? 0 : _tz);
					g.attribute("persistent", _data_mounted() ? "yes" : "no");
					g.attribute("ready",      _data_mounted() ? "yes" : "no");
					g.node("vfs", [&] {
						/* /Home is the persistent data partition when there is one, else RAM (lost at reboot);
						 * no invented sample files */
						g.node("dir", [&] {
							g.attribute("name", "Home");
							if (_data_mounted()) {
								g.node("fs", [&] { g.attribute("writeable", "yes"); });
							} else {
								/* one RAM file system: things can be moved from one folder to another */
								g.node("ram");
							}
						});
					});
				});
				g.node("route", [&] {
					g.node("service", [&] { g.attribute("name", "Gui"); g.node("parent"); });
					if (_data_mounted())
						g.node("service", [&] {
							g.attribute("name", "File_system");
							g.node("child", [&] { g.attribute("name", "data_fs"); });
						});
					if (_data_mounted())
						g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "ready");
							g.node("child", [&] { g.attribute("name", "folders"); }); });
					g.node("service", [&] { g.attribute("name", "Report"); g.attribute("label", "open_request");
						g.node("parent", [&] { g.attribute("label", "open_request"); }); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		/*
		 * NetSurf (step 2 of doc/COMPONENTS_PLAN.md): the browser draws into its Cell's Gui
		 * session; it reaches the network through its own lwIP stack (DHCP from the nic_router's
		 * downlink domain), resources and fonts come from netsurf_res.tar, TLS uses ca-bundle.crt.
		 */
		void _emit_netsurf_stack(Generator &g, int i)
		{
			Genode::String<16> const name { "netsurf", i };
			g.node("start", [&] {
				g.attribute("name", name.string());
				g.attribute("priority", -1);
				g.attribute("caps", 1500);
				g.attribute("ram", "192M");
				g.node("binary", [&] { g.attribute("name", "netsurf"); });
				g.node("config", [&] {
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log");
						g.attribute("stderr", "/dev/log");
						g.attribute("rtc",    "/dev/rtc");
						g.attribute("rng",    "/dev/urandom");
						g.attribute("socket", "/socket");
						g.attribute("pipe",   "/pipe");
					});
					g.node("vfs", [&] {
						g.node("dir", [&] {
							g.attribute("name", "dev");
							g.node("log"); g.node("null"); g.node("rtc");
							g.node("jitterentropy", [&] { g.attribute("name", "random"); });
							g.node("jitterentropy", [&] { g.attribute("name", "urandom"); });
						});
						g.node("dir", [&] {
							g.attribute("name", "socket");
							g.node("lwip", [&] { g.attribute("dhcp", "yes"); });
						});
						/* curl's resolver thread signals through a pipe ("failed to create pipe at /new") */
						g.node("dir", [&] { g.attribute("name", "pipe"); g.node("pipe"); });
						g.node("tar", [&] { g.attribute("name", "netsurf_res.tar"); });
						g.node("dir", [&] {
							g.attribute("name", "etc");
							g.node("dir", [&] {
								g.attribute("name", "ssl");
								g.node("rom", [&] { g.attribute("name", "ca-bundle.crt"); g.attribute("binary", "no"); });
							});
							if (_config.node().attribute_value("netsurf_selftest", false))
								g.node("inline", [&] {
									g.attribute("name", "netsurf_start_url");
									g.append_quoted("http://example.com/");   /* HID: inline content is quoted lines */
								});
						});
						g.node("dir", [&] { g.attribute("name", "tmp"); g.node("ram"); });
						g.node("dir", [&] { g.attribute("name", "home"); g.node("ram"); });
					});
				});
				g.node("route", [&] {
					g.node("service", [&] { g.attribute("name", "Gui"); g.node("parent"); });
					g.node("service", [&] { g.attribute("name", "Nic"); g.node("parent"); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		/*
		 * W1 browser (doc/W1.md): five children per window. Only page_fetch reaches the network,
		 * only the W1 cell sees the page, and the browser (app<N>, the one with the Gui session,
		 * so the Gui server places it in Cell N) sees W1's card of the page, nothing else.
		 * Their reports stay in their own report_rom. Closing the window removes all five.
		 */
		/*
		 * A web reader of a program's own: message board, reader, the init that hosts one cell for each
		 * page, and the only part with network. 'Web_size' in MiB: with scripts a page needs much more.
		 */
		using Name = Genode::String<24>;
		struct Web_size { unsigned rom, reader, cell, fetch, page; };

		void _emit_web_stack(Generator &g, Name const &app, Name const &rom, Name const &reader, Name const &cell,
		                     Name const &fetch, Name const &load, bool downloads, Web_size const size)
		{
			auto ram = [&] (unsigned mib) { g.attribute("ram", Genode::String<16>(mib, "M")); };
			auto route_rom = [&] (char const *label) {
				g.node("service", [&] {
					g.attribute("name", "ROM"); g.attribute("label", label);
					g.node("child", [&] { g.attribute("name", rom); });
				});
			};
			auto route_report = [&] {
				g.node("service", [&] {
					g.attribute("name", "Report");
					g.node("child", [&] { g.attribute("name", rom); });
				});
			};
			auto parent_rest = [&] { g.node("any-service", [&] { g.node("parent"); }); };
			auto policy = [&] (Name const &client, char const *rom_label, Name const &writer, char const *report) {
				g.node("policy", [&] {
					g.attribute("label",  Genode::String<64>(client, " -> ", rom_label));
					g.attribute("report", Genode::String<64>(writer, " -> ", report));
				});
			};

			g.node("start", [&] {
				g.attribute("name", rom);
				g.attribute("priority", -1);
				g.attribute("caps", 150);
				ram(size.rom);   /* keeps a copy of each report: page, bundle (up to 32 MB), answers */
				g.node("binary", [&] { g.attribute("name", "report_rom"); });
				g.node("provides", [&] {
					g.node("service", [&] { g.attribute("name", "Report"); });
					g.node("service", [&] { g.attribute("name", "ROM"); });
				});
				g.node("config", [&] {
					g.attribute("verbose", "no");   /* neither addresses nor pages reach the log */
					policy(reader, "request", app,    "request");
					policy(app,    "answer",  reader, "answer");
					policy(app,    "card",    Name(cell, " -> w1"), "card");
					policy(fetch,  "web_request", reader, "fetch");
					policy(reader, "status",  fetch,  "status");
					policy(cell,   "page",    fetch,  "page");
					policy(cell,   "config",  reader, "cell");
					policy(reader, "card",    Name(cell, " -> w1"), "card");
					/* scripts: the page goes to the reader, page and scripts to the script cell */
					policy(reader, "page",      fetch,  "page");
					policy(cell,   "bundle",    reader, "bundle");
					policy(reader, "js_result", Name(cell, " -> js"), "result");
					policy(cell,   "rendered",  Name(cell, " -> js"), "rendered");
					/* downloads for the scripts: listed by the script cell, answered by the reader */
					policy(reader, "net_request",  Name(cell, " -> js"), "net_request");
					policy(cell,   "net_response", reader, "net_response");
					if (downloads) {
						policy(load, "load_request", app,  "load");
						policy(app,  "load_state",   load, "state");
					}
				});
				g.node("route", [&] { parent_rest(); });
			});

			g.node("start", [&] {
				g.attribute("name", reader);
				g.attribute("priority", -1);
				g.attribute("caps", 200);
				ram(size.reader);   /* page and scripts for the script cell (up to 32 MB), twice */
				g.node("binary", [&] { g.attribute("name", "web_reader"); });
				g.node("route", [&] {
					route_rom("request"); route_rom("status"); route_rom("card");
					route_rom("page"); route_rom("js_result"); route_rom("net_request");
					route_report(); parent_rest();
				});
			});

			/* hosts one W1 cell per page */
			g.node("start", [&] {
				g.attribute("name", cell);
				g.attribute("priority", -1);
				g.attribute("caps", 800);
				ram(size.cell);   /* W1, and the script cell when a page needs it */
				g.node("binary", [&] { g.attribute("name", "init"); });
				g.node("route", [&] {
					route_rom("config"); route_rom("page"); route_rom("bundle"); route_rom("rendered");
					route_rom("net_response");
					route_report(); parent_rest();
				});
			});

			/* the only child with network access: no files, keys, or GUI */
			g.node("start", [&] {
				g.attribute("name", fetch);
				g.attribute("priority", -1);
				g.attribute("caps", 1500);
				ram(size.fetch);   /* downloads of up to 16 MB (scripts of web apps) */
				g.node("binary", [&] { g.attribute("name", "page_fetch"); });
				g.node("config", [&] {
					g.attribute("max_bytes", size.page*1024*1024ul);
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log");
						g.attribute("socket", "/socket");  g.attribute("rng", "/dev/random");
						g.attribute("pipe",   "/pipe");    g.attribute("rtc", "/dev/rtc");
					});
					g.node("vfs", [&] {
						g.node("dir", [&] {
							g.attribute("name", "dev");
							g.node("log"); g.node("null"); g.node("rtc");
							g.node("jitterentropy", [&] { g.attribute("name", "random"); });
						});
						g.node("dir", [&] { g.attribute("name", "socket");
							g.node("lwip", [&] { g.attribute("dhcp", "yes"); }); });
						g.node("dir", [&] { g.attribute("name", "pipe"); g.node("pipe"); });
						g.node("dir", [&] {
							g.attribute("name", "etc");
							g.node("dir", [&] {
								g.attribute("name", "ssl");
								g.node("rom", [&] { g.attribute("name", "ca-bundle.crt"); g.attribute("binary", "no"); });
							});
						});
						g.node("dir", [&] {
							g.attribute("name", "web");
							g.node("rom", [&] {
								g.attribute("name", "request"); g.attribute("label", "web_request");
								g.attribute("binary", "no");
							});
						});
					});
				});
				g.node("route", [&] {
					route_rom("web_request"); route_report();
					g.node("service", [&] { g.attribute("name", "Nic"); g.node("parent"); });
					parent_rest();
				});
			});
		}

		void _emit_w1_browser_stack(Generator &g, int i)
		{
			Name const app { "app", i }, rom { "wbrom", i }, reader { "wbreader", i },
			           cell { "wbcell", i }, fetch { "wbfetch", i }, load { "wbload", i };
			bool const downloads = _data_mounted();      /* a live system would lose the files */
			_emit_web_stack(g, app, rom, reader, cell, fetch, load, downloads, { 128, 80, 420, 112, 16 });

			auto route_rom = [&] (char const *label) {
				g.node("service", [&] {
					g.attribute("name", "ROM"); g.attribute("label", label);
					g.node("child", [&] { g.attribute("name", rom); });
				});
			};
			auto route_report = [&] {
				g.node("service", [&] {
					g.attribute("name", "Report");
					g.node("child", [&] { g.attribute("name", rom); });
				});
			};
			auto parent_rest = [&] { g.node("any-service", [&] { g.node("parent"); }); };

			/* writes what the person downloads: these three folders and the network, nothing else */
			static char const *const folders[] = { "Videos", "Music", "Downloads" };
			if (downloads) g.node("start", [&] {
				g.attribute("name", load);
				g.attribute("priority", -1);
				g.attribute("caps", 1500);
				g.attribute("ram", "64M");
				g.node("binary", [&] { g.attribute("name", "file_fetch"); });
				g.node("config", [&] {
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log");
						g.attribute("socket", "/socket");  g.attribute("rng", "/dev/random");
						g.attribute("pipe",   "/pipe");    g.attribute("rtc", "/dev/rtc");
					});
					g.node("vfs", [&] {
						g.node("dir", [&] {
							g.attribute("name", "load");
							/* 'ready' first: it comes when the folders of a new disk exist */
							g.node("rom", [&] { g.attribute("name", "ready"); g.attribute("binary", "no"); });
							g.node("rom", [&] { g.attribute("name", "request"); g.attribute("label", "load_request"); g.attribute("binary", "no"); });
						});
						g.node("dir", [&] {
							g.attribute("name", "home");
							for (char const *f : folders) g.node("dir", [&] {
								g.attribute("name", f);
								g.node("fs", [&] { g.attribute("label", Genode::String<32>(f, " -> /")); g.attribute("writeable", "yes"); }); });
						});
						g.node("dir", [&] {
							g.attribute("name", "dev");
							g.node("log"); g.node("null"); g.node("rtc");
							g.node("jitterentropy", [&] { g.attribute("name", "random"); });
						});
						g.node("dir", [&] { g.attribute("name", "socket");
							g.node("lwip", [&] { g.attribute("dhcp", "yes"); }); });
						g.node("dir", [&] { g.attribute("name", "pipe"); g.node("pipe"); });
						g.node("dir", [&] {
							g.attribute("name", "etc");
							g.node("dir", [&] {
								g.attribute("name", "ssl");
								g.node("rom", [&] { g.attribute("name", "ca-bundle.crt"); g.attribute("binary", "no"); });
							});
						});
					});
				});
				g.node("route", [&] {
					route_rom("load_request"); route_report();
					g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "ready");
						g.node("child", [&] { g.attribute("name", "folders"); }); });
					g.node("service", [&] { g.attribute("name", "File_system");
						g.node("child", [&] { g.attribute("name", "data_fs"); }); });
					g.node("service", [&] { g.attribute("name", "Nic"); g.node("parent"); });
					parent_rest();
				});
			});

			g.node("start", [&] {
				g.attribute("name", app);
				g.attribute("priority", -1);
				g.attribute("caps", 300);
				g.attribute("ram", "48M");
				g.node("binary", [&] { g.attribute("name", "w1_browser"); });
				Genode::String<256> const start = _config.node().attribute_value("w1_browser_start", Genode::String<256>());
				g.node("config", [&] {
					if (start.length() > 1) g.attribute("start", start);
					g.attribute("downloads", downloads ? "yes" : "no"); });
				g.node("route", [&] {
					route_rom("answer"); route_rom("card");
					g.node("service", [&] { g.attribute("name", "Report"); g.attribute("label", "load_done");
						g.node("parent", [&] { g.attribute("label", "load_done"); }); });
					route_report();
					if (downloads) route_rom("load_state");
					g.node("service", [&] { g.attribute("name", "Gui"); g.node("parent"); });
					parent_rest();
				});
			});
		}

		/* ---- the page of the agents: everything on it comes from Hermes' report, nothing is invented ---- */
		Reporter _hermes_command { _env, "command", "hermes_command", 4096 };
		Constructible<Attached_rom_dataspace> _hermes_rom { };
		Signal_handler<Main> _hermes_sigh { _env.ep(), *this, &Main::_handle_hermes };
		bool     _hermes_saved { false };      /* there are agents: Hermes starts with HermOS */
		bool     _hermes_up    { false };      /* his report has come */
		unsigned _hermes_cmd   { 0 }, _hermes_tells { 0 };
		unsigned _agent_open   { 0 };          /* the agent whose page is shown, 0: the list */
		bool     _agent_sure   { false };      /* delete asks twice */
		bool     _wish_edit    { false };
		char     _wish[400]    { };
		unsigned _wish_len     { 0 };
		enum Agent_do { DO_NONE, DO_NEW, DO_YES, DO_NO, DO_OPEN, DO_BACK, DO_PAUSE, DO_RUN, DO_STOP, DO_DELETE, DO_AI };
		struct { Agent_do what; unsigned agent; } _agent_row[11] { };

		static void _quoted_text(Node const &n, char *to, size_t cap)
		{
			size_t at = 0; to[0] = 0;
			n.for_each_quoted_line([&] (Node::Quoted_line const &l) {
				for (size_t i = 0; i < l.bytes.num_bytes && at + 1 < cap; ++i) to[at++] = l.bytes.start[i];
				if (!l.last && at + 1 < cap) to[at++] = ' ';
				to[at] = 0; });
		}

		void _hermes_say(char const *what, unsigned agent = 0, char const *seal = nullptr, char const *text = nullptr)
		{
			(void)_hermes_command.generate([&] (Generator &g) {
				g.attribute("id", ++_hermes_cmd); g.attribute("do", what);
				if (agent) g.attribute("agent", agent);
				if (seal)  g.attribute("seal", seal);
				if (text)  g.append_quoted(text, Genode::strlen(text)); });
		}

		void _hermes_start()
		{
			if (_hermes_on) return;
			_hermes_on = true; _emit_apps_config();
			log("HermOS: Hermes starts with his agents");
		}

		void _open_agents() { _hermes_start(); _agent_open = 0; _agent_sure = false; _wish_edit = false; _open_sys_page(Scene::SYS_PAGE_AGENTS); }

		Genode::String<40> _hermes_words()
		{
			using S = Genode::String<40>;
			if (!_hermes_on || !_hermes_up || !_hermes_rom.constructed() || !_hermes_rom->valid()) return S("Answers questions. Click: agents");
			Node const &n = _hermes_rom->node(); unsigned c = 0;
			n.for_each_sub_node("agent", [&] (Node const &) { ++c; });
			if (n.attribute_value("running", 0u))      return S("An agent is working");
			if (n.attribute_value("thinking", false))  return S("Writes a plan...");
			return c ? S(c, c == 1 ? " agent" : " agents") : S("No agents yet. Click: new agent");
		}

		void _handle_hermes()
		{
			_hermes_rom->update();
			if (!_hermes_rom->valid()) return;
			Node const &n = _hermes_rom->node();
			if (!n.has_type("hermes")) return;
			_hermes_up = true;
			unsigned agents = 0; n.for_each_sub_node("agent", [&] (Node const &) { ++agents; });
			if (n.attribute_value("saves", false) && (agents > 0) != _hermes_saved) { _hermes_saved = agents > 0; _settings_save(); }
			unsigned const tells = n.attribute_value("tells", 0u);
			if (tells != _hermes_tells) {
				_hermes_tells = tells;
				static char t[620]; n.with_optional_sub_node("tell", [&] (Node const &x) { _quoted_text(x, t, sizeof t); });
				if (t[0]) _ai_response = Genode::String<2048>("Hermes: ", (char const *)t);
			}
			if (_sstate.sys_page == Scene::SYS_PAGE_AGENTS) _fill_sys_page();
			_dirty = true;
		}

		void _fill_agents(Scene::SysPage &pg, auto const &row)
		{
			using S = Genode::String<88>; char t[200];
			for (auto &r : _agent_row) r = { DO_NONE, 0 };
			auto link = [&] (char const *k, char const *v, Agent_do what, unsigned agent = 0) {
				if (pg.row_count >= 11) return;
				row(k, v); pg.rows[pg.row_count - 1].link = true; _agent_row[pg.row_count - 1] = { what, agent }; };
			_cpy(pg.title, sizeof pg.title, "Agents");
			_cpy(pg.intro, sizeof pg.intro, "Say what an agent should do and when. You read his plan first, then he works by himself.");
			if (!_hermes_on || !_hermes_up || !_hermes_rom->valid()) { row("Hermes", "is starting...", true); return; }
			Node const &n = _hermes_rom->node();
			if (!_ai_ready()) { link("First", "agents need an AI with a key: click to choose one", DO_AI);
			                    _cpy(pg.note1, sizeof pg.note1, "The local Shiro is too small to write a plan."); }
			if (!n.attribute_value("saves", false)) _cpy(pg.note2, sizeof pg.note2, "No HermOS disk: the agents are gone after a restart.");
			n.with_optional_sub_node("why", [&] (Node const &x) { _quoted_text(x, t, sizeof t); _cpy(pg.note0, sizeof pg.note0, t); });

			if (_wish_edit) {
				row("New agent", "write what he should do and when, then Enter (Esc: stop)");
				/* the end of a long sentence in four lines */
				enum { LINE = 66 };
				unsigned const from = _wish_len > 4*LINE - 1 ? (_wish_len - (4*LINE - 1) + LINE - 1)/LINE*LINE : 0;
				for (unsigned k = 0; k < 4 && from + k*LINE <= _wish_len; ++k) {
					char l[LINE + 2] { }; unsigned i = 0; for (; i < LINE && from + k*LINE + i < _wish_len; ++i) l[i] = _wish[from + k*LINE + i];
					if (from + k*LINE + i == _wish_len && i < LINE) l[i] = '_';
					row("", l); }
				_cpy(pg.note1, sizeof pg.note1, "For example: every morning at 8 read https://genode.org/news/ and write three lines about it in Notes.");
				return;
			}
			if (n.attribute_value("thinking", false)) { row("New agent", S(_ai_name(), " is writing the plan...").string()); link("Stop", "click: no plan", DO_NO); return; }

			bool proposal = false;
			n.with_optional_sub_node("proposal", [&] (Node const &p) {
				proposal = true;
				_cpy(pg.intro, sizeof pg.intro, "This is his plan. He may do exactly this and nothing else.");
				unsigned i = 0, all = 0; p.for_each_sub_node("line", [&] (Node const &) { ++all; });
				p.for_each_sub_node("line", [&] (Node const &x) {
					if (i < 8) { _quoted_text(x, t, 88); row(i ? S("Step ", i).string() : "Agent", t); }
					++i; });
				if (all > 8) _cpy(pg.note0, sizeof pg.note0, S("And ", all - 8, " more steps: that is a lot. Better ask for less.").string());
				unsigned const costs = p.attribute_value("costs", 0u);
				_cpy(pg.note1, sizeof pg.note1, costs ? Genode::String<120>("Each time he works he asks ", _ai_name(), costs == 1 ? " once" : S(" ", costs, " times").string(), ", and that is billed to your key.").string() : "He works without an AI: it costs nothing.");
				link("Yes", "create this agent", DO_YES); link("No", "forget this plan", DO_NO);
			});
			if (proposal) return;

			if (_agent_open) {
				bool found = false; unsigned const run = n.attribute_value("running", 0u);
				n.for_each_sub_node("agent", [&] (Node const &a) {
					if (a.attribute_value("id", 0u) != _agent_open) return;
					found = true; bool const paused = a.attribute_value("paused", false);
					a.with_optional_sub_node("name", [&] (Node const &x) { _quoted_text(x, t, 30); _cpy(pg.title, sizeof pg.title, t); });
					char when[60] { }; a.with_optional_sub_node("when", [&] (Node const &x) { _quoted_text(x, when, sizeof when); });
					Genode::String<32> const next = a.attribute_value("next", Genode::String<32>());
					_cpy(pg.intro, sizeof pg.intro, Genode::String<110>((char const *)when, run == _agent_open ? "  -  he is working now" : paused ? "  -  paused" : next.length() > 1 ? "  -  next: " : "", run == _agent_open || paused ? "" : next.string()).string());
					if (!a.attribute_value("allowed", false)) _cpy(pg.note0, sizeof pg.note0, "His plan was changed outside of HermOS. He does not work any more: delete him and make him anew.");
					unsigned all = 0; a.for_each_sub_node("line", [&] (Node const &) { ++all; });
					unsigned i = 0; a.for_each_sub_node("line", [&] (Node const &x) {
						if (i == 4 && all > 5) row("", S("and ", all - 4, " more steps").string());
						else if (i && i < 5) { _quoted_text(x, t, 88); row(S("Step ", i).string(), t); }
						++i; });
					i = 0; a.for_each_sub_node("entry", [&] (Node const &x) { if (i++ < 3) { _quoted_text(x, t, 88); row(i == 1 ? "Diary" : "", t, !x.attribute_value("ok", true)); } });
					if (run == _agent_open) link("Stop", "click: he stops now", DO_STOP, _agent_open);
					else link("Work now", "click: he does it once, now", DO_RUN, _agent_open);
					link(paused ? "Go on" : "Pause", paused ? "click: he works at his times again" : "click: he waits until you say go on", DO_PAUSE, paused ? 0 : _agent_open);
					link("Delete", _agent_sure ? "click again: he is gone with his diary" : "click", DO_DELETE, _agent_open);
					link("Back", "all agents", DO_BACK);
				});
				if (found) return;
				_agent_open = 0;
			}
			link("New agent", "click and write what he should do", DO_NEW);
			unsigned shown = 0, all = 0;
			n.for_each_sub_node("agent", [&] (Node const &a) {
				++all; if (pg.row_count >= 10) return;
				++shown; unsigned const id = a.attribute_value("id", 0u); char when[60] { };
				a.with_optional_sub_node("name", [&] (Node const &x) { _quoted_text(x, t, 28); });
				a.with_optional_sub_node("when", [&] (Node const &x) { _quoted_text(x, when, sizeof when); });
				Genode::String<32> const next = a.attribute_value("next", Genode::String<32>());
				link(t, S(n.attribute_value("running", 0u) == id ? "working now, " : !a.attribute_value("allowed", false) ? "does not work, " : a.attribute_value("paused", false) ? "paused, " : !a.attribute_value("ok", true) ? "last time it failed, " : "",
				          (char const *)when, next.length() > 1 ? ", next: " : "", next).string(), DO_OPEN, id); });
			if (!all && !pg.note0[0]) _cpy(pg.note0, sizeof pg.note0, "There are no agents yet.");
			if (all > shown) _cpy(pg.note0, sizeof pg.note0, S("And ", all - shown, " more.").string());
			if (!pg.note1[0]) _cpy(pg.note1, sizeof pg.note1, "They can read web pages, search, ask the AI, read and write notes, and show a message. They cannot delete anything.");
		}

		bool _agents_click(int i)
		{
			auto const r = _agent_row[i];
			if (r.what != DO_DELETE) _agent_sure = false;
			switch (r.what) {
			case DO_NONE:  return false;
			case DO_AI:    _open_sys_page(Scene::SYS_PAGE_AI); return true;
			case DO_NEW:   if (!_ai_ready()) { _open_sys_page(Scene::SYS_PAGE_AI); return true; } _wish_edit = true; _wish_len = 0; _wish[0] = 0; return true;
			case DO_YES:   { Genode::String<32> seal; _hermes_rom->node().with_optional_sub_node("proposal", [&] (Node const &p) { seal = p.attribute_value("seal", Genode::String<32>()); }); _hermes_say("yes", 0, seal.string()); return true; }
			case DO_NO:    _hermes_say("no"); return true;
			case DO_OPEN:  _agent_open = r.agent; return true;
			case DO_BACK:  _agent_open = 0; return true;
			case DO_PAUSE: _hermes_say(r.agent ? "pause" : "resume", _agent_open); return true;
			case DO_RUN:   _hermes_say("run", r.agent); return true;
			case DO_STOP:  _hermes_say("stop"); return true;
			case DO_DELETE: if (!_agent_sure) { _agent_sure = true; return true; } _agent_sure = false; _hermes_say("delete", r.agent); _agent_open = 0; return true;
			}
			return false;
		}

		void _wish_key(Input::Keycode key, Input::Codepoint cp)
		{
			if (key == Input::KEY_ESC) _wish_edit = false;
			else if (key == Input::KEY_ENTER) { if (_wish_len >= 8) { _wish_edit = false; _hermes_say("new", 0, nullptr, _wish); } }
			else if (key == Input::KEY_BACKSPACE) { if (_wish_len) do --_wish_len; while (_wish_len && (_wish[_wish_len] & 0xc0) == 0x80); _wish[_wish_len] = 0; }
			else if (cp.valid() && cp.value >= 32 && cp.value != 127 && cp.value < 0x10000 && _wish_len + 4 < sizeof _wish) {
				unsigned const v = cp.value;       /* UTF-8, for Bulgarian and German sentences */
				if (v < 0x80) _wish[_wish_len++] = char(v);
				else if (v < 0x800) { _wish[_wish_len++] = char(0xc0 | v >> 6); _wish[_wish_len++] = char(0x80 | (v & 63)); }
				else { _wish[_wish_len++] = char(0xe0 | v >> 12); _wish[_wish_len++] = char(0x80 | (v >> 6 & 63)); _wish[_wish_len++] = char(0x80 | (v & 63)); }
				_wish[_wish_len] = 0;
			}
		}

		/* ---- Hermes and his agents (src/app/hermes) ----
		 * He runs when the person has opened the Agents page or has agents; the disk stays unmounted otherwise. */
		bool _hermes_on { false };

		void _emit_hermes(Generator &g)
		{
			Name const app { "hermes" }, rom { "hrom" };
			bool const disk = _data_mounted();
			_emit_web_stack(g, app, rom, "hreader", "hcell", "hfetch", "", false, { 24, 24, 72, 64, 4 });

			g.node("start", [&] {
				g.attribute("name", "hermes");
				g.attribute("priority", -1);
				g.attribute("caps", 400);
				g.attribute("ram", "48M");
				g.node("config", [&] {
					g.attribute("tz", _tz == 0x7fff ? 0 : _tz);
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log"); g.attribute("rtc", "/dev/rtc"); });
					g.node("vfs", [&] {
						g.node("dir", [&] { g.attribute("name", "dev"); g.node("log"); g.node("null"); g.node("rtc"); });
						/* 'ready' first: it comes when the folders of a new disk exist */
						if (disk) g.node("rom", [&] { g.attribute("name", "ready"); g.attribute("binary", "no"); });
						auto folder = [&] (char const *dir, char const *label) {
							g.node("dir", [&] {
								g.attribute("name", dir);
								if (disk) g.node("fs", [&] { g.attribute("label", Genode::String<32>(label, " -> /")); g.attribute("writeable", "yes"); }); }); };
						folder("hermes", "Hermes"); folder("notes", "Notes");
					});
				});
				g.node("route", [&] {
					auto own = [&] (char const *service, char const *label) {
						g.node("service", [&] {
							g.attribute("name", service); g.attribute("label", label);
							g.node("child", [&] { g.attribute("name", rom); }); }); };
					auto up = [&] (char const *service, char const *label) {
						g.node("service", [&] {
							g.attribute("name", service); g.attribute("label", label);
							g.node("parent", [&] { g.attribute("label", label); }); }); };
					own("ROM", "answer"); own("ROM", "card"); own("Report", "request");
					up("ROM", "hermes_command"); up("ROM", "hermes_response");
					up("Report", "hermes_request"); up("Report", "hermes_state");
					g.node("service", [&] { g.attribute("name", "ROM"); g.attribute("label", "ready");
						g.node("child", [&] { g.attribute("name", "folders"); }); });
					g.node("service", [&] { g.attribute("name", "File_system");
						g.node("child", [&] { g.attribute("name", "data_fs"); }); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		/* emit the nested "apps" init config (one <start> per running app) */
		/* the persistent data partition is served only while some app can use it */
		bool _data_mounted() const
		{
			if (!_data_part || _data_hold) return false;
			if (_upd_needs_disk() || _hermes_on) return true;
			for (int i = 0; i < MAX_APPS; ++i) if (_app_kind[i] != APP_NONE) return true;
			return false;
		}

		/* part_block exposes partition <N> of the disk the scan found; data_fs serves it
		 * as a File_system (the rump kernel's ext2fs). The disk is named only by the
		 * label the drivers' per-disk policies expect (data_<ahci1|nvme0>). */
		void _emit_data_stack(Generator &g)
		{
			Genode::String<24> const dlabel("data_", _data_label.string());

			g.node("start", [&] {
				g.attribute("name", "data_part");
				g.attribute("caps", 120);
				g.attribute("ram", "8M");
				g.node("provides", [&] { g.node("service", [&] { g.attribute("name", "Block"); }); });
				g.node("binary", [&] { g.attribute("name", "part_block"); });
				g.node("config", [&] {
					g.node("policy", [&] {
						g.attribute("label_prefix", "data_fs");
						g.attribute("partition", _data_part);
						g.attribute("writeable", "yes");
					});
					/* the updater writes only the area that is not running; the running one it can read */
					if (_upd_possible()) {
						auto area = [&] (char const *suffix, uint32_t part, bool writeable = true) {
							g.node("policy", [&] {
								g.attribute("label_prefix", "update_disk");
								g.attribute("label_suffix", suffix);
								g.attribute("partition", part);
								g.attribute("writeable", writeable ? "yes" : "no"); }); };
						area(" -> area", _areas.booted == 'a' ? _areas.b : _areas.a);
						area(" -> old",  _areas.booted == 'a' ? _areas.a : _areas.b, false);
						area(" -> boot", _part_boot);
					}
				});
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "Block");
						g.node("parent", [&] { g.attribute("label", dlabel.string()); });
					});
					g.node("any-service", [&] { g.node("parent"); });
				});
			});

			g.node("start", [&] {
				g.attribute("name", "data_fs");
				g.attribute("caps", 400);
				g.attribute("ram", "40M");
				g.node("provides", [&] { g.node("service", [&] { g.attribute("name", "File_system"); }); });
				g.node("binary", [&] { g.attribute("name", "vfs"); });
				g.node("config", [&] {
					g.node("vfs", [&] {
						g.node("rump", [&] {
							g.attribute("fs", "ext2fs");
							g.attribute("ram", "24M");
							g.attribute("writeable", "yes");
						});
					});
					/* no default policy: a program without a line here gets no file at all */
					auto policy = [&] (char const *label, char const *root, bool writeable = true) {
						g.node("policy", [&] {
							g.attribute("label_prefix", label);
							g.attribute("root", root);
							g.attribute("writeable", writeable ? "yes" : "no"); });
					};
					for (int i = 0; i < MAX_APPS; ++i) {
						policy(Genode::String<24>("files", i, " ->").string(), "/");
						policy(Genode::String<24>("vfs",   i, " ->").string(), "/");   /* the Terminal's /home */
					}
					policy("folders ->", "/");
					policy("hermes -> Hermes ->", "/Hermes");
					policy("hermes -> Notes ->",  "/Notes");
					policy("update_net",  "/Updates");
					policy("update_disk", "/Updates", false);
					for (int i = 0; i < MAX_APPS; ++i) {
						static char const *const load_to[] = { "Videos", "Music", "Downloads" };
						for (char const *f : load_to)
							policy(Genode::String<48>("wbload", i, " -> ", f, " ->").string(), Genode::String<24>("/", f).string());
						policy(Genode::String<48>("lyfind", i, " -> Videos ->").string(), "/Videos");
						policy(Genode::String<48>("lyload", i, " -> Videos ->").string(), "/Videos");
						policy(Genode::String<48>("lyload", i, " -> Music ->").string(), "/Music");
					}
					static App_kind const list_2[] = { APP_NOTES, APP_CALENDAR, APP_LYRA };
					for (App_kind k : list_2)
						for (int i = 0; i < MAX_APPS; ++i)
							for (char const *const *f = _small_app(k)->folders; *f; ++f) {
								Genode::String<24> const root("/", *f);
								policy(Genode::String<48>(_small_app(k)->name, i, " -> ", *f, " ->").string(), root.string());
								/* the Cell that decodes the files only reads them */
								if (k == APP_LYRA) policy(Genode::String<48>("lyra", i, " -> media -> ", *f, " ->").string(), root.string(), false);
							}
				});
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "Block");
						g.node("child", [&] { g.attribute("name", "data_part"); });
					});
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		/* creates the folders of the small apps before any of them starts */
		void _emit_folders(Generator &g)
		{
			g.node("start", [&] {
				g.attribute("name", "folders");
				g.attribute("priority", -1);
				g.attribute("caps", 200);
				g.attribute("ram", "4M");
				g.node("binary", [&] { g.attribute("name", "hermos_folders"); });
				g.node("provides", [&] { g.node("service", [&] { g.attribute("name", "ROM"); }); });
				g.node("config", [&] {
					g.node("vfs", [&] { g.node("fs", [&] { g.attribute("writeable", "yes"); }); });
					static char const *const list_3[] = { "Documents", "Downloads", "Pictures", "Videos", "Music", "Notes", "Calendar", "Trash", "Updates", "Hermes" };
					for (char const * name : list_3)
						g.node("folder", [&] { g.attribute("name", name); });
				});
				g.node("route", [&] {
					g.node("service", [&] { g.attribute("name", "File_system");
						g.node("child", [&] { g.attribute("name", "data_fs"); }); });
					g.node("any-service", [&] { g.node("parent"); });
				});
			});
		}

		void _emit_apps_config()
		{
			Reporter::Result const result = _apps_report.generate([&] (Generator &g) {
				/* the file system and the partition stand before the programs that wait for them */
				g.attribute("prio_levels", 2);
				g.node("parent-provides", [&] {
					g.node("service", [&] { g.attribute("name", "ROM"); });
					g.node("service", [&] { g.attribute("name", "CPU"); });
					g.node("service", [&] { g.attribute("name", "PD"); });
					g.node("service", [&] { g.attribute("name", "RM"); });
					g.node("service", [&] { g.attribute("name", "LOG"); });
					g.node("service", [&] { g.attribute("name", "Gui"); });
					g.node("service", [&] { g.attribute("name", "Timer"); });
					g.node("service", [&] { g.attribute("name", "Rtc"); });
					if (_audio_enabled()) g.node("service", [&] { g.attribute("name", "Play"); });
					g.node("service", [&] { g.attribute("name", "Report"); });
					g.node("service", [&] { g.attribute("name", "Block"); });
					g.node("service", [&] { g.attribute("name", "Nic"); });
				});
				g.node("default-route", [&] {
					g.node("any-service", [&] { g.node("parent"); });
				});
				g.node("default", [&] {
					g.attribute("caps", 100);
					g.attribute("ram", "2M");
				});
				g.node("report", [&] { g.attribute("child_ram", "yes"); });
				if (_data_mounted()) { _emit_data_stack(g); _emit_folders(g); }
				_emit_update(g);
				if (_hermes_on) _emit_hermes(g);
				for (int i = 0; i < MAX_APPS; ++i) {
					if (_app_kind[i] == APP_NONE) continue;
					if (Small_app const *a = _small_app(_app_kind[i])) { _emit_small_app(g, *a, i); if (a->kind == APP_LYRA && _data_mounted()) { _emit_lyra_online(g, "lyfind", "find", i); _emit_lyra_online(g, "lyload", "load", i); } continue; }
					if (_app_kind[i] == APP_TERMINAL) { _emit_terminal_stack(g, i); continue; }
					if (_app_kind[i] == APP_FILES)    { _emit_files_stack(g, i);    continue; }
					if (_app_kind[i] == APP_NETSURF)  { _emit_netsurf_stack(g, i);  continue; }
					if (_app_kind[i] == APP_W1_BROWSER) { _emit_w1_browser_stack(g, i); continue; }
					g.node("start", [&] {
						Genode::String<8> const name { "app", i };
						g.attribute("name", name.string());
						g.attribute("priority", -1);
						g.attribute("caps", 300);
						g.attribute("ram", "8M");
						g.node("binary", [&] { g.attribute("name", _app_binary(_app_kind[i])); });
						g.node("route", [&] {
							g.node("service", [&] {
								g.attribute("name", "Gui");
								g.node("parent");
							});
							g.node("any-service", [&] { g.node("parent"); });
						});
					});
				}
			});
			result.with_error([&] (Genode::Buffer_error) {
				Genode::error("HermOS: the configuration of the program Cells does not fit into its report, nothing starts"); });
		}

		/* printable, shortened excerpt for the log: prompts are private, replies are untrusted text */
		static Genode::String<100> _excerpt(char const *s, size_t len)
		{
			char buf[96]; size_t o = 0;
			size_t i = 0;
			for (; i < len && s[i] && o < 80; ++i) {
				unsigned char const c = (unsigned char)s[i];
				buf[o++] = (c < 0x20 || c == 0x7f) ? '?' : char(c);
			}
			if (i < len && s[i]) { buf[o++] = '.'; buf[o++] = '.'; buf[o++] = '.'; }
			buf[o] = 0;
			return Genode::String<100>(Cstring(buf));
		}

		void _handle_ai_command()
		{
			_ai_command->update();
			if (_ai_dropped) { _ai_dropped = false; _ai_waiting = false; _dirty = true; return; }   /* the user searches the internet instead */
			char const *p = _ai_command->local_addr<char>();
			size_t n = _ai_command->size();
			/* "@by <name>": who gave the answer. Without it: Shiro, from this computer */
			_cpy(_ai_from, sizeof _ai_from, "Shiro");
			if (n > 5 && !Genode::strcmp(p, "@by ", 4)) {
				size_t e = 4; while (e < n && e < 40 && p[e] != '\n') ++e;
				if (e < n && p[e] == '\n') { _cpy(_ai_from, Genode::min(sizeof _ai_from, e - 4 + 1), p + 4); p += e + 1; n -= e + 1; }
			}
			_ai_response = Genode::String<2048>(Cstring(p, n < 2047 ? n : 2047));
			log("HermOS ai_command: ", n, " bytes: '", _excerpt(p, n), "'");
			_ai_from_len = _ai_response.length();
			_ai_waiting = false;
			_render();
		}

		char   _ai_from[24] { "Shiro" };
		size_t _ai_from_len { 0 };        /* a message of the desktop itself has another length: from HermOS */

		/* "open iris", "start the terminal": no question for anybody, the desktop does it */
		bool _submit_open(char const *p)
		{
			static struct { char const *name; App_kind kind; } const programs[] {
				{ "files", APP_FILES }, { "notes", APP_NOTES }, { "calendar", APP_CALENDAR }, { "clock", APP_CLOCK },
				{ "calculator", APP_CALCULATOR }, { "lyra", APP_LYRA }, { "iris", APP_W1_BROWSER },
				{ "browser", APP_W1_BROWSER }, { "terminal", APP_TERMINAL }, { "netsurf", APP_NETSURF } };
			char w[32] { }; unsigned n = 0;
			for (; p[n] && n < sizeof(w) - 1; ++n) w[n] = (p[n] >= 'A' && p[n] <= 'Z') ? char(p[n] + 32) : p[n];
			if (p[n]) return false;
			while (n && (w[n-1] == ' ' || w[n-1] == '.' || w[n-1] == '!')) w[--n] = 0;
			char const *c = w; while (*c == ' ') ++c;
			if      (!Genode::strcmp(c, "open ", 5))  c += 5;
			else if (!Genode::strcmp(c, "start ", 6)) c += 6;
			else return false;
			if (!Genode::strcmp(c, "the ", 4)) c += 4;
			for (auto const &e : programs) {
				if (Genode::strcmp(c, e.name)) continue;
				int const slot = _slot_of(e.kind);
				if (slot < 0) _launch_app(e.kind);
				else { _win_open[slot] = true; _bar_focused = false; _bring_to_front(slot); _dirty = true; }
				return true;
			}
			return false;
		}

		void _submit_prompt()
		{
			if (_prompt_len == 0) return;
			if (_submit_open(_prompt)) { _prompt_len = 0; _prompt[0] = 0; _dirty = true; return; }
			if (_submit_web(_prompt)) {   /* a web address: W1 reads the page, the prompt stays out of the log */
				_prompt_len = 0;
				_prompt[0] = 0;
				_dirty = true;
				return;
			}
			_cpy(_last_question, sizeof _last_question, _prompt);
			_ai_dropped = false;
			_web_open = false; _ai_response = Genode::String<2048>();
			if (_service_asleep(13)) { _prompt_len = 0; _prompt[0] = 0; _dirty = true; return; }
			log("HermOS submitting prompt (", (unsigned)_prompt_len, " chars): '",
			    _excerpt(static_cast<char const *>(_prompt), _prompt_len), "'");
			_ai_waiting = true; _ai_since = _timer.elapsed_ms();
			(void)_ui_intent.generate([&] (Generator &g) {
				g.attribute("id", ++_prompt_id);   /* the same question asked twice is a new one */
				g.attribute("prompt", _prompt);    /* last: hermes_agent takes the rest of the line */
			});
			_prompt_len = 0;
			_prompt[0] = 0;
			_dirty = true;
		}

		/* render the AI reply as a small panel at the bottom of the screen.
		 * Only drawn when there is actual response text. */
		/*
		 * Shiro's answer offers to ask the internet. The user decides: the words leave the computer
		 * only after this click, and the button names who gets them.
		 */
		char        _last_question[512] { };
		bool        _ai_dropped = false;      /* the answer still to come is not wanted any more */
		Scene::Rect _ai_search_rect { 0, 0, 0, 0 };
		Scene::Rect _ai_close_rect  { 0, 0, 0, 0 };

		bool _search_offered() const { return _web_enabled() && _last_question[0]; }

		void _search_internet()
		{
			if (_service_asleep(15)) return;
			_ai_dropped  = _ai_waiting;
			_ai_waiting  = false;
			_ai_response = Genode::String<2048>();
			_web_submit(_last_question, true);
			_dirty = true;
		}

		bool _ai_click(int x, int y)
		{
			Scene::Rect const &c = _ai_close_rect;
			if (c.w > 0 && float(x) >= c.x && float(x) < c.x + c.w && float(y) >= c.y && float(y) < c.y + c.h) {
				_ai_response = Genode::String<2048>(); _dirty = true; return true; }
			Scene::Rect const &b = _ai_search_rect;
			if (b.w <= 0 || float(x) < b.x || float(x) >= b.x + b.w || float(y) < b.y || float(y) >= b.y + b.h) return false;
			_search_internet();
			return true;
		}

		void _draw_ai_response(Surface<Pixel> &surface)
		{
			_ai_search_rect = _ai_close_rect = Scene::Rect { 0, 0, 0, 0 };
			bool const thinking = _ai_waiting && _search_offered() && !_web_open;
			if (!thinking && !_ai_response.string()[0]) return;   /* no text -> nothing to draw */
			char const *text = thinking ? "Let me think. This can take a minute." : _ai_response.string();

			/* break the reply into lines of at most 58 characters: at a line break, else at the last space */
			enum { MAX_LINES = 16, LINE = 64 };
			char lines[MAX_LINES][LINE];
			int  n_lines = 0;
			{
				char const *src = text;
				while (*src && n_lines < MAX_LINES) {
					while (*src == ' ') ++src;
					int i = 0, last = -1;
					while (src[i] && src[i] != '\n' && i < 58) { if (src[i] == ' ') last = i; ++i; }
					int cut = (src[i] && src[i] != '\n' && last > 0) ? last : i;
					for (int j = 0; j < cut; ++j) lines[n_lines][j] = (src[j] == '\t' || src[j] == '\r') ? ' ' : src[j];
					lines[n_lines][cut] = 0;
					++n_lines;
					src += cut;
					if (*src == '\n') ++src;
				}
			}

			/* panel: 400 wide, as tall as its lines, pinned to the bottom centre */
			int const button = _search_offered() ? 44 : 0;
			int const pw = 400, ph = 40 + (n_lines < (thinking ? 2 : 6) ? (thinking ? 2 : 6) : n_lines) * 18 + 14 + button;
			int const px = _w / 2 - pw / 2;
			int const py = _h - ph - 20;

			_fill_rrect_glass(px, py, pw, ph, 12, 22, 32, 44, 255);   /* solid: a page below made it unreadable (N97) */
			_stroke_rrect(px, py, pw, ph, 12, _accent_r, _accent_g, _accent_b);
			_draw_text(surface, px + 16, py + 16, _solar(), thinking ? _ai_name() : _ai_response.length() == _ai_from_len ? (char const *)_ai_from : "HermOS");
			if (!thinking) {
				_draw_text(surface, px + pw - 26, py + 14, _white(), "x");
				_ai_close_rect = Scene::Rect { float(px + pw - 40), float(py), 40.0f, 38.0f };
			}

			for (int k = 0; k < n_lines; ++k)
				if (lines[k][0]) _draw_text(surface, px + 16, py + 40 + k * 18, _white(), lines[k]);

			if (button) {
				int const bx = px + 16, by = py + ph - 44, bw = pw - 32, bh = 30;
				_fill_rrect_glass(bx, by, bw, bh, 8, 60, 34, 14, 235);
				_stroke_rrect(bx, by, bw, bh, 8, _accent_r, _accent_g, _accent_b);
				char const *label = "Search the internet (asks DuckDuckGo)";
				_draw_text(surface, bx + (bw - int(_font.text_width(16.0f, label))) / 2, by + 6, _solar(), label);
				_ai_search_rect = Scene::Rect { float(bx), float(by), float(bw), float(bh) };
			}
		}

		/* ---- HermOS installer: a 9-step full-screen wizard ---- */

	int _icx(float px, char const *t)
	{ return _w / 2 - _font.text_width(px * 1.2f, t) / 2; }

	void _installer_nav(Surface<Pixel> &s, bool show_back, char const *next, bool next_accent)
	{
		if (show_back) _button(s, _w / 2 - 360, _iby(), 120, 36, "Back", false);
		_button(s, _w / 2 + 240, _iby(), 180, 36, next, next_accent);
	}

	bool _ihit_back(int x, int y) const
	{ return x >= _w/2 - 360 && x < _w/2 - 240 && y >= _iby() && y < _iby() + 36; }
	bool _ihit_next(int x, int y) const
	{ return x >= _w/2 + 240 && x < _w/2 + 420 && y >= _iby() && y < _iby() + 36; }
	/* setup page rows (y, canvas px): disk 272-336, install-to 368-424, size 456-508,
	 * keyboard 540-584, this computer 596, plan 618/636, confirmation 664 */
	bool _ihit_confirm(int x, int y) const
	{ return x >= _w/2 - 280 && x < _w/2 + 280 && y >= 660 && y < 684; }
	bool _ihit_minus(int x, int y) const
	{ return x >= _w/2 - 240 && x < _w/2 - 196 && y >= 464 && y < 500; }
	bool _ihit_plus(int x, int y) const
	{ return x >= _w/2 + 196 && x < _w/2 + 240 && y >= 464 && y < 500; }
	bool _ihit_where_prev(int x, int y) const
	{ return x >= _w/2 - 268 && x < _w/2 - 224 && y >= 378 && y < 414; }
	bool _ihit_where_next(int x, int y) const
	{ return x >= _w/2 + 224 && x < _w/2 + 268 && y >= 378 && y < 414; }
	bool _ihit_kbd_prev(int x, int y) const
	{ return x >= _w/2 - 268 && x < _w/2 - 224 && y >= 544 && y < 580; }
	bool _ihit_kbd_next(int x, int y) const
	{ return x >= _w/2 + 224 && x < _w/2 + 268 && y >= 544 && y < 580; }
	bool _ihit_mykee(int x, int y) const
	{ return x >= _w/2 - 280 && x < _w/2 + 280 && y >= 472 && y < 520; }
	bool _ihit_disk_prev(int x, int y) const
	{ return x >= _w/2 - 268 && x < _w/2 - 224 && y >= 286 && y < 322; }
	bool _ihit_disk_next(int x, int y) const
	{ return x >= _w/2 + 224 && x < _w/2 + 268 && y >= 286 && y < 322; }

	void _regenerate_mykee()
	{
		_mykee_seq += 47;
		Genode::String<48> k { "MK-V3-", (unsigned)_mykee_seq, "-7A4B" };
		_mykee_key = k;
	}

	void _installer_click(int x, int y)
	{
		/* V3 3-step installer: 0 = INST_SETUP, 1 = INST_ACTION, 2 = INST_COMPLETE */
		if (_installer_step == 0) {
			if (_ihit_disk_prev(x, y)) { _select_disk(_disk_sel - 1); _installer_confirm = false; _dirty = true; return; }
			if (_ihit_disk_next(x, y)) { _select_disk(_disk_sel + 1); _installer_confirm = false; _dirty = true; return; }
			if (_ihit_where_prev(x, y)) { _select_where(_where_sel - 1); _installer_confirm = false; _dirty = true; return; }
			if (_ihit_where_next(x, y)) { _select_where(_where_sel + 1); _installer_confirm = false; _dirty = true; return; }
			if (_ihit_minus(x, y)) { if (_alloc_gb > 1)      { --_alloc_gb; _dirty = true; } return; }
			if (_ihit_plus(x, y))  { if (_alloc_gb < _max_gb) { ++_alloc_gb; _dirty = true; } return; }
			if (_ihit_kbd_prev(x, y)) { _keyboard_select(-1); return; }
			if (_ihit_kbd_next(x, y)) { _keyboard_select(+1); return; }
			if (_ihit_mykee(x, y)) { _regenerate_mykee(); _dirty = true; return; }
			if (_ihit_confirm(x, y)) { _installer_confirm = !_installer_confirm; _dirty = true; return; }
			if (_ihit_next(x, y) && _installer_confirm && _install_ready()) {
				if (!_connect_block()) { log("HermOS installer: cannot open the target disk"); _dirty = true; return; }
				_install_start(); _installer_step = 1; _dirty = true;
				log("HermOS installer: INST_ACTION -> ", _disks[_disk_sel].label.string()); return;
			}
			if (_ihit_back(x, y)) { _installer_mode = false; _dirty = true;
			                        log("HermOS installer: cancelled -> desktop"); return; }
			return;
		}
		if (_installer_step == 1) return;   /* installing: timer-driven */
		if (_installer_step == 3) {
			if (x >= _w/2 - 75 && x < _w/2 + 75 && y >= _iby() && y < _iby() + 36) {
				_installer_mode = false; _installer_step = 0; _installer_confirm = false;
				_install_phase = INST_IDLE; _job.destruct(); _dirty = true;
			}
			return;
		}
		if (_installer_step == 2) {
			if (_ihit_next(x, y)) { _reboot(); return; }
			if (_ihit_back(x, y)) { _installer_mode = false; _dirty = true;
			                        log("HermOS installer: INST_COMPLETE -> desktop"); }
			return;
		}
	}

	/* ---- installer Cell geometry: 80% of the screen, centred ---- */
	int _iw()  const { return _w * 80 / 100; }
	int _ih()  const { return _h * 80 / 100; }
	int _ix()  const { return (_w - _iw()) / 2; }
	int _iy()  const { return (_h - _ih()) / 2; }
	int _iby() const { return _iy() + _ih() - 96; }   /* nav button row, inside the Cell */

	/* synchronous block I/O: read/write one byte range (must be block-aligned) */
	bool _blk_io(Block::Packet_descriptor::Opcode op, uint64_t byte_off, char *buf, size_t len)
	{
		size_t const bs = _blk_info.block_size;
		if (!bs || byte_off % bs || len % bs) return false;
		size_t const count = len / bs;
		Block::Packet_descriptor p = _block->alloc_packet(len);
		p = Block::Packet_descriptor(p, op, byte_off / bs, count);
		if (op == Block::Packet_descriptor::WRITE)
			Genode::memcpy(_block->tx()->packet_content(p), buf, len);
		_block->tx()->submit_packet(p);
		while (!_block->tx()->ack_avail())
			_env.ep().wait_and_dispatch_one_io_signal();
		p = _block->tx()->get_acked_packet();
		bool const ok = p.succeeded();
		if (ok && op == Block::Packet_descriptor::READ)
			Genode::memcpy(buf, _block->tx()->packet_content(p), len);
		_block->tx()->release_packet(p);
		return ok;
	}

	/* ---- installer: the disk work lives in installer_disk.h (host-tested) ---- */

	static bool _inst_write(void *ctx, uint64_t off, void const *buf, size_t len)
	{ return ((Main *)ctx)->_blk_io(Block::Packet_descriptor::WRITE, off, (char *)buf, len); }
	static bool _inst_read(void *ctx, uint64_t off, void *buf, size_t len)
	{ return ((Main *)ctx)->_blk_io(Block::Packet_descriptor::READ, off, (char *)buf, len); }

	Installer::Io                     _inst_io { this, _inst_write, _inst_read };
	Constructible<Installer::Job>     _job { };
	Genode::String<96>                _inst_error { };

	/* seconds since 1970 from the RTC (days-from-civil), 0 if there is no clock */
	uint32_t _unix_now()
	{
		if (!_rtc.constructed()) return 0;
		Rtc::Timestamp const t = _rtc->current_time();
		int64_t y = (int64_t)t.year - (t.month <= 2);
		int64_t const era = (y >= 0 ? y : y - 399) / 400;
		int64_t const yoe = y - era * 400;
		int64_t const doy = (153 * (t.month + (t.month > 2 ? -3 : 9)) + 2) / 5 + t.day - 1;
		int64_t const doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
		int64_t const days = era * 146097 + doe - 719468;
		return (uint32_t)(days * 86400 + t.hour * 3600 + t.minute * 60 + t.second);
	}

	/* release /home first: the installer must be the only writer of the disks */
	void _install_start()
	{
		_inst_error = "";
		if (_data_mounted()) {
			_data_hold = true;
			_emit_apps_config();
			_install_go_ms = _timer.elapsed_ms() + 4000;
			_install_phase = INST_FORMATTING; _install_pct = 0;
			log("HermOS installer: data services released, install begins when they have stopped");
			return;
		}
		_install_begin();
	}

	void _install_release_data_hold()
	{
		if (!_data_hold) return;
		_data_hold = false;
		_emit_apps_config();
		log("HermOS installer: data services restored");
	}

	void _install_begin()
	{
		/* look-only builds (--hermos-allow-install no) give every disk read-only;
		 * refuse before the first write instead of failing midway */
		if (!_blk_info.writeable) {
			_inst_error = "Installing is off in this look-only build: the disks are read-only";
			_install_phase = INST_FAILED; _installer_step = 3;
			log("HermOS installer: refused, the target disk is read-only (look-only build)");
			_install_release_data_hold();
			return;
		}
		uint32_t const now = _unix_now();
		uint64_t const seed = ((uint64_t)_timer.elapsed_ms() << 32) ^ now ^ ((uint64_t)(uintptr_t)this >> 4);
		Installer::Params p { _system_img.local_addr<uint8_t>(), _system_img.size(),
		                      (uint64_t)_blk_info.block_count, _alloc_gb * 1024ull * 1024 * 1024, seed, now };
		if (_where_count > 0 && _where[_where_sel].kind == Where::UPDATE) {
			p.mode = Installer::Params::Mode::UPDATE;
			p.expect_entries_crc = _disks[_disk_sel].layout.entries_crc;
			log("HermOS installer: plan: update the installed HermOS (data partition and GPT untouched)");
		} else if (_where_count > 0 && _where[_where_sel].kind != Where::ERASE) {
			Where const &w = _where[_where_sel];
			p.mode = Installer::Params::Mode::ALONGSIDE;
			p.region_first = w.first; p.region_last = w.last;
			p.replace_entry = w.kind == Where::REPLACE ? w.entry : 0;
			p.expect_entries_crc = _disks[_disk_sel].layout.entries_crc;
			if (w.kind == Where::FREE)
				log("HermOS installer: plan: free space LBA ", w.first, "..", w.last, ", other partitions untouched");
			else
				log("HermOS installer: plan: replace partition ", w.entry, " LBA ", w.first, "..", w.last,
				    ", other partitions untouched");
		} else
			log("HermOS installer: plan: whole disk");
		_job.construct(_inst_io, p);
		if (!_job->start()) {
			_inst_error = _job->error();
			_install_phase = INST_FAILED; _installer_step = 3;
			log("HermOS installer: cannot start: ", _job->error());
			_install_release_data_hold();
			return;
		}
		_install_phase = INST_FORMATTING;
		_install_pct = 0;
		log("HermOS installer: install started, data partition ", (unsigned)_alloc_gb, " GB");
	}

	/* one slice of work per timer tick, so the UI keeps showing progress */
	void _install_tick()
	{
		if (_install_go_ms && _timer.elapsed_ms() >= _install_go_ms) {
			_install_go_ms = 0;
			_install_begin();
		}
		if (!_job.constructed()) return;
		/* work for a quarter of a second between two pictures: with four steps per picture (V11.14) the
		 * drawing took most of the time, and a 477 GB disk more than half an hour in QEMU */
		uint64_t const slice = _timer.elapsed_ms();
		while (_job->step() && _timer.elapsed_ms() - slice < 250);
		_install_pct = _job->percent();

		using Installer::Phase;
		switch (_job->phase()) {
		case Phase::DONE:
			_install_phase = INST_DONE; _install_pct = 100; _installer_step = 2;
			_settings_after_install();
			log("HermOS installer: installed and verified (read back and compared) -> INST_COMPLETE");
			break;
		case Phase::FAILED:
			_inst_error = _job->error();
			_install_phase = INST_FAILED; _installer_step = 3;
			log("HermOS installer: FAILED: ", _job->error());
			_install_release_data_hold();
			break;
		case Phase::WIPE: case Phase::BOOT: _install_phase = INST_FORMATTING; break;
		case Phase::DATA:                   _install_phase = INST_COPYING;    break;
		default:                            _install_phase = INST_VERIFYING;  break;
		}
		_dirty = true;
	}

	/* a floating dynamic octagon: soft orange glow + dark glass + orange border */
	void draw_dynamic_octagon(int x, int y, int w, int h)
	{
		_glow_oct(x, y, w, h, _active_r, _active_g, _active_b);
		_fill_oct_glass(x, y, w, h, 13, 18, 30, 246);   /* nearly opaque: legible over any wallpaper (V10 bare-metal: washed out) */
		_stroke_oct(x, y, w, h, _accent_r, _accent_g, _accent_b);
	}

	void draw_installer(Surface<Pixel> &s)
	{
		draw_dynamic_octagon(_ix(), _iy(), _iw(), _ih());

		/* V3 3-step installer: 0 = INST_SETUP, 1 = INST_ACTION, 2 = INST_COMPLETE */
		switch (_installer_step) {
		case 0: {
			_text(s, _icx(26.0f, "Install HermOS"), 170, 26.0f, _white(), "Install HermOS");
			_text(s, _icx(13.0f, "Choose a disk and where on it HermOS goes."), 212, 14.5f, _muted(),
			      "Choose a disk and where on it HermOS goes.");

			auto gb = [] (uint64_t bytes) { return (unsigned)((bytes + (512ull << 20)) >> 30); };
			Where const *w = _where_count > 0 ? &_where[_where_sel] : nullptr;
			bool const erase = !w || w->kind == Where::ERASE;

			/* target disk */
			int const dx = _w / 2 - 280;
			_text(s, dx, 250, 13.5f, _muted(), "Target disk");
			_fill_rrect(dx, 272, 560, 64, 12, 24, 34, 48);
			_stroke_rrect(dx, 272, 560, 64, 12, _accent_r, _accent_g, _accent_b);
			if (_disk_count > 0) {
				Disk const &d = _disks[_disk_sel];
				_button(s, dx + 12, 286, 44, 36, "<", false);
				_button(s, dx + 504, 286, 44, 36, ">", false);
				Genode::String<128> const line(d.nvme ? "NVMe  " : "SATA  ", d.model, "  -  ", gb(d.bytes()), " GB");
				_clip_text(s, dx + 70, 282, 14.0f, 420, _white(), line.string());
				if (d.block_size != 512) {
					Genode::String<64> const sub("Disk ", _disk_sel + 1, " of ", _disk_count, "   (unsupported sector size)");
					_text(s, dx + 70, 308, 12.5f, _solar(), sub.string());
				} else if (d.existing_known && d.existing.count > 0) {
					Genode::String<160> const sub("Disk ", _disk_sel + 1, " of ", _disk_count, "  -  holds ",
					                              d.existing.count, d.existing.count == 1 ? " partition" : " partitions",
					                              d.existing.names[0] ? ": " : "", (char const *)d.existing.names);
					_clip_text(s, dx + 70, 308, 12.5f, 420, erase ? _solar() : _muted(), sub.string());
				} else {
					Genode::String<64> const sub("Disk ", _disk_sel + 1, " of ", _disk_count,
					                             d.existing_known ? "  -  empty" : "");
					_text(s, dx + 70, 308, 12.5f, _muted(), sub.string());
				}
			} else {
				_text(s, dx + 24, 293, 15.0f, _solar(), "No disk found. Attach a SATA or NVMe disk.");
			}

			/* where on the disk */
			_text(s, dx, 348, 13.5f, _muted(), "Install to");
			_fill_rrect(dx, 368, 560, 56, 12, 24, 34, 48);
			_stroke_rrect(dx, 368, 560, 56, 12, _accent_r, _accent_g, _accent_b);
			if (w) {
				if (_where_count > 1) {
					_button(s, dx + 12, 378, 44, 36, "<", false);
					_button(s, dx + 504, 378, 44, 36, ">", false);
				}
				Genode::String<128> line;
				Genode::String<96>  sub;
				/* a HermOS that stays on the disk has its own boot partition, and the firmware takes the first (N97) */
				bool old_copies = false;
				if (_disk_sel < _disk_count) {
					auto const &d = _disks[_disk_sel];
					unsigned n = 0;
					for (unsigned i = 0; i < d.layout.part_count; ++i)
						if (!Genode::strcmp(d.layout.parts[i].name, "GENODE")) ++n;
					old_copies = n > 1 || (n && w->kind != Where::UPDATE);
				}
				if (w->kind == Where::UPDATE) {
					line = Genode::String<128>("Update HermOS  -  keep your files");
					sub  = w->blocked
					     ? Genode::String<96>(old_copies ? "Not possible with an old HermOS: \"<\" leads to the whole disk"
					                                     : "Its system partition is too small for this version: install once more")
					     : Genode::String<96>("Only HermOS's boot and system partitions are rewritten");
				} else if (w->kind == Where::FREE) {
					line = Genode::String<128>("Free space  -  ", gb(w->bytes()), " GB");
					sub  = Genode::String<96>(old_copies ? "The older HermOS on this disk may start instead of this one" : "No partition on this disk is changed");
				} else if (w->kind == Where::REPLACE) {
					line = Genode::String<128>("Replace partition ", w->entry, "  ", (char const *)w->name, "  -  ", gb(w->bytes()), " GB");
					sub  = Genode::String<96>(old_copies ? "Only this one is erased: the older HermOS may start instead" : "Only this partition is erased");
				} else {
					line = Genode::String<128>("Whole disk");
					sub  = Genode::String<96>("Everything on this disk is erased");
				}
				_clip_text(s, dx + 70, 376, 14.0f, 420, _white(), line.string());
				_clip_text(s, dx + 70, 400, 12.5f, 420, erase || w->kind == Where::REPLACE || w->blocked ? _solar() : _muted(), sub.string());
			}
			if (!_payload_ok())
				_text(s, dx, 700, 13.5f, _solar(),
				      "This image carries no installer payload; it can only run live.");

			/* HermOS data partition size (limit comes from the chosen place) */
			_text(s, dx, 436, 13.5f, _muted(), "HermOS data partition");
			_fill_rrect(dx, 456, 560, 52, 12, 24, 34, 48);
			_stroke_rrect(dx, 456, 560, 52, 12, _accent_r, _accent_g, _accent_b);
			_stepper_btn(s, _w / 2 - 240, 464, 44, 36, false);
			bool const upd = w && w->kind == Where::UPDATE;
			Genode::String<48> alloc = upd ? Genode::String<48>("stays as it is (your files)")
			                               : Genode::String<48>((unsigned)_alloc_gb, " GB  (max ", (unsigned)_max_gb, ")");
			_text(s, _icx(15.0f, alloc.string()), 474, 15.0f, _white(), alloc.string());
			_stepper_btn(s, _w / 2 + 196, 464, 44, 36, true);

			/* keyboard layout: works at once, and is written to the new system */
			_text(s, dx, 520, 13.5f, _muted(), "Keyboard");
			_fill_rrect(dx, 540, 560, 44, 12, 24, 34, 48);
			_stroke_rrect(dx, 540, 560, 44, 12, _accent_r, _accent_g, _accent_b);
			_button(s, dx + 12, 544, 44, 36, "<", false);
			_button(s, dx + 504, 544, 44, 36, ">", false);
			_text(s, _icx(15.0f, Keyboard::layouts[_kbd].title), 552, 15.0f, _white(), Keyboard::layouts[_kbd].title);

			/* this computer, from the hardware cell's report (only when the build runs it) */
			_sync_hardware();
			if (_sstate.hw_known) {
				Genode::String<120> const hwl("This computer: ", (char const *)_sstate.hw_summary, "  (System > Hardware)");
				_clip_text(s, dx, 596, 12.5f, 560, _muted(), hwl.string());
			}

			/* the plan, in one or two plain lines */
			if (w && _disk_count > 0) {
				Disk const &d = _disks[_disk_sel];
				bool win = false;
				for (unsigned i = 0; i < d.layout.part_count; ++i)
					if (d.layout.parts[i].msr || d.layout.parts[i].windows_basic) win = true;   /* HermOS has a boot partition too */
				Genode::String<160> const plan(w->kind == Where::UPDATE
					? Genode::String<160>("Plan: write this HermOS version over the installed one. Your files and the partition table stay.")
					: Genode::String<160>(erase
						? "Plan: new partition table; HermOS boot, system and update area (3 GB each) and a "
						: "Plan: HermOS boot, system and update area (3 GB each) and a ",
						(unsigned)_alloc_gb, " GB data partition", erase ? "." : ", added to the partition table."));
				_clip_text(s, dx, 618, 12.5f, 560, _white(), plan.string());
				if (!erase && win && w->kind != Where::UPDATE)
					_clip_text(s, dx, 636, 12.5f, 560, _muted(),
					           "Windows stays the computer's default. Start HermOS from its boot partition in the boot menu.");
			}

			/* confirmation checkbox: names exactly what will be written */
			_fill_rrect(dx, 662, 18, 18, 4, 40, 48, 60);
			_stroke_rrect(dx, 662, 18, 18, 4, _accent_r, _accent_g, _accent_b);
			if (_installer_confirm) _glyph_check(dx + 9, 671);
			Genode::String<120> const confirm(
				!w || w->kind == Where::ERASE ? "I understand this will erase the whole selected disk"
				: w->kind == Where::UPDATE    ? "I understand the installed HermOS system will be replaced"
				: w->kind == Where::FREE      ? "I understand HermOS will be written into the free space"
				: "I understand this will erase the selected partition");
			_text(s, dx + 26, 664, 13.5f, _white(), confirm.string());

			_installer_nav(s, true, "Install HermOS", _installer_confirm && _install_ready());
			break;
		}
		case 1: {
			_text(s, _icx(26.0f, "Installing HermOS"), 180, 26.0f, _white(), "Installing HermOS");
			Genode::String<128> const where("Writing to ", _disk_count > 0 ? _disks[_disk_sel].model.string() : "disk",
			                                ". Do not remove the disk or power off.");
			_text(s, _icx(13.0f, where.string()), 226, 14.5f, _muted(), where.string());
			char const *steps[4] = { "Preparing the disk...", "Copying the system...",
			                         "Creating the data partition...", "Writing the partition table and verifying..." };
			int done = 0;
			if (_job.constructed()) {
				using Installer::Phase;
				switch (_job->phase()) {
				case Phase::BOOT:   done = 1; break;
				case Phase::DATA:   done = 2; break;
				case Phase::GPT: case Phase::VERIFY: done = 3; break;
				case Phase::DONE:   done = 4; break;
				default: break;
				}
			}
			int iy = 300;
			for (int i = 0; i < 4; ++i) {
				bool const chk = i < done;
				_disc(_w / 2 - 250, iy + 6, 6, chk ? 60 : 52, chk ? 200 : 70, chk ? 90 : 90);
				if (chk) _glyph_check(_w / 2 - 250, iy + 6);
				_text(s, _w / 2 - 230, iy, 13.0f, chk ? _white() : _muted(), steps[i]);
				iy += 52;
			}
			_progress(_w / 2 - 150, 560, 300, 10, (int)_install_pct);
			Genode::String<8> pct { (int)_install_pct, "%" };
			_text(s, _w / 2 - 150, 582, 13.5f, _muted(), pct.string());
			break;
		}
		case 2: {
			_draw_icon("logo", _w / 2, 320);
			_text(s, _icx(26.0f, "HermOS installation complete"), 400, 26.0f, _white(), "HermOS installation complete");
			_text(s, _icx(14.0f, "Installed and verified. Remove the installer media, then reboot."), 444, 15.0f, _muted(),
			      "Installed and verified. Remove the installer media, then reboot.");
			if (_where_count > 0 && (_where[_where_sel].kind == Where::FREE || _where[_where_sel].kind == Where::REPLACE)) {
				/* HermOS cannot add itself to the firmware's boot list (no EFI variable access) */
				char const *l1 = "The other systems on this disk were kept. If the computer starts another system,";
				char const *l2 = "open its boot menu (often F7, F11 or F12) and choose HermOS's boot partition.";
				_text(s, _icx(13.0f, l1), 480, 14.0f, _muted(), l1);
				_text(s, _icx(13.0f, l2), 502, 14.0f, _muted(), l2);
			}
			_button(s, _w / 2 - 360, _iby(), 150, 36, "Explore HermOS", false);
			_button(s, _w / 2 + 240, _iby(), 150, 36, "Reboot Now", true);
			break;
		}
		case 3: {
			_text(s, _icx(26.0f, "Installation failed"), 220, 26.0f, _white(), "Installation failed");
			_text(s, _icx(14.0f, _inst_error.string()), 290, 15.0f, _solar(), _inst_error.string());
			{
				bool const along = _where_count > 0 && _where[_where_sel].kind != Where::ERASE
				                && _where[_where_sel].kind != Where::UPDATE;
				char const *t = along
					? "The partition table was not changed unless the final step ran. No other partition was written."
					: "The disk was not left in a usable state. Nothing else was changed.";
				_text(s, _icx(13.0f, t), 340, 14.5f, _muted(), t);
			}
			_button(s, _w / 2 - 75, _iby(), 150, 36, "Close", true);
			break;
		}
		}
	}

	void _render_server(Surface<Pixel> &s)
	{
		/* dark server backdrop */
		for (int y = 0; y < _h; ++y)
			for (int x = 0; x < _w; ++x)
				_set(x, y, 8, 10, 14);

		/* header band */
		_glass(0, 0, _w, 72, 10, 12, 18, 240);
		_h_line(0, 72, _w, _accent_r, _accent_g, _accent_b);
		_draw_emblem(40, 36, 40);
		_text(s, 92, 24, 16.0f, _white(), "HermOS Server");

		/* version chip (top-right) */
		_fill_rrect(_w - 190, 20, 170, 34, 9, 22, 32, 46);
		_stroke_rrect(_w - 190, 20, 170, 34, 9, _accent_r, _accent_g, _accent_b);
		_text(s, _w - 176, 28, 14.5f, _white(), "HermOS V0.24");

		/* system status panel */
		int const px = 60, py = 110, pw = _w - 120;
		_fill_rrect_glass(px, py, pw, 150, 12, 13, 18, 30, 205);
		_stroke_rrect(px, py, pw, 150, 12, _inactive_r, _inactive_g, _inactive_b);
		_text(s, px + 24, py + 22, 15.0f, _white(), "SYSTEM STATUS");
		_text(s, px + 24, py + 54, 15.0f, _white(), "Status:    RUNNING");
		_text(s, px + 24, py + 78, 15.0f, _white(), "Edition:   Server");
		_text(s, px + 24, py + 102, 15.0f, _white(), "Kernel:    NOVA / Genode 26.11");
		_text(s, px + 24, py + 126, 15.0f, _white(), "Director:  Hermes agent (active)");

		/* services panel */
		int const sy = py + 150 + 20;
		_fill_rrect_glass(px, sy, pw, 260, 12, 13, 18, 30, 205);
		_stroke_rrect(px, sy, pw, 260, 12, _inactive_r, _inactive_g, _inactive_b);
		_text(s, px + 24, sy + 24, 15.0f, _white(), "SERVICES");

		struct Svc { char const *name; char const *port; char const *state; bool up; };
		Svc svcs[4] = {
			{ "hermes-httpd",    ":80",   "running",  true  },
			{ "reverse-proxy",   ":443",  "running",  true  },
			{ "hermes-director", ":9000", "running",  true  },
			{ "metrics",         ":9100", "stopped",  false },
		};
		for (int i = 0; i < 4; ++i) {
			int const ry = sy + 60 + i * 46;
			_disc(px + 28, ry + 10, 7, svcs[i].up ? 80 : 70, svcs[i].up ? 200 : 80, svcs[i].up ? 100 : 85);
			_text(s, px + 48, ry, 15.0f, _white(), svcs[i].name);
			_text(s, px + pw - 110, ry, 15.0f, _muted(), svcs[i].port);
			_text(s, px + pw - 300, ry, 13.0f, svcs[i].up ? _white() : _muted(), svcs[i].state);
		}

		/* footer */
		_glass(12, _h - 40, _w - 24, 28, 19, 29, 42, 230);
		_text(s, 24, _h - 32, 13.5f, _muted(), "HermOS Server — minimal GUI");
	}

	void _render()
		{
			_pointer_moved = false;
			if (_scene_ready && !_server_mode) { _render_scene(); return; }
			_clean_valid = false;

			_blit_wallpaper();

			Surface<Pixel> surface(_px, Area(unsigned(_w), unsigned(_h)));

			if (_server_mode) { _render_server(surface); return; }

			/* ---- left dock: always drawn (behind the installer Cell) ---- */
			{
				int const dock_w = 80;
				int const dock_x = 20, dock_y = 250;
				for (int i = 0; i < _registry_count; ++i) {
					int const ty = dock_y + i * (dock_w + 12);
					_fill_rrect(dock_x, ty, dock_w, dock_w, dock_w / 4, _dock_r, _dock_g, _dock_b);
					_stroke_rrect(dock_x, ty, dock_w, dock_w, dock_w / 4, _inactive_r, _inactive_g, _inactive_b);
					_draw_icon_png(_registry[i].icon_data, _registry[i].icon_size, dock_x + dock_w / 2, ty + dock_w / 2);
				}
				/* "Install HermOS" launcher — always present, below the registry apps */
				int const inst_ty = dock_y + _registry_count * (dock_w + 12);
				_fill_rrect(dock_x, inst_ty, dock_w, dock_w, dock_w / 4, _accent_r, _accent_g, _accent_b);
				_stroke_rrect(dock_x, inst_ty, dock_w, dock_w, dock_w / 4, 255, 170, 60);
				_glyph_install(dock_x + dock_w / 2, inst_ty + dock_w / 2);
				_text(surface, dock_x + dock_w / 2 - _font.text_width(13.0f * 1.2f, "Install") / 2,
				      inst_ty + dock_w + 6, 13.0f, _muted(), "Install");
			}

			/* the installer wizard is drawn near the end of _render, on top of the Cells */

			/* ---- header: logo + wordmark ---- */
			_draw_emblem(26, 22, 32);
			_draw_text(surface, 62, 20, _white(), "HermOS");
			_draw_text(surface, 62, 40, _muted(), "A MORE HUMAN COMPUTER");

			/* ---- greeting (disabled: was rendering a white block / duplicating) ---- */

			/* ---- search bar (pill, centred 50% x 8%) ---- */
			/* glow removed — it read as a second search bar */
			_fill_rrect_glass(_bar_x(), _bar_y(), _bar_w(), _bar_h(), _bar_h() / 2, 22, 32, 44, 210);
			_stroke_rrect(_bar_x(), _bar_y(), _bar_w(), _bar_h(), _bar_h() / 2, _accent_r, _accent_g, _accent_b);
			_draw_icon("search", _bar_x() + _bar_h() / 2 + 6, _bar_cy());
			_text(surface, _bar_x() + _bar_h(), _bar_y() + _bar_h() / 2 - 8,
			      16.0f, _prompt_len ? _white() : _muted(),
			      _prompt_len ? _prompt : "Ask or describe what you want...");
			_glyph_chev(_bar_x() + _bar_w() - _bar_h() / 2, _bar_cy());

			/* ---- right panel: Agents & Workers (from the theme_state report) ---- */
			int const sb_w = _sb_w, sb_h = _sb_h, sb_y = _sb_y;
			int const sb_x = _sb_x;   /* always visible, matching the concept */

			_fill_rrect_glass(sb_x, sb_y, sb_w, sb_h, 14, _sidebar_r, _sidebar_g, _sidebar_b, 205);
			_stroke_rrect(sb_x, sb_y, sb_w, sb_h, 14, _inactive_r, _inactive_g, _inactive_b);

			/* sidebar content drawn by _draw_sidebar_content() over the composited panel */
			/* ---- status bar (taskbar, docked at the BOTTOM as in the mockup) ---- */
			int const tb_y = 994;
			_glass(12, tb_y, _w - 24, 26, 19, 29, 42, 230);
			_draw_emblem(26, tb_y + 13, 22);
			_draw_text(surface, 46, tb_y + 6, _white(), "HermOS");
			/* volume / wifi / battery glyphs (centre, as in the mockup) */
			_disc(470, tb_y + 13, 4, 160, 180, 205); _ring(470, tb_y + 13, 7, 160, 180, 205);
			_disc(512, tb_y + 13, 3, 160, 180, 205); _disc(512, tb_y + 13 - 8, 3, 160, 180, 205);
			_disc(512, tb_y + 13 + 8, 3, 160, 180, 205);
			_ring(554, tb_y + 13, 6, 160, 180, 205);
			_draw_text(surface, _w - 210, tb_y + 6, _muted(), _clock());

			/* ---- hideable bottom panel (dock layer: drawn BELOW the Cells) ---- */
			{
				int const target = _bottom_panel_visible ? (_h - _panel_h) : _h;
				if (_panel_y < target)      _panel_y = min(_panel_y + 20, target);
				else if (_panel_y > target) _panel_y = max(_panel_y - 20, target);
				if (_panel_y < _h) _panel(surface, _panel_y);
			}

			/* ---- six floating Cells, drawn in z-order (bottom -> top) ---- */
			{
				char const *titles[6] = { "Welcome to HermOS", "System", "Files",
				                          "", "",
				                          "Software & Updates" };

				/* Step 5b: the sidebar panel sits BEHIND the cells */
				_blit_sidebar();
				_draw_sidebar_content(surface);

				for (int oi = 0; oi < NUM_CELLS; ++oi) {
					int const i = _draw_order[oi];
					int const wx = _win_x(i), wy = _win_y(i);
					Cell_session *hosted = _gui_root.cells().at(i);
					char const *title = hosted ? _short_label(hosted->label().string())
					                           : titles[i];
					/* the chamfer: the percentage of min(w, h), live per frame */
					int const chamfer_px = _chamfer[i] * _min2(_cell_w(i), _cell_h(i)) / 100;
					_win(surface, wx, wy, _cell_w(i), _cell_h(i), chamfer_px,
					     title, _cell_state[i]);
					if (hosted) {
						/* composite the app's framebuffer into the Cell */
						_blit_cell(i, hosted);
					} else {
						switch (i) {
						case 0: _win_welcome(surface, wx, wy, _cell_w(i), _cell_h(i)); break;
						case 1: _win_system(surface, wx, wy, _cell_w(i), _cell_h(i));  break;
						}
					}
				}
			}

			/* control icons: inside the focused Cell's edges, vertically centred */
			if (_gui_root.cells().focused()) {
				int const idx = _gui_root.cells().focused_index();
				int const cy  = _focus_cy();
				int const x   = _win_x(idx);
				int const w   = _cell_w(idx);

				/* LEFT: mic (voice) + pause (suspend) */
				_icon_pin(x + 16, cy - 18, true);
				_icon_pin(x + 16, cy + 18, false);

				/* RIGHT: minimize + maximize + close */
				_disc(x + w - 16, cy - 36, 8, 52, 70, 90);  _glyph_min(x + w - 16, cy - 36);
				_disc(x + w - 16, cy,      8, 52, 70, 90);  _glyph_resize(x + w - 16, cy);
				_disc(x + w - 16, cy + 36, 8, 214, 74, 74); _glyph_close(x + w - 16, cy + 36);
			}

			if (_paused && _gui_root.cells().focused())
				_draw_text(surface, _win_x(_gui_root.cells().focused_index()) + 62,
				           _focus_cy() - 6, _solar(), "PAUSED");

			/* installer wizard: drawn last, on top of the Cells */
			if (_installer_mode) draw_installer(surface);

			/* AI reply drop-down (on top of the cells, under the cursor) */
			_draw_ai_response(surface);

			/* live pointer, on top */
			_cursor();

			_fb.refresh(Rect(Point(0, 0), _fb.mode().area));
		}

		/* golden-compass emblem, keyed out of its dark background by luminance */
		void _draw_emblem(int cx, int cy, int size)
		{
			unsigned char const *const data =
				reinterpret_cast<unsigned char const *>(_binary_emblem_rgba_start);

			int const x = cx - size / 2, y = cy - size / 2;
			for (int py = 0; py < size; ++py)
				for (int px = 0; px < size; ++px) {
					int const sx = px * 80 / size;
					int const sy = py * 80 / size;
					unsigned const at = unsigned((sy * 80 + sx) * 4);

					unsigned const lum = (unsigned(data[at]) * 77
					                    + unsigned(data[at + 1]) * 150
					                    + unsigned(data[at + 2]) * 29) >> 8;
					unsigned const a = (unsigned(data[at + 3]) * lum) / 255;
					if (a < 8) continue;

					Pixel const dst = _px[(y + py) * _w + (x + px)];
					unsigned const r = (unsigned(data[at]) * a + unsigned(dst.r()) * (255 - a)) / 255;
					unsigned const g = (unsigned(data[at + 1]) * a + unsigned(dst.g()) * (255 - a)) / 255;
					unsigned const b = (unsigned(data[at + 2]) * a + unsigned(dst.b()) * (255 - a)) / 255;
					_set(x + px, y + py, uint8_t(r), uint8_t(g), uint8_t(b));
				}
		}

		/* ---- input handling (Phase 1b) ---- */

		bool _hit(int x, int y, int cx, int cy, int r)
		{ return x >= cx - r && x <= cx + r && y >= cy - r && y <= cy + r; }

		/* ---- floating window manager: z-order, hit-test, drag/resize ---- */

		/* a Cell slot that can be shown again: Welcome and System always, a slot with a running
		 * app, or a mock-up Cell when the preview is on (same rule as the taskbar restore) */
		bool _restorable(int i)
		{
			return i < 2 || _preview || _app_kind[i] != APP_NONE || _gui_root.cells().at(i);
		}

		/* Meta+D: with any Cell open, hide all open Cells and remember them; with none open,
		 * show the remembered Cells again (only those that still have something to show) */
		bool _desk_saved[NUM_CELLS] { };

		void _toggle_show_desktop()
		{
			bool any_open = false;
			for (int i = 0; i < NUM_CELLS; ++i) if (_win_open[i]) any_open = true;

			if (any_open) {
				for (int i = 0; i < NUM_CELLS; ++i) { _desk_saved[i] = _win_open[i]; if (_win_open[i]) _win_min[i] = true; _win_open[i] = false; }
				log("HermOS: all Cells hidden (Meta+D)");
				return;
			}
			for (int i = 0; i < NUM_CELLS; ++i) {
				if (_desk_saved[i] && _restorable(i)) _win_open[i] = true;
				_desk_saved[i] = false;
			}
			log("HermOS: Cells shown again (Meta+D)");
		}

		/* rail tile "System": show the System Cell (slot 1) unless an app took that slot */
		void _open_sys_page(int page)
		{
			_wifi_edit = false; _key_edit = false; _wish_edit = false; _power_asked = 0;
			_show_system_cell();
			_sstate.sys_page = page; _fill_sys_page(); _dirty = true;
			if (page == 10 && _win_open[1]) {
				Scene::Rect const r = Scene::system_row_rect({ float(_win_x(1)), float(_win_y(1)), float(_cell_w(1)), float(_cell_h(1)) }, 0);
				log("HermOS: Settings open, first row at ", int(r.x), ",", int(r.y), " height ", int(r.h * 10), "/10");
			}
		}

		void _show_system_cell()
		{
			if (_app_kind[1] != APP_NONE || _gui_root.cells().at(1)) {
				log("HermOS: System Cell slot is held by an app; not shown");
				return;
			}
			_win_open[1] = true;
			_bring_to_front(1);
		}

		/* rail tile "Files": bring a running Files app forward, or start one */
		void _show_files()
		{
			for (int i = 0; i < MAX_APPS; ++i)
				if (_app_kind[i] == APP_FILES) { _win_open[i] = true; _bring_to_front(i); return; }
			_launch_app(APP_FILES);
		}

		void _bring_to_front(int cell)
		{
			int pos = -1;
			for (int j = 0; j < NUM_CELLS; ++j)
				if (_draw_order[j] == cell) { pos = j; break; }
			if (pos < 0) return;
			for (int j = pos; j < NUM_CELLS - 1; ++j)
				_draw_order[j] = _draw_order[j + 1];
			_draw_order[NUM_CELLS - 1] = cell;
		}

		/* the open Cell in front, and the one that is seen at a place of the screen; -1: none */
		int _front_cell() const
		{
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) if (_win_open[_draw_order[oi]]) return _draw_order[oi];
			return -1;
		}
		int _top_cell(int x, int y) const
		{
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) { int const i = _draw_order[oi]; if (_win_open[i] && _in_cell(i, x, y)) return i; }
			return -1;
		}

		/*
		 * A key or a Wi-Fi password is typed into the System window only while that is in front. Before,
		 * an open field kept the keyboard: Notes got no letter, they all went into the key (N97, V11.21).
		 */
		bool _typing_in_system() const { return _front_cell() == 1 && !_bar_focused; }

		bool _in_cell(int cell, int x, int y) const
		{
			Cell_geom const &g = _geom[cell];
			return is_inside_octagon(x, y, g.x, g.y, g.w, g.h, int(Scene::win_corner(float(g.w), float(g.h))))
			    || _ctrl_at(cell, x, y) >= 0;      /* the buttons on the corners stick out a little */
		}

		/* a program can be put on hold and stopped; System, Welcome and the installer cannot */
		bool _cell_is_app(int i) const { return i < MAX_APPS && _app_kind[i] != APP_NONE; }

		Scene::Ctrls _ctrls(int i) const
		{
			bool const hosted = _app_kind[i] != APP_NONE || const_cast<Main *>(this)->_gui_root.cells().at(i) != nullptr;
			return Scene::window_ctrls({ float(_win_x(i)), float(_win_y(i)), float(_cell_w(i)), float(_cell_h(i)) }, hosted, _cell_is_app(i));
		}

		/* the button of Cell i at this point, -1 = none */
		int _ctrl_at(int i, int x, int y) const
		{
			Scene::Ctrls const c = _ctrls(i);
			for (int k = 0; k < Scene::CTRL_COUNT; ++k) {
				float const dx = float(x) - c.x[k], dy = float(y) - c.y[k], r = c.r + 2.0f;
				if (c.has[k] && dx * dx + dy * dy <= r * r) return k;
			}
			return -1;
		}

		/* which border edge(s) the point is within 10px of (bitmask) */
		int _edge_at(int cell, int x, int y) const
		{
			Cell_geom const &g = _geom[cell];
			int edge = 0;
			if (x <  g.x + 10)       edge |= 1;   /* left   */
			if (x >= g.x + g.w - 10) edge |= 2;   /* right  */
			if (y <  g.y + 10)       edge |= 4;   /* top    */
			if (y >= g.y + g.h - 10) edge |= 8;   /* bottom */
			return edge;
		}

		/* apply a drag/resize on mouse motion */
		void _drag_to(int nx, int ny)
		{
			if (_drag_mode == DRAG_MOVE && _drag_cell >= 0) {
				Cell_geom &g = _geom[_drag_cell];
				g.x = nx - _drag_off_x;
				g.y = ny - _drag_off_y;
				_dirty = true;
			} else if (_drag_mode == DRAG_RESIZE && _drag_cell >= 0) {
				Cell_geom &g = _geom[_drag_cell];
				int const dx = nx - _drag_sx;
				int const dy = ny - _drag_sy;
				if (_drag_edge & 1) { g.x = _drag_orig.x + dx; g.w = _drag_orig.w - dx; }
				if (_drag_edge & 2) { g.w = _drag_orig.w + dx; }
				if (_drag_edge & 4) { g.y = _drag_orig.y + dy; g.h = _drag_orig.h - dy; }
				if (_drag_edge & 8) { g.h = _drag_orig.h + dy; }

				/* Step 1: the KDE resize clamps (clientArea() concept).
				 * Hard floor: no microscopic Cells (150x100 px).
				 * Hard ceiling: never overlap the agents_sidebar (right edge)
				 * or the bottom dock (bottom edge). */
				constexpr int MIN_W = 150;
				constexpr int MIN_H = 100;
				int max_w = (int)_fb.mode().area.w - _sb_w_live() - g.x;
				int max_h = (int)_fb.mode().area.h - _dock_y_offset - g.y;
				/* keep the clamp bounds ordered even when the drag pushes the
				 * cell past the sidebar/dock guard */
				if (max_w < MIN_W) max_w = MIN_W;
				if (max_h < MIN_H) max_h = MIN_H;
				g.w = g.w < MIN_W ? MIN_W : (g.w > max_w ? max_w : g.w);
				g.h = g.h < MIN_H ? MIN_H : (g.h > max_h ? max_h : g.h);
				_dirty = true;
			}
		}

		/* end any active drag/resize */
		void _drag_end()
		{
			/* Step 3: the quick-tile snap. When a drag ends with the Cell
			 * within the 20px of the absolute screen edge, snap it to the
			 * normalized slot published by the theme engine. */
			if (_drag_mode == DRAG_MOVE && _drag_cell >= 0) {
				Cell_geom &g = _geom[_drag_cell];
				Cell_geom const wa = _work_area();            /* the edges are the work area's, not the screen's */

				char const *match = nullptr;
				if (g.x <= wa.x + 20)                match = "left";
				if (g.x + g.w >= wa.x + wa.w - 20)   match = "right";

				if (match) {
					for (int i = 0; i < _snap_count; ++i) {
						Snap_def const &s = _snaps[i];
						if (!s.valid || Genode::strcmp(s.id, match) != 0)
							continue;
						g.x = wa.x + s.x_pct * wa.w / 100;
						g.y = wa.y;
						g.w = s.w_pct * wa.w / 100;
						g.h = wa.h;
						log("HermOS: cell ", _drag_cell, " snapped to \"",
						    match, "\" (normalized slot)");
						break;
					}
				}
			}

			if (_drag_mode != DRAG_NONE)
				log("HermOS: drag ended (mode ", _drag_mode, ")");
			_drag_mode = DRAG_NONE;
			_drag_cell = -1;
			_drag_edge = 0;
		}

		void _click_cells(int x, int y)
		{
			/* hit-test cells top-down (reverse z-order): focus / move / resize */
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) {
				int const i = _draw_order[oi];
				if (!_win_open[i] || !_in_cell(i, x, y)) continue;

				_bring_to_front(i);
				_gui_root.cells().focus(i);

				/* Step 2: the focused slot becomes ACTIVE (unless paused);
				 * the previously-active slot falls back to INACTIVE */
				if (_cell_state[i] != CELL_PAUSED) {
					for (int j = 0; j < NUM_CELLS; ++j)
						if (j != i && _cell_state[j] == CELL_ACTIVE)
							_cell_state[j] = CELL_INACTIVE;
					_cell_state[i] = CELL_ACTIVE;
				}

				int const edge = _edge_at(i, x, y);
				if (edge != 0) {
					/* edge/corner -> resize */
					_drag_mode = DRAG_RESIZE;
					_drag_cell = i;
					_drag_edge = edge;
					_drag_sx = x;
					_drag_sy = y;
					_drag_orig = _geom[i];
					log("HermOS: resizing cell ", i, " (edge ", edge, ")");
				} else if (y < _geom[i].y + 30) {
					/* title bar -> drag move */
					_drag_mode = DRAG_MOVE;
					_drag_cell = i;
					_drag_off_x = x - _geom[i].x;
					_drag_off_y = y - _geom[i].y;
					log("HermOS: dragging cell ", i);
				} else {
					log("HermOS cell ", i, " focused (body)");
				}
				_dirty = true;
				return;
			}
		
		}

		/* true: the click was for the desktop itself, no program gets it */
		bool _click(int x, int y)
		{
			if (_installer_mode) { _installer_click(x, y); return true; }
			if (_scene_ready) {
				if (_greet_click(x, y)) return true;
				if (_web_click(x, y) || _ai_click(x, y) || _scene_click(x, y)) return true;
				_click_cells(x, y);
				return _drag_mode != DRAG_NONE;
			}
			_click_legacy(x, y);
			return false;
		}

		void _click_legacy(int x, int y)
		{
			if (_installer_mode) { _installer_click(x, y); return; }

			/* left dock: launcher buttons (populated from the registry) */
			if (x >= 12 && x < 56 && y >= 190) {
				int const iy = (y - 190) / 66;
				if (iy >= 0 && iy < _registry_count && (y - 190) % 66 < 44) {
					log("HermOS dock: launching '", _registry[iy].name, "'");
					_launch_app(_registry[iy].kind);
					return;
				}
			}

			/* "Install HermOS" launcher: launch the 9-step installer */
			int const dock_w = 80, dock_x = 20, dock_y = 250;
			if (x >= dock_x && x < dock_x + dock_w && y >= dock_y) {
				int const iy = (y - dock_y) / (dock_w + 12);
				if (iy == _registry_count && (y - dock_y) % (dock_w + 12) < dock_w) {
					_installer_mode = true;
					_installer_step = 0;
					log("HermOS: launching installer");
					_dirty = true;
					return;
				}
			}

			/* command bar: focus for typing */
			if (x >= _bar_x() && x < _bar_x() + _bar_w() && y >= _bar_y() && y < _bar_y() + _bar_h()) {
				_bar_focused = true;
				log("HermOS command bar focused");
				_dirty = true;
				return;
			}

			/* control icons pinned OUTSIDE the focused Cell */
			if (_gui_root.cells().focused()) {
				int const idx = _gui_root.cells().focused_index();
				int const cy  = _focus_cy();
				int const lx  = _ctrl_lx(), rx = _ctrl_rx();

				if (_hit(x, y, lx, cy - 18, 11)) {   /* mic */
					log("HermOS voice command: listening");
					_dirty = true; return;
				}
				if (_hit(x, y, lx, cy + 18, 11)) {   /* pause */
					/* Step 2: toggle the slot's CellState (PAUSED <-> its
					 * active/inactive baseline) and trigger a redraw */
					Cell_state &st = _cell_state[idx];
					st = (st == CELL_PAUSED)
					   ? (idx == _focus_idx() ? CELL_ACTIVE : CELL_INACTIVE)
					   : CELL_PAUSED;
					_paused = (st == CELL_PAUSED);   /* legacy guards in sync */
					log(st == CELL_PAUSED ? "HermOS cell SUSPENDED (CPU/RAM released, state kept)"
					                      : "HermOS cell RESUMED");
					_dirty = true; return;
				}
				if (_hit(x, y, rx, cy - 36, 11)) {   /* minimize */
					_win_open[idx] = false;
					log("HermOS cell ", idx, " minimized");
					_dirty = true; return;
				}
				if (_hit(x, y, rx, cy, 11)) {        /* maximize -> the work area */
					Cell_geom &g = _geom[idx];

					/* Step 2: KDE's clientArea() concept. A maximized Cell
					 * fills ONLY the space between the left edge and the
					 * agents_sidebar, above the bottom dock — never the
					 * raw screen. The dock + sidebar are the "struts". */
					g.x = 0;
					g.y = 0;
					g.w = (int)_fb.mode().area.w - _sb_w_live();
					g.h = (int)_fb.mode().area.h - _dock_y_offset;

					log("HermOS cell ", idx, " maximized (work area)");
					_dirty = true; return;
				}
				if (_hit(x, y, rx, cy + 36, 11)) {   /* close */
					_win_open[idx] = false;
					_gui_root.close_cell(idx);
					_close_app(idx);   /* destroy the spawned app + return quota */
					log("HermOS cell ", idx, " closed: session destroyed, quota returned");
					_dirty = true; return;
				}
			}

			/* right panel slide toggle */
			if (_panel_open) {
				if (_hit(x, y, 774 + 238 - 48, 30, 10)) {
					_panel_open = false;
					log("HermOS panel: slid out");
					_dirty = true;
					return;
				}
			} else {
				if (_hit(x, y, 1016, 30, 10)) {
					_panel_open = true;
					log("HermOS panel: slid in");
					_dirty = true;
					return;
				}
			}

			/* hit-test cells top-down (reverse z-order): focus / move / resize */
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) {
				int const i = _draw_order[oi];
				if (!_in_cell(i, x, y)) continue;

				_bring_to_front(i);
				_gui_root.cells().focus(i);

				/* Step 2: the focused slot becomes ACTIVE (unless paused);
				 * the previously-active slot falls back to INACTIVE */
				if (_cell_state[i] != CELL_PAUSED) {
					for (int j = 0; j < NUM_CELLS; ++j)
						if (j != i && _cell_state[j] == CELL_ACTIVE)
							_cell_state[j] = CELL_INACTIVE;
					_cell_state[i] = CELL_ACTIVE;
				}

				int const edge = _edge_at(i, x, y);
				if (edge != 0) {
					/* edge/corner -> resize */
					_drag_mode = DRAG_RESIZE;
					_drag_cell = i;
					_drag_edge = edge;
					_drag_sx = x;
					_drag_sy = y;
					_drag_orig = _geom[i];
					log("HermOS: resizing cell ", i, " (edge ", edge, ")");
				} else if (y < _geom[i].y + 30) {
					/* title bar -> drag move */
					_drag_mode = DRAG_MOVE;
					_drag_cell = i;
					_drag_off_x = x - _geom[i].x;
					_drag_off_y = y - _geom[i].y;
					log("HermOS: dragging cell ", i);
				} else {
					log("HermOS cell ", i, " focused (body)");
				}
				_dirty = true;
				return;
			}
		}

		/* ================= immediate-mode scene glue ================= */

		static char const *_weekday_name(int y, int m, int d)
		{
			static char const *n[7] = { "Sun","Mon","Tue","Wed","Thu","Fri","Sat" };
			static int const t[12] = { 0,3,2,5,0,3,5,1,4,6,2,4 };
			if (m < 3) y -= 1;
			return n[(y + y/4 - y/100 + y/400 + t[(m - 1) % 12] + d) % 7];
		}

		static void _greet(unsigned hour)
		{
			Scene::greeting = hour < 5 ? "Good Evening" : hour < 12 ? "Good Morning" : hour < 17 ? "Good Afternoon" : "Good Evening";
		}

		char const *_scene_clock()
		{
			if (_rtc.constructed()) {
				Zone::Time const ts = _wall();
				_greet(ts.hour);     /* it stayed the greeting of the start for days */
				_sclock = Genode::String<48>(
					_weekday_name((int)ts.year, (int)ts.month, (int)ts.day), " ",
					(ts.day < 10 ? "0" : ""), ts.day, " ", _month_name(unsigned(ts.month)), " ", ts.year, " ",
					(ts.hour < 10 ? "0" : ""), ts.hour, ":", (ts.minute < 10 ? "0" : ""), ts.minute);
			} else {
				_sclock = Genode::String<48>("-- --- ---- --:--");
			}
			return _sclock.string();
		}

		/* load one PNG from /assets as straight RGBA (kept alive for the scene) */
		bool _scene_load_image(char const *path, Scene::Image &out)
		{
			void *data = nullptr; size_t size = 0;
			if (!_read_file(_vfs, path, _asset_heap, data, size)) {
				log("HermOS scene: cannot read ", path);
				_scene_missing(path); return false;
			}
			Png_rgba const img = load_png_rgba(data, size);
			if (!img.px || img.w <= 0 || img.h <= 0) {
				log("HermOS scene: cannot decode ", path, " (", size, " bytes)");
				_scene_missing(path); return false;
			}
			out = Scene::Image { img.px, img.w, img.h };
			return true;
		}

		/* remember a failed asset for the on-screen note ("Missing: wallpaper.png") */
		void _scene_missing(char const *path)
		{
			char const *name = path;
			for (char const *p = path; *p; ++p) if (*p == '/') name = p + 1;
			char *d = _sstate.diag;
			size_t n = Genode::strlen(d);
			if (n == 0) { _cpy(d, sizeof _sstate.diag, "Missing: "); n = Genode::strlen(d); }
			else if (n + 2 < sizeof _sstate.diag) { d[n++] = ','; d[n++] = ' '; d[n] = 0; }
			for (char const *c = name; *c && n + 1 < sizeof _sstate.diag; ++c) d[n++] = *c;
			d[n] = 0;
		}

		bool _scene_load_font(char const *path, Scene::Font &out)
		{
			void *data = nullptr; size_t size = 0;
			if (!_read_file(_vfs, path, _asset_heap, data, size)) return false;
			return out.load(data);
		}

		void _init_scene()
		{
			/* only the fonts are essential: a picture that fails to load is left blank and
			 * named on screen. V10.3 on the N97 fell back to the old renderer (mock-up panels,
			 * built-in screenshot wallpaper, full redraw on every mouse move) */
			bool ok = true;
			auto font = [&] (char const *p, Scene::Font &f) {
				if (_scene_load_font(p, f)) return true;
				log("HermOS scene: cannot load font ", p); _scene_missing(p); return false; };
			ok &= font("/assets/Inter-Regular.ttf",  _sfonts.reg);
			ok &= font("/assets/Inter-Medium.ttf",   _sfonts.med);
			ok &= font("/assets/Inter-SemiBold.ttf", _sfonts.semi);
			(void)_scene_load_image("/assets/wallpaper.png",   _sassets.wall);
			(void)_scene_load_image("/assets/compass.png",     _sassets.compass);
			(void)_scene_load_image("/assets/app_icons.png",   _sassets.app_icons);
			try {
				_scene_px = (uint32_t *)_asset_heap.alloc(size_t(_w) * size_t(_h) * 4);
				_back_px  = (Pixel *)_asset_heap.alloc(size_t(_w) * size_t(_h) * 4);
			} catch (...) {
				log("HermOS scene: no RAM for the ", _w, "x", _h, " frame buffers");
				_scene_px = nullptr;
			}
			/* V10.1: the scaled wallpaper is computed once and copied afterwards (about half the
			 * cost of a full scene frame at 1080p) */
			try {
				_sassets.wall_cache = (uint32_t *)_asset_heap.alloc(size_t(_w) * size_t(_h) * 4);
				_sassets.wall_cap   = size_t(_w) * size_t(_h);
			} catch (...) { _sassets.wall_cache = nullptr; _sassets.wall_cap = 0; }
			_scene_ready = ok && _scene_px != nullptr;
			log("HermOS scene: ", _scene_ready ? "ready (immediate-mode desktop)"
			                                   : "assets missing, using the legacy renderer");
		}

		static void _cpy(char *d, size_t n, char const *v) { size_t i = 0; for (; v[i] && i + 1 < n; ++i) d[i] = v[i]; d[i] = 0; }

		/* Every value shown in the System window comes from here: the kernel's
		 * platform_info, the framebuffer, the disk reports, the clock and this
		 * component's own memory. Nothing is made up; what is unknown is omitted. */
		/* the System Cell pages after Overview and Hardware: what the system knows, and an
		 * honest "not implemented yet" where it knows nothing (V10.5 on the N97: "menus are
		 * not working" - these entries had no pages) */
		enum Set_row { SET_NONE, SET_KEYBOARD, SET_ZONE, SET_VOLUME, SET_SPEAKER, SET_NETWORK, SET_KEY, SET_UPDATES, SET_DEVICES, SET_RESTART, SET_OFF };
		Set_row _set_row[12] { };

		int _ai_key_count() const { int n = 0; for (auto const &k : _keys) n += k[0] != 0; return n; }

		/* the next AI with a key, after the last one the local Shiro */
		void _ai_next()
		{
			int i = _ai;
			for (int n = 0; n <= Ai::COUNT; ++n) { if (++i >= Ai::COUNT) i = -1; if (i < 0 || _keys[i][0]) break; }
			bool const other = i != _ai;
			_ai = i; _ai_changed(); if (other) _greet_start();
		}

		void _ai_changed() { _ai_testing = false; _ai_result[0] = 0; _ai_test = 0; _apply_settings(); _settings_save(); }

		void _ai_test_start()
		{
			static unsigned number = 0;
			_ai_test = ++number; _ai_testing = true; _ai_result[0] = 0; _apply_settings();
		}

		/* "<number> ok <model>" or "<number> failed <reason>" from mykee_router */
		void _handle_ai_state()
		{
			if (!_ai_state_rom.constructed()) return;
			_ai_state_rom->update();
			if (!_ai_state_rom->valid() || !_ai_testing) return;
			char text[160] { }; size_t const n = Genode::min(_ai_state_rom->size(), sizeof text - 1);
			Genode::memcpy(text, _ai_state_rom->local_addr<char const>(), n);
			for (char &c : text) if (c == '\n') c = 0;
			unsigned number = 0; size_t i = Genode::ascii_to(text, number);
			if (!i || number != _ai_test || text[i] != ' ') return;
			_ai_testing = false;
			_ai_tested_ok = !Genode::strcmp(text + i, " ok ", 4);
			if (_ai_tested_ok) _cpy(_ai_result, sizeof _ai_result, Genode::String<100>("works, model ", (char const *)(text + i + 4)).string());
			else               _cpy(_ai_result, sizeof _ai_result, !Genode::strcmp(text + i, " failed ", 8) ? text + i + 8 : "no answer");
			if (_sstate.sys_page == Scene::SYS_PAGE_AI) _fill_sys_page();
			_dirty = true;
		}

		/* System > Look: the choices laid over the theme, seen at once */
		Look::Choice _look { };
		Scene::FrameStyle _theme_frame { };     /* as theme.hid says */
		int _look_row[5] { -1, -1, -1, -1, -1 };

		void _look_apply()
		{
			Look::Colour const &c = Look::colours[_look.colour];
			_sstate.ink.accent = Scene::Rgba { c.r, c.g, c.b, 1.0f };
			Scene::FrameStyle f = _theme_frame;
			float const glow = _look.glow == 0 ? 1.0f : _look.glow == 1 ? 0.5f : 0.0f, line = _look.line == 0 ? 1.0f : _look.line == 1 ? 1.8f : 0.55f;
			f.glow.a *= glow; f.bloom_alpha *= glow; f.border *= line;
			_sstate.frame = f;
			_sassets.wall_kind = _look.wall;
			_scene_valid = false; _dirty = true;
		}

		bool _look_click(int row)
		{
			if      (row == _look_row[0]) _look.colour = (_look.colour + 1) % Look::COLOURS;
			else if (row == _look_row[1]) _look.wall   = (_look.wall   + 1) % Look::WALLS;
			else if (row == _look_row[2]) _look.glow   = (_look.glow   + 1) % Look::GLOWS;
			else if (row == _look_row[3]) _look.line   = (_look.line   + 1) % Look::LINES;
			else if (row == _look_row[4]) _look = Look::Choice();
			else return false;
			_look_apply(); _settings_save();
			log("HermOS look: ", Look::colours[_look.colour].name, ", ", Look::walls[_look.wall], ", glow ", Look::glows[_look.glow], ", line ", Look::lines[_look.line]);
			return true;
		}

		void _settings_click(Set_row what)
		{
			if (what != SET_RESTART && what != SET_OFF) _power_asked = 0;
			switch (what) {
			case SET_KEYBOARD: _keyboard_select(1); _settings_save(); break;
			case SET_ZONE:     _zone = (_zone + 1) % Zone::COUNT; _settings_save(); break;
			case SET_VOLUME:   _volume_step();      _settings_save(); break;
			case SET_SPEAKER:  _speaker_safe = !_speaker_safe; _tone_apply(); _settings_save(); break;
			case SET_NETWORK:  _open_sys_page(3); return;
			case SET_KEY:      _open_sys_page(Scene::SYS_PAGE_AI); return;
			case SET_UPDATES:  _open_sys_page(7); return;
			case SET_DEVICES:  _open_sys_page(1); return;
			case SET_RESTART:  _power_click(1); break;
			case SET_OFF:      _power_click(2); break;
			case SET_NONE:     break;
			}
			_fill_sys_page(); _dirty = true;
		}

		void _fill_sys_page()
		{
			Scene::SysPage &pg = _sstate.page;
			pg = Scene::SysPage();
			auto row = [&] (char const *k, char const *v, bool warn = false) {
				if (pg.row_count >= 11) return;
				auto &r = pg.rows[pg.row_count++];
				_cpy(r.k, sizeof r.k, k); _cpy(r.v, sizeof r.v, v); r.warn = warn;
			};
			auto devices = [&] (char const *cat1, char const *cat2, char const *none) {
				_sync_hardware();
				int n = 0;
				for (int i = 0; i < _sstate.hw_count; ++i) {
					Scene::HwEntry const &e = _sstate.hw[i];
					if (Genode::strcmp(e.category, cat1) && (!cat2 || Genode::strcmp(e.category, cat2))) continue;
					bool const w = e.state[0] == 'w';
					if (e.state[0] == 'f' && !Genode::strcmp(e.category, "wifi")) { row(e.name, "Wi-Fi driver holds it, but no network interface came up. Terminal: hermos wifi", true); ++n; continue; }
					row(e.name, w ? "working" : e.state[0] == 'f' ? "found, not started" : "no HermOS driver yet", !w);
					++n;
				}
				if (!n) row("Devices", _sstate.hw_known ? none : "the hardware cell has not reported yet");
				return n;
			};
			Scene::SysInfo const &si = _sstate.sys;
			auto gb = [] (uint64_t b) { return (unsigned)((b + (512ull << 20)) >> 30); };

			switch (_sstate.sys_page) {
			case 2: {   /* Storage */
				_cpy(pg.title, sizeof pg.title, "Storage");
				_cpy(pg.intro, sizeof pg.intro, "Disks the storage drivers report, and where HermOS keeps your files.");
				for (int i = 0; i < _disk_count && pg.row_count < 8; ++i) {
					Disk const &d = _disks[i];
					Genode::String<88> const v(d.nvme ? "NVMe, " : "SATA, ", gb(d.bytes()), " GB, ",
					                           d.existing_known ? d.existing.count : 0u, " partition(s)",
					                           d.existing.names[0] ? ": " : "", (char const *)d.existing.names);
					row(d.model.string(), v.string());
				}
				if (_disk_count == 0) row("Disks", "none reported", true);
				if (_data_part) {
					Genode::String<88> const v(_data_label, " partition ", _data_part, ", ", gb(_data_bytes), " GB (ext2)");
					row("Your files (/home)", v.string());
				} else row("Your files (/home)", "in memory only: no HermOS data partition found (lost at power-off)", true);
				if (!_data_part) _cpy(pg.note1, sizeof pg.note1, "Install HermOS (Agents > Install HermOS) to keep files on a disk.");
				break;
			}
			case 3: {   /* Network */
				_cpy(pg.title, sizeof pg.title, "Network");
				_cpy(pg.intro, sizeof pg.intro, "Cable or Wi-Fi: whichever has a connection gives HermOS its internet address.");
				for (int &r : _row_ap) r = -1;
				if (_net_addr[0]) {
					Genode::String<88> const v("connected, address ", (char const *)_net_addr,
					                           _net_gw[0] ? ", gateway " : "", (char const *)_net_gw,
					                           _net_dns[0] ? ", DNS " : "", (char const *)_net_dns);
					row("Internet", v.string());
				} else
					row("Internet", _net_wired_link == 1 || _net_wifi_link == 1
					                ? "link is up, waiting for an address (DHCP)" : "not connected", true);
				row("Cable", _net_wired_link == 1 ? "plugged in"
				           : _net_wired_link == 0 ? "no cable plugged in"
				           : "no wired network device this system has a driver for", _net_wired_link != 1);

				char cur[40] { }; _wifi_decode(cur, sizeof cur, _wifi_cur);
				char join[40] { }; _wifi_decode(join, sizeof join, _wifi_join);
				if (!_wifi_enabled)
					row("Wi-Fi", "this HermOS build has no Wi-Fi driver", true);
				else if (_wifi_auth_fail && _wifi_join[0]) {
					Genode::String<88> v("wrong passphrase, or no answer from ", (char const *)join, ": choose it again");
					if (_wifi_from_settings && _wifi_try < WIFI_TRIES)
						v = Genode::String<88>("no answer from ", (char const *)join, ", trying again (", _wifi_try + 1, " of ", (int)WIFI_TRIES, ")");
					row("Wi-Fi", v.string(), true);
				} else if (!Genode::strcmp(_wifi_state, "connected")) {
					Genode::String<88> const v("connected to ", (char const *)cur, "   (click to disconnect)");
					row("Wi-Fi", v.string()); pg.rows[pg.row_count - 1].link = true; _row_ap[pg.row_count - 1] = 100;
				} else if (!Genode::strcmp(_wifi_state, "connecting") || (_wifi_join[0] && !_wifi_state[0])) {
					Genode::String<88> const v("connecting to ", (char const *)(cur[0] ? cur : join), "...");
					row("Wi-Fi", v.string());
				} else if (!_wifi_dev)
					row("Wi-Fi", "no Wi-Fi chip the driver supports (yet): see the device list below", true);
				else
					row("Wi-Fi", _ap_count ? "not connected: choose a network below" : "no networks found yet (scanning)");

				if (_wifi_enabled)
					row("Wi-Fi driver", _wifi_proc[0] ? _wifi_proc : "not started", _wifi_proc_bad || !_wifi_proc[0]);

				for (int i = 0; i < _ap_count && pg.row_count < 11; ++i) {
					Wifi_ap const &a = _aps[i];
					char name[28] { }; _wifi_decode(name, sizeof name, a.ssid);
					bool const open = !Genode::strcmp(a.prot, "NONE");
					bool const here = a.radio == _radio && !Genode::strcmp(a.ssid, _wifi_cur) && !Genode::strcmp(_wifi_state, "connected");
					char const *sig = a.quality >= 70 ? "strong" : a.quality >= 40 ? "good" : "weak";
					Genode::String<88> const v(_radio_dev[STICK] && _radio_dev[BUILT_IN] ? a.radio == STICK ? "USB stick: " : "built-in: " : "",
					                           sig, " signal, ", open ? "open" : (char const *)a.prot,
					                           here ? "   connected" : open ? "   click to connect" : "   click, then type the passphrase");
					row(name, v.string()); pg.rows[pg.row_count - 1].link = !here; _row_ap[pg.row_count - 1] = here ? -1 : i;
				}
				if (_wifi_edit) {
					char name[40] { }; _wifi_decode(name, sizeof name, _wifi_edit_ap.ssid);
					char dots[40] { }; unsigned k = 0;
					for (; k < _wifi_pass_len && k < 32; ++k) dots[k] = '*';
					dots[k] = '_';
					Genode::String<120> const n1("Passphrase for ", (char const *)name, ": ", (char const *)dots);
					_cpy(pg.note1, sizeof pg.note1, n1.string());
					_cpy(pg.note2, sizeof pg.note2, "Type it (8 to 63 characters), Enter connects, Esc cancels. Kept in memory only.");
				} else {
					devices("network", "wifi", "");
					/* what the Wi-Fi driver said: why a chip did not come up */
					if (_wifi_enabled && !_wifi_dev)
						for (int i = Genode::max(0, _chip_log_count - 6), n = 0; i < _chip_log_count && pg.row_count < 11; ++i, ++n)
							row(n == 0 ? "Driver log" : "", _chip_log[i], true);
					_cpy(pg.note1, sizeof pg.note1, _wifi_enabled
					     ? "Wi-Fi chips by Intel, Atheros, Realtek, MediaTek; USB sticks with RTL8188, 8192, 8723."
					     : "Cable networks work with Intel, Realtek and other common chips.");
					_cpy(pg.note2, sizeof pg.note2, "No Wi-Fi? An Android phone on USB (USB tethering), a cable or a USB Ethernet adapter works too.");
					/* the stick works, the built-in chip does not: its driver's last words, the rows are taken */
					if (_radio_dev[STICK] && !_radio_dev[BUILT_IN]) {
						char const *last[2] { };
						for (int pass = 0; pass < 2 && !last[1]; ++pass) {
							last[0] = last[1] = nullptr;
							for (int i = 0; i < _chip_log_count; ++i) {
								bool chip = pass == 1;   /* first choice: lines of the chip's own driver */
								for (char const *c = _chip_log[i]; *c && !chip; ++c) chip = !Genode::strcmp(c, "rtw", 3) || !Genode::strcmp(c, "iwl", 3);
								if (chip) { last[0] = last[1]; last[1] = _chip_log[i]; }
							}
						}
						if (last[1]) {
							_cpy(pg.note1, sizeof pg.note1, last[0] ? last[0] : "Built-in Wi-Fi, last message of its driver:");
							_cpy(pg.note2, sizeof pg.note2, last[1]);
						}
					}
				}
				break;
			}
			case 4:     /* Displays */
				_cpy(pg.title, sizeof pg.title, "Displays");
				_cpy(pg.intro, sizeof pg.intro, "The screen HermOS draws on.");
				row("Screen", si.graphics);
				devices("display", nullptr, "no graphics device reported");
				_cpy(pg.note1, sizeof pg.note1, "HermOS uses the firmware's boot framebuffer; resolution and brightness cannot be changed yet.");
				break;
			case 5:     /* Audio */
				_cpy(pg.title, sizeof pg.title, "Sound");
				_cpy(pg.intro, sizeof pg.intro, "Sound devices.");
				devices("audio", nullptr, "no sound device reported");
				{
					bool runs = false;
					for (int i = 0; i < _sstate.hw_count; ++i)
						if (!Genode::strcmp(_sstate.hw[i].category, "audio") && _sstate.hw[i].state[0] == 'w') runs = true;
					_cpy(pg.note1, sizeof pg.note1, !runs ? "No sound output yet: HermOS has no audio driver for this hardware."
					     : _set_off ? "For everything you hear, with headphones too. Kept on this computer's disk."
					                : "For everything you hear, with headphones too. Kept until restart only (no installed HermOS found).");
					auto &so = _sstate.sound; so.works = runs && _audio_enabled(); so.volume = int(_volume); so.safe = _speaker_safe; so.eq = _eq;
					so.device[0] = 0; for (int i = 0; i < _sstate.hw_count && !so.device[0]; ++i)
						if (!Genode::strcmp(_sstate.hw[i].category, "audio")) _cpy(so.device, sizeof so.device, _sstate.hw[i].name);
				}
				break;
			case 6:     /* Users */
				_cpy(pg.title, sizeof pg.title, "Users");
				_cpy(pg.intro, sizeof pg.intro, "Who uses this computer.");
				row("Accounts", "one: the person at the computer");
				row("Sign-in", "none (no passwords or PINs, decision D-021)");
				{
					Genode::String<88> const v(Keyboard::layouts[_kbd].title, ", click to change");
					row("Keyboard", v.string());
					_kbd_row = pg.row_count - 1; pg.rows[_kbd_row].link = true;
				}
				row("Per-Cell security levels", "designed (Low / Medium / High), not implemented yet", true);
				_cpy(pg.note1, sizeof pg.note1, "Design: doc/SECURITY.md.");
				break;
			case 7:     /* Updates */
				_cpy(pg.title, sizeof pg.title, "Updates");
				_cpy(pg.intro, sizeof pg.intro, "Keeping HermOS up to date.");
				row("Installed", si.version);
				_upd_row = _two_row = -1;
				if (_is_twelve() && !_payload_ok()) {
					row("Start HermOS 11", "restart: it starts by itself");
					row("Start HermOS 12", "at the start choose \"HermOS, the other version\", within 3 seconds");
					row("Updates", "only from HermOS 11 for now", true);
					_cpy(pg.note1, sizeof pg.note1, "HermOS 12 is a first look. Your files, Wi-Fi and settings are the same in both.");
					break;
				}
				{
					auto action = [&] (char const *k, char const *v, bool warn = false) {
						row(k, v, warn); _upd_row = pg.row_count - 1; pg.rows[_upd_row].link = true; };
					using S = Genode::String<88>;
					S const mb((unsigned)((_upd_load_size() + (1u << 20) - 1) >> 20), " MB");
					switch (_upd) {
					case Updates::IDLE:    action("New version", "click to look for one"); break;
					case Updates::LOOK:    row("New version", "looking..."); break;
					case Updates::CURRENT: row("New version", "none, this is the newest one"); action("Look again", "click"); break;
					case Updates::AVAILABLE:
						row("New version", S("HermOS V", (char const *)_upd_info.version).string());
						if (_upd_small()) row("Download", S(mb, ": only what changed (the whole system: ", (unsigned)(_upd_info.size >> 20), " MB)").string());
						else              row("Download", S(mb, ": the whole system").string());
						for (int i = 0; i < _upd_info.news_count; ++i) row(i ? "" : "What is new", _upd_info.news[i]);
						if (_two_job && _upd_possible()) action("Put it next to V11", "click to download it. HermOS 11 stays and starts by itself");
						else if (_upd_possible()) action("Update", _two_there ? "click to install it. It takes the place of HermOS 12" : "click to download and install it");
						else row("Update", _payload_ok() ? "not on the USB stick: install HermOS first"
						                                 : "needs one new installation from the USB stick first", true);
						break;
					case Updates::LOAD:    row("Downloading", S(_upd_state.percent, "% of ", mb).string()); break;
					case Updates::INSTALL:
						row(!Genode::strcmp(_upd_state.word, "write") ? "Installing" : !Genode::strcmp(_upd_state.word, "verify") ? "Checking the disk"
						    : !Genode::strcmp(_upd_state.word, "compose") ? "Putting it together" : "Checking the file",
						    S(_upd_state.percent, "%").string()); break;
					case Updates::SWITCH:  row(_two_job ? "HermOS 12" : "Installing", "last step"); break;
					case Updates::READY:
						if (_two_job) { row("HermOS 12", "starts at the next restart, once"); action("Restart", "click to start HermOS 12"); break; }
						row("Installed next to it", S("HermOS V", (char const *)_upd_info.version).string());
						action("Restart", "click to restart into the new version"); break;
					case Updates::FAILED:
						row("Not done", Updates::reason(_upd_error), true);
						if (_upd_complete) action("Download it all", S("click, ", mb).string());
						else               action("Try again", "click");
						break;
					}
					if (_upd_possible() && (_upd == Updates::IDLE || _upd == Updates::CURRENT || (_upd == Updates::AVAILABLE && !_two_job))) {
						row("HermOS 12", _two_there ? "installed next to this one. Click to start it" : "a first look, next to this one. Click to look for it");
						_two_row = pg.row_count - 1; pg.rows[_two_row].link = true;
					}
					if (_upd_failed_start) row("Last update", "did not start, so HermOS went back to this version", true);
				}
				_cpy(pg.note1, sizeof pg.note1, "Nothing is downloaded or installed without your click. Your files and settings stay.");
				_cpy(pg.note2, sizeof pg.note2, "The new version goes next to this one. If it does not start, restart: this one comes back.");
				break;
			case 8:     /* Security */
				_cpy(pg.title, sizeof pg.title, "Security");
				_cpy(pg.intro, sizeof pg.intro, "What protects this system today, and what is still design.");
				row("Isolation", "every Cell is a separate Genode component with its own memory and rights");
				row("Kernel", si.kernel);
				row("Disk access", "only a program's own folders; system areas only after your click");
				row("AI keys", Genode::String<88>(_ai_key_count(), " stored, see AI").string());
				row("Keys stored", _set_off ? "on this computer's HermOS partition (stay after a restart)"
				                            : "until restart only (live USB or no installed HermOS found)", !_set_off);
				row("Security levels per Cell", "designed, not implemented yet", true);
				row("Permission check", "designed, not implemented yet", true);
				_cpy(pg.note1, sizeof pg.note1, "Design: doc/SECURITY.md.");
				break;
			case Scene::SYS_PAGE_AI: {
				using S = Genode::String<88>;
				_cpy(pg.title, sizeof pg.title, "AI");
				_cpy(pg.intro, sizeof pg.intro, "Who answers your questions. Hermes works with whichever AI you choose.");
				_ai_who_row = _ai_test_row = -1;
				auto link = [&] (char const *k, char const *v) { row(k, v); pg.rows[pg.row_count - 1].link = true; return pg.row_count - 1; };
				_ai_who_row = link("Who answers", S(_ai_name(), _ai_ready() ? "" : _service(14) ? " (local)" : " (only about HermOS)",
				                                    _ai_key_count() ? ", click for the next one" : "").string());
				for (int i = 0; i < Ai::COUNT; ++i) {
					size_t const n = Genode::strlen(_keys[i]);
					if (_key_edit && _key_for == i)
						_ai_row[i] = link(Ai::providers[i].name, S("typing: ", _key_buf_len, " characters (Enter saves, Esc cancels, Tab ", _key_shown ? "hides)" : "shows)").string());
					else if (n)
						_ai_row[i] = link(Ai::providers[i].name, S("key ...", (char const *)(_keys[i] + (n > 4 ? n - 4 : 0)), ", click to change").string());
					else
						_ai_row[i] = link(Ai::providers[i].name, "no key, click to type one");
				}
				row("Shiro", _service(14) ? "local AI on this computer, needs no key" : "answers about HermOS, needs no key");
				if (_ai_ready()) {
					if (_ai_testing) row("Test", S("asking ", _ai_name(), "...").string());
					else _ai_test_row = link("Test", _ai_result[0] ? _ai_result : S("click: does the key of ", _ai_name(), " work?").string());
					if (!_ai_testing && _ai_result[0] && !_ai_tested_ok) { pg.rows[_ai_test_row].warn = true; pg.rows[_ai_test_row].link = false; }
				}
				_cpy(pg.note0, sizeof pg.note0, "The companies: ChatGPT, Claude, Gemini and OpenRouter USA, DeepSeek China, Mistral France. Shiro: this computer.");
				if (_key_edit) {
					/* a key of 100 characters is typed blind only by chance: Tab shows it, in groups of ten
					 * like on a bank card; the last characters are always seen */
					static char line[2][100]; unsigned const half = 60;
					for (auto &l : line) l[0] = 0;
					unsigned const from = _key_buf_len > 2*half ? (_key_buf_len - 2*half + 9)/10*10 : 0;    /* the end of a very long one */
					for (unsigned k = from, n[2] { }; k < _key_buf_len; ++k) {
						unsigned const w = (k - from)/half; char *const l = line[w];
						if ((k - from) % half && k % 10 == 0) l[n[w]++] = ' ';
						l[n[w]++] = _key_shown || k + 4 >= _key_buf_len ? _key_buf[k] : '*'; l[n[w]] = 0;
					}
					bool const two = _key_buf_len > half;
					_cpy(pg.note0, sizeof pg.note0, two ? Genode::String<120>("Key: ", (char const *)line[0]).string()
					                                    : _key_shown ? "Tab hides the key again." : "Tab shows what you have typed. Without spaces.");
					_cpy(pg.note1, sizeof pg.note1, Genode::String<120>(two ? "        " : "Key: ", (char const *)line[two ? 1 : 0], "_").string());
					_cpy(pg.note2, sizeof pg.note2, Genode::String<120>("Get a key: ", Ai::providers[_key_for].key_page, "   Enter without a key removes it.").string());
				} else {
					_cpy(pg.note1, sizeof pg.note1, "A key goes only to its own AI. The provider bills you for the questions, HermOS earns nothing from it.");
					_cpy(pg.note2, sizeof pg.note2, _set_off ? "If the chosen AI does not answer, Shiro does. The keys stay on this computer."
					                                         : "The keys are kept until restart only (live USB or no installed HermOS found).");
				}
				break;
			}
			case Scene::SYS_PAGE_AGENTS: _fill_agents(pg, row); break;
			case Scene::SYS_PAGE_LOOK: {
				_cpy(pg.title, sizeof pg.title, "Look");
				_cpy(pg.intro, sizeof pg.intro, "Click a line for the next choice. You see it at once.");
				int n = 0;
				auto choice = [&] (char const *k, char const *v) { row(k, v); _look_row[n++] = pg.row_count - 1; pg.rows[pg.row_count - 1].link = true; };
				choice("Colour",     Look::colours[_look.colour].name);
				choice("Wallpaper",  Look::walls[_look.wall]);
				choice("Glow",       Look::glows[_look.glow]);
				choice("Frame line", Look::lines[_look.line]);
				choice("Everything", (_look != Look::Choice()) ? "back to the look HermOS came with" : "as HermOS came");
				_cpy(pg.note1, sizeof pg.note1, _set_off ? "Kept on this computer's disk." : "Kept until restart only (no installed HermOS found).");
				_cpy(pg.note2, sizeof pg.note2, "Not there yet: your own picture, text size, and the colour inside programs.");
				break; }
			case 10: {  /* Settings: from the rail, not in the menu of the System window */
				_cpy(pg.title, sizeof pg.title, "Settings");
				_cpy(pg.intro, sizeof pg.intro, "Click a line to change it or to open its page.");
				for (Set_row &r : _set_row) r = SET_NONE;
				auto set = [&] (Set_row what, char const *k, char const *v, bool link = true) {
					row(k, v); _set_row[pg.row_count - 1] = link ? what : SET_NONE; pg.rows[pg.row_count - 1].link = link; };
				using S = Genode::String<88>;
				set(SET_KEYBOARD, "Keyboard", S(Keyboard::layouts[_kbd].title, ", click for the next one").string());
				set(SET_ZONE, "Time zone", S(Zone::list[_zone].title, ", click for the next one").string());
				if (_audio_enabled()) {
					set(SET_VOLUME, "Sound volume", _volume ? S(_volume, " %, click to change").string() : "off, click to change");
					set(SET_SPEAKER, "Laptop speakers", _speaker_safe ? "protected from deep bass, click for the full sound"
					                                                  : "full sound, click to protect them from deep bass");
				}
				set(SET_NETWORK, "Network and Wi-Fi", _net_addr[0] ? "connected" : "not connected");
				set(SET_KEY,     "AI", S(_ai_name(), " answers").string());
				set(SET_UPDATES, "Updates", si.version);
				set(SET_DEVICES, "Devices", _sstate.hw_known ? S(_sstate.hw_count, " found").string() : "open the list");
				if (_power_going) set(SET_NONE, _power_going == 1 ? "Restart" : "Switch off", "closing the programs and saving, a few seconds...", false);
				else {
					set(SET_RESTART, "Restart",    _power_asked == 1 ? "click again to restart now"    : "click to restart the computer");
					set(SET_OFF,     "Switch off", _power_asked == 2 ? "click again to switch off now" : "click to switch the computer off");
				}
				_cpy(pg.note1, sizeof pg.note1, _set_off ? "Keyboard and volume are kept on this computer's disk."
				                                         : "Keyboard and volume are kept until restart only (no installed HermOS found).");
				break;
			}
			case 9:     /* About */
				_cpy(pg.title, sizeof pg.title, "About");
				_cpy(pg.intro, sizeof pg.intro, "HermOS - A More Human Computer");
				row("Version", si.version);
				row("Kernel", si.kernel);
				row("Framework", "Genode 26.11 (genode.org)");
				row("CPU", si.cpu);
				row("Memory", si.memory);
				row("Source", "github.com/shiro2021/HermOS-Home-Pro");
				break;
			default: break;
			}
		}

		void _sync_sysinfo()
		{
			Scene::SysInfo &si = _sstate.sys;
			_cpy(si.version, sizeof si.version, "HermOS V" HERMOS_VERSION " (Genode 26.11)");

			unsigned long const ms = _timer.elapsed_ms();
			unsigned const mins = (unsigned)(ms / 60000), secs = (unsigned)(ms / 1000);
			_cpy(si.uptime, sizeof si.uptime,
			     mins >= 60 ? Genode::String<32>(mins / 60, " h ", mins % 60, " min").string()
			   : mins >= 1  ? Genode::String<32>(mins, " min").string()
			                : Genode::String<32>("under a minute").string());
			(void)secs;   /* V10.1: a seconds counter forced a full scene redraw every second */

			/* this release has no RAM-usage query for a component; the heaps know what they hold */
			size_t const held = _asset_heap.consumed() + _heap.consumed();
			_cpy(si.memory, sizeof si.memory,
			     Genode::String<64>("Desktop process: ", (unsigned)(held >> 20), " MiB").string());

			if (!_platform_info.constructed()) { try { _platform_info.construct(_env, "platform_info"); } catch (...) { } }
			unsigned cpus = 0; Genode::String<8> fam, mod; unsigned long khz = 0; Genode::String<16> kernel("");
			if (_platform_info.constructed()) {
				Node const &pi = _platform_info->node();
				pi.with_optional_sub_node("kernel", [&] (Node const &k) { kernel = k.attribute_value("name", Genode::String<16>("")); });
				pi.with_optional_sub_node("hardware", [&] (Node const &hw) {
					hw.with_optional_sub_node("tsc", [&] (Node const &t) { khz = t.attribute_value("freq_khz", 0UL); });
					hw.with_optional_sub_node("cpus", [&] (Node const &c) {
						c.for_each_sub_node("cpu", [&] (Node const &cpu) {
							if (cpus++ == 0) { fam = cpu.attribute_value("family", Genode::String<8>("?"));
							                   mod = cpu.attribute_value("model", Genode::String<8>("?")); }
						});
					});
				});
			}
			_cpy(si.kernel, sizeof si.kernel, kernel == "nova" ? "NOVA microhypervisor, x86_64"
			     : kernel == "hw" ? "Genode's own kernel, x86_64"
			     : kernel.valid() && kernel.length() > 1 ? Genode::String<56>(kernel, ", x86_64").string() : "x86_64");
				if (kernel == "hw") _cpy(si.version, sizeof si.version, "HermOS 12, first look (with all of V" HERMOS_VERSION ")");
			if (cpus) {
				Genode::String<72> cpu(cpus, cpus == 1 ? " CPU" : " CPUs", ", family ", fam, " model ", mod);
				if (khz) cpu = Genode::String<72>(cpu, ", ", (unsigned)(khz / 1000000), ".", (unsigned)((khz / 100000) % 10), " GHz");
				_cpy(si.cpu, sizeof si.cpu, cpu.string());
			} else _cpy(si.cpu, sizeof si.cpu, "not reported");
			_cpy(si.graphics, sizeof si.graphics, Genode::String<56>(_w, "x", _h, ", 32 bpp (boot framebuffer)").string());
			if (_disk_count > 0) {
				Genode::String<72> d(_disks[0].model, ", ", (unsigned)(_disks[0].bytes() / (1024ull * 1024 * 1024)), " GB");
				if (_disk_count > 1) d = Genode::String<72>(d, " +", _disk_count - 1, " more");
				if (_data_part) d = Genode::String<72>(d, ", data ", (unsigned)(_data_bytes >> 30), " GB");
				_cpy(si.storage, sizeof si.storage, d.string());
			} else {
				/* say what is missing (V10 bare metal showed "no disk found" on an NVMe
				 * system that QEMU could not reproduce) */
				bool const nvme_rep = _nvme_ctrl.constructed() && _nvme_ctrl->node().has_type("controller");
				bool const ahci_rep = _ahci_ports.constructed() && _ahci_ports->node().has_type("ports");
				_cpy(si.storage, sizeof si.storage,
				     nvme_rep ? "NVMe controller found, no disk reported"
				     : ahci_rep ? "SATA controller found, no disk reported"
				     : "no storage driver report yet");
			}

			_sync_hardware();
			if (_sstate.sys_page >= 2) _fill_sys_page();   /* keep the open page current */
		}

		/* The System Cell's Hardware page shows the hardware cell's report as it is:
		 * name, category and state of each device, plus the report's own counts. */
		void _sync_hardware()
		{
			Scene::State &st = _sstate;
			st.hw_enabled = _hardware_enabled; st.hw_known = false; st.hw_count = 0; st.hw_total = 0;
			if (!_hardware_enabled) return;
			if (!_hardware_rom.constructed()) { try { _hardware_rom.construct(_env, "hardware"); } catch (...) { return; } }
			_hardware_rom->update();
			Node const hw = _hardware_rom->node();
			if (!hw.has_type("hardware")) return;
			st.hw_known = true;
			hw.for_each_sub_node("device", [&] (Node const &d) {
				st.hw_total++;
				if (st.hw_count >= Scene::MAX_HW_ENTRIES) return;
				Scene::HwEntry &e = st.hw[st.hw_count++];
				_cpy(e.name,     sizeof e.name,     d.attribute_value("name",     Genode::String<40>("?")).string());
				_cpy(e.category, sizeof e.category, d.attribute_value("category", Genode::String<12>("")).string());
				_cpy(e.state,    sizeof e.state,    d.attribute_value("state",    Genode::String<12>("")).string());
				/* "working" means that a driver holds the device; that alone is not enough (N97, V11.17):
				 * a Wi-Fi chip needs a network interface, and nothing uses Bluetooth yet */
				if (e.state[0] == 'w' && !Genode::strcmp(e.category, "bluetooth")) _cpy(e.state, sizeof e.state, "no_driver");
				if (e.state[0] == 'w' && !Genode::strcmp(e.category, "wifi")) {
					bool stick = false;
					for (char const *c = e.name; *c; ++c) if (!Genode::strcmp(c, "stick", 5)) stick = true;
					if (!_radio_dev[stick ? STICK : BUILT_IN]) _cpy(e.state, sizeof e.state, "found");
				}
			});
			unsigned working = 0, found = 0, none = 0;
			for (int i = 0; i < st.hw_count; ++i) ++(st.hw[i].state[0] == 'w' ? working : st.hw[i].state[0] == 'f' ? found : none);
			_cpy(st.hw_summary, sizeof st.hw_summary,
			     Genode::String<72>(working, " working, ", found, " found but not started, ", none, " without a HermOS driver").string());
		}

		/* The sidebar lists what really runs and what can really be started. */
		void _sync_apps()
		{
			Scene::State &st = _sstate;
			st.app_count = 0;
			Genode::String<40> const hermes_does = _hermes_words();
			auto add = [&] (char const *name, char const *sub, int kind, bool active, int slot) {
				if (st.app_count >= Scene::MAX_APP_ENTRIES) return;
				Scene::AppEntry &a = st.apps[st.app_count++];
				_cpy(a.name, sizeof a.name, name); _cpy(a.sub, sizeof a.sub, sub);
				a.kind = kind; a.active = active; a.slot = slot;
			};
			add("Hermes Agent", _service_state(13) == STOPPED ? "Stopped" : _service_state(13) == HELD ? "On hold"
			                    : _ai_waiting ? "Waiting for an answer..." : hermes_does.string(), 3, true, -1);
			for (int i = 0; i < MAX_APPS; ++i) {
				if (_app_kind[i] == APP_NONE) continue;
				bool const up = _gui_root.cells().at(i) != nullptr;
				Small_app const *const sa = _small_app(_app_kind[i]);
				char const *const nm = sa ? sa->title : _app_kind[i] == APP_TERMINAL ? "Terminal"
				                     : _app_kind[i] == APP_NETSURF  ? "NetSurf"
				                     : _app_kind[i] == APP_W1_BROWSER ? "Iris" : "Files";
				add(nm, _app_held[i] ? "On hold" : up ? "Running" : "Starting...", sa ? sa->scene : _app_kind[i] == APP_TERMINAL ? 1
				                                        : _app_kind[i] == APP_W1_BROWSER ? 6 : 0, true, i);
			}
			/* a launcher row only for what is not running yet: a running app is listed once,
			 * under Active (V10 bare-metal test: Terminal and Files appeared in both lists) */
			bool files_up = false, term_up = false, w1b_up = false;
			for (int i = 0; i < MAX_APPS; ++i) {
				if (_app_kind[i] == APP_W1_BROWSER) w1b_up = true;
				if (_app_kind[i] == APP_FILES)    files_up = true;
				if (_app_kind[i] == APP_TERMINAL) term_up  = true;
			}
			if (!files_up) add("Files", "Browse files", 0, false, -1);
			if (!term_up)  add("Terminal", "Open a shell", 1, false, -1);
			if (_web_enabled() && _w1_browser_enabled() && !w1b_up)
				add("Iris", "Web browser (W1 engine)", 6, false, -1);
			if (_web_enabled())
				add("W1 web reader", _web_working ? "Reading a page..." : "Type a web address and a question", 5, _web_working, -1);
			if (_payload_ok()) add("Install HermOS", "From this live session", 2, false, -1);

			/* the icon row at the top: every icon opens a program that works */
			st.top_count = 0;
			auto icon = [&] (char const *name, int kind) {
				if (st.top_count >= Scene::MAX_TOP_ICONS) return;
				Scene::State::TopIcon &t = st.top[st.top_count++];
				_cpy(t.name, sizeof t.name, name); t.kind = kind;
				int const slot = _kind_of_scene(kind) == APP_NONE ? -1 : _slot_of(_kind_of_scene(kind));
				t.running = slot >= 0; t.held = slot >= 0 && _app_held[slot]; t.second_row = false;
			};
			icon("Files", 0);
			icon("Notes", 7);
			icon("Calendar", 8);
			icon("Clock", 9);
			icon("Calculator", 10);
			icon("Lira", 11);
			if (_web_enabled() && _w1_browser_enabled()) icon("Iris", 6);
			icon("Terminal", 1);
			if (_payload_ok()) icon("Install", 2);

			/* the second row: components without a window that may be stopped without harm */
			for (Service const &s : _services) {
				if (!s.present || st.top_count >= Scene::MAX_TOP_ICONS) continue;
				Scene::State::TopIcon &t = st.top[st.top_count++];
				_cpy(t.name, sizeof t.name, s.title); t.kind = s.scene;
				t.running = s.state != STOPPED; t.held = s.state == HELD; t.second_row = true;
			}
		}

		void _sync_scene()
		{
			Scene::State &st = _sstate;
			_sync_sysinfo();
			_sync_apps();
			st.payload_ok = _payload_ok();
			st.cw = _w; st.ch = _h;
			st.clock       = _scene_clock();
			if (_tz_changed) { _tz_changed = false; _emit_apps_config(); }   /* summer time, or another zone */
			st.prompt      = _prompt_len ? _prompt : nullptr;
			st.search_focus = _bar_focused;
			{	/* the Cell that glows: one of HermOS's own in front, else the program that gets the keys */
				int const f = _front_cell();
				st.active_win = f >= 0 && f < 2 && _app_kind[f] == APP_NONE && !_gui_root.cells().at(f) ? f : _focus_idx();
			}
			for (int i = 0; i < NUM_CELLS; ++i) {
				st.win[i]       = { float(_win_x(i)), float(_win_y(i)), float(_cell_w(i)), float(_cell_h(i)) };
				st.win_open[i]  = _win_open[i];
				st.win_hosted[i] = _app_kind[i] != APP_NONE || _gui_root.cells().at(i) != nullptr;
				st.win_app[i]  = _cell_is_app(i);
				st.win_held[i] = _cell_is_app(i) && _app_held[i];
			}
			for (int oi = 0; oi < NUM_CELLS; ++oi) st.order[oi] = _draw_order[oi];

			/* the bottom bar: what is open, and what was minimised and can come back */
			st.bar_count = 0;
			int const front = _front_cell();
			for (int i = 0; i < NUM_CELLS; ++i) {
				if (_win_open[i]) _win_min[i] = false;
				if (!_win_open[i] && !(_win_min[i] && _restorable(i))) continue;
				Scene::State::BarItem &b = st.bar[st.bar_count++];
				b.win = i; b.open = _win_open[i]; b.front = i == front; b.held = st.win_held[i]; b.kind = -1;
				_cpy(b.name, sizeof b.name, st.win_title[i] ? st.win_title[i] : i == 0 ? "Welcome" : i == 1 ? "System" : "Cell");
				for (int a = 0; a < st.app_count; ++a)
					if (st.apps[a].active && st.apps[a].slot == i) { _cpy(b.name, sizeof b.name, st.apps[a].name); b.kind = st.apps[a].kind; }
			}
			st.power_asked = _power_asked;
		}

		/* a click on the button of a Cell: forward, or away if it is the one in front */
		bool _win_min[NUM_CELLS] { };
		void _bar_click(int i)
		{
			if (i == _front_cell()) { _win_open[i] = false; _win_min[i] = true; }
			else { _win_open[i] = true; _win_min[i] = false; _bar_focused = false; _bring_to_front(i); }
			log("HermOS bar: cell ", i, _win_open[i] ? " in front" : " minimized");
		}

		void _menu_show(bool open)
		{
			if (open && !_sstate.bottom.visible()) _sstate.bottom.toggle();
			_sstate.menu_open = open; _sstate.menu_hover = -1; _power_asked = 0; _dirty = true;
			log("HermOS menu: ", open ? "open" : "closed");
		}

		void _menu_choose(int i)
		{
			if (i < 0) return;
			if (i < Scene::MAX_TOP_ICONS) {
				if (i >= _sstate.top_count) return;
				int const kind = _sstate.top[i].kind; bool const held = _sstate.top[i].held;
				_menu_show(false);
				if (held) _set_state(kind, RUNNING);
				_open_program(kind);
			} else if (i < Scene::MAX_TOP_ICONS + Scene::MENU_PLACES) {
				int const page = Scene::places[i - Scene::MAX_TOP_ICONS].page;
				_menu_show(false);
				if (page == Scene::SYS_PAGE_AGENTS) _open_agents(); else _open_sys_page(page);
			} else {
				_power_click(i - Scene::MAX_TOP_ICONS - Scene::MENU_PLACES + 1);
				if (_power_going) _menu_show(false);
			}
			_dirty = true;
		}

		/* arrows and Enter in the open menu; Left and Right change the column */
		void _menu_key(Input::Keycode key)
		{
			int list[Scene::MAX_MENU], n = 0, at = -1, places = 0;
			for (int i = 0; i < Scene::MAX_MENU; ++i) if (_shits.menu[i].w > 0) {
				if (i == Scene::MAX_TOP_ICONS) places = n;
				if (i == _sstate.menu_hover) at = n;
				list[n++] = i; }
			if (!n) return;
			switch (key) {
			case Input::KEY_DOWN:  at = (at + 1) % n; break;
			case Input::KEY_UP:    at = at <= 0 ? n - 1 : at - 1; break;
			case Input::KEY_RIGHT: if (at < places) at = Genode::min(places + Genode::max(at, 0), n - 1); break;
			case Input::KEY_LEFT:  if (at >= places) at = Genode::min(at - places, places - 1); break;
			case Input::KEY_ENTER: _menu_choose(_sstate.menu_hover); return;
			case Input::KEY_ESC:   _menu_show(false); return;
			default: return;
			}
			_sstate.menu_hover = list[at]; _dirty = true;
		}

		unsigned _scene_state_hash() const
		{
			unsigned h = 2166136261u;
			auto mix = [&] (unsigned v) { h = (h ^ v) * 16777619u; };
			Scene::State const &st = _sstate;
			for (int i = 0; i < 6; ++i) {
				mix(unsigned(st.win[i].x)); mix(unsigned(st.win[i].y)); mix(unsigned(st.win[i].w)); mix(unsigned(st.win[i].h));
				mix(st.win_open[i]); mix(st.win_hosted[i]); mix(st.win_app[i]); mix(st.win_held[i]); mix(unsigned(st.order[i]));
			}
			mix(unsigned(st.active_win)); mix(st.search_focus); mix(st.payload_ok);
			for (int i = 0; i < st.top_count; ++i) mix(unsigned(st.top[i].kind*4 + st.top[i].running*2 + st.top[i].held));
			for (char const *c = st.sys.uptime; *c; ++c) mix(unsigned(*c));
			for (char const *c = st.sys.memory; *c; ++c) mix(unsigned(*c));
			for (char const *c = st.sys.storage; *c; ++c) mix(unsigned(*c));
			/* the System Cell's page and what it shows: without these a menu click changed the
			 * page but the cached layer was only redrawn when something else changed (V10.5 on
			 * the N97: "menus are not working"; the Hardware page appeared only after maximising) */
			mix(unsigned(st.sys_page + 1)); mix(st.hw_known); mix(unsigned(st.hw_count));
			for (char const *c = st.hw_summary; *c; ++c) mix(unsigned(*c));
			for (int i = 0; i < st.hw_count; ++i) for (char const *c = st.hw[i].state; *c; ++c) mix(unsigned(*c));
			mix(unsigned(st.page.row_count));
			for (int i = 0; i < st.app_count; ++i) { mix(st.apps[i].active); mix(unsigned(st.apps[i].kind)); mix(unsigned(st.apps[i].slot + 1)); for (char const *c = st.apps[i].sub; *c; ++c) mix(unsigned(*c)); }
			for (char const *c = st.clock; c && *c; ++c) mix(unsigned(*c));
			for (char const *c = st.prompt; c && *c; ++c) mix(unsigned(*c));
			return h;
		}

		/* what the page of the System window shows: when only this changed (a letter was typed, a
		 * slider moved), only that part of the picture is drawn again */
		unsigned _scene_page_hash() const
		{
			unsigned h = 2166136261u; auto mix = [&] (unsigned v) { h = (h ^ v) * 16777619u; };
			Scene::SysPage const &p = _sstate.page;
			for (int i = 0; i < p.row_count; ++i) for (char const *c = p.rows[i].v; *c; ++c) mix(unsigned(*c));
			char const *const texts[] { p.note0, p.note1, p.note2, _sstate.sound.device };
			for (char const *t : texts) for (; *t; ++t) mix(unsigned(*t));
			mix(unsigned(_sstate.sound.volume * 2 + _sstate.sound.safe)); mix(unsigned(_sstate.sound.held + 1)); mix(_sstate.sound.works);
			for (signed char d : _sstate.sound.eq.db) mix(unsigned(d + 100));
			return h;
		}
		unsigned _scene_page { 0 };

		void _render_scene()
		{
			_sync_scene();
			unsigned const hsh = _scene_state_hash();
			unsigned const page = _scene_page_hash();
			if (!_scene_valid || hsh != _scene_hash || page != _scene_page) {
				Scene::Canvas c { _scene_px, _w, _h };
				if (_scene_valid && hsh == _scene_hash) {
					Scene::Rect const r = Scene::system_page_rect({ float(_win_x(1)), float(_win_y(1)), float(_cell_w(1)), float(_cell_h(1)) });
					c.cx0 = Genode::max(0, int(r.x)); c.cy0 = Genode::max(0, int(r.y)); c.cx1 = int(r.x + r.w) + 1; c.cy1 = int(r.y + r.h) + 1;
				}
				Scene::render_base(c, _sfonts, _sassets, _sstate, _shits);
				_scene_hash = hsh; _scene_page = page; _scene_valid = true;
			}
			Pixel *const scanout = _px;
			if (_back_px) _px = _back_px;        /* every draw below lands in the back buffer */
			Genode::memcpy(_px, _scene_px, size_t(_w) * size_t(_h) * 4);
			{
				Scene::Canvas c { (uint32_t *)_px, _w, _h };

				/* Cells from the first hosted one upwards: frame, then app content, in z-order */
				struct Ctx { Main *m; };
				Ctx ctx { this };
				Scene::render_top(c, _sfonts, _sassets, _sstate,
				                  [] (void *p, int i) {
				                      Main *m = static_cast<Ctx *>(p)->m;
				                      if (Cell_session *h = m->_gui_root.cells().at(i)) m->_blit_cell(i, h);
				                      if (i < MAX_APPS && m->_app_held[i]) m->_draw_held(i);
				                  }, &ctx);

				/* the hideable panels are redrawn every frame (cheap) and sit above all Cells */
				Scene::render_panels(c, _sfonts, _sassets, _sstate, _shits);
			}

			Surface<Pixel> surface(_px, Area(unsigned(_w), unsigned(_h)));
			if (_installer_mode) draw_installer(surface);
			else                 _draw_web_answer(surface);
			_draw_ai_response(surface);
			_draw_input_help(surface);
			if (_px != scanout) { Genode::memcpy(scanout, _px, size_t(_w) * size_t(_h) * 4); _px = scanout; }
			_clean_valid = (_back_px != nullptr);   /* the back buffer is now the frame without cursor */
			_greet_draw();
			_cursor();
			_fb.refresh(Rect(Point(0, 0), _fb.mode().area));
		}

		/* hover-reveal of the hideable panels (Plasma auto-hide semantics) */
		void _scene_pointer()
		{
			Scene::Map const m = Scene::map_for(_w, _h);
			int const px = _pointer_x, py = _pointer_y;
			bool const lv = _sstate.left.visible(), bv = _sstate.bottom.visible();
			bool const lh = _sstate.left.hovering, bh = _sstate.bottom.hovering;
			_sstate.left.hovering   = m.hit(_shits.left_grip, px, py)   || (lv && m.hit(_shits.left_panel, px, py));
			_sstate.bottom.hovering = m.hit(_shits.bottom_grip, px, py) || (bv && m.hit(Scene::TASKBAR_RECT, px, py));
			if (_sstate.menu_open)
				for (int i = 0; i < Scene::MAX_MENU; ++i)
					if (_shits.menu[i].w > 0 && m.hit(_shits.menu[i], px, py) && _sstate.menu_hover != i) { _sstate.menu_hover = i; _dirty = true; }
			if (lh != _sstate.left.hovering || bh != _sstate.bottom.hovering) _dirty = true;
		}

		/* returns true when the click was consumed by the scene chrome */
		bool _scene_click(int x, int y)
		{
			Scene::Map const m = Scene::map_for(_w, _h);

			/* the bottom bar and the HermOS menu lie above everything else */
			if (_sstate.menu_open) {
				bool const button = m.hit(_shits.bar_start, x, y);
				if (m.hit(_shits.menu_panel, x, y)) {
					for (int i = 0; i < Scene::MAX_MENU; ++i) if (_shits.menu[i].w > 0 && m.hit(_shits.menu[i], x, y)) { _menu_choose(i); break; }
					return true; }
				_menu_show(false);
				if (button || y < int(m.Y(Scene::TASKBAR_RECT.y))) return true;
			}
			if (_sstate.bottom.visible() && y >= int(m.Y(Scene::TASKBAR_RECT.y))) {
				if      (m.hit(_shits.bar_start,  x, y)) _menu_show(true);
				else if (m.hit(_shits.bar_screen, x, y)) _open_sys_page(4);
				else if (m.hit(_shits.bar_sound,  x, y)) _open_sys_page(5);
				else if (m.hit(_shits.bar_net,    x, y)) _open_sys_page(3);
				else if (m.hit(_shits.bar_clock,  x, y)) _open_program(8);
				else for (int i = 0; i < _sstate.bar_count; ++i) if (m.hit(_shits.bar[i], x, y)) { _bar_click(_sstate.bar[i].win); break; }
				_dirty = true; return true;
			}

			/* the right group: the pane's X hides it; the rail's Agents tile hides or reveals it */
			if (m.hit(_shits.pane_reveal, x, y)) { _sstate.right.toggle(); _dirty = true; return true; }
			if (m.hit(_shits.pane_close, x, y) && _sstate.right.visible()) { _sstate.right.toggle(); _dirty = true; return true; }
			if (m.hit(_shits.rail[0], x, y)) { _sstate.right.toggle(); _dirty = true; return true; }
			/* the other rail tiles: windows and pages */
			if (m.hit(_shits.rail[4], x, y)) { _open_sys_page(1); return true; }
			if (m.hit(_shits.rail[5], x, y)) { _open_sys_page(10); return true; }
			if (m.hit(_shits.rail[1], x, y)) { _show_system_cell(); _dirty = true; return true; }
			if (m.hit(_shits.rail[3], x, y)) {
				_show_system_cell(); _sstate.sys_page = 3; _fill_sys_page(); _dirty = true; return true; }
			if (m.hit(_shits.rail[2], x, y)) { _show_files();       _dirty = true; return true; }

			if (m.hit(_shits.hermes, x, y)) { _open_agents(); return true; }

			/* sidebar: start an app, or stop a running one */
			for (int i = 0; i < _sstate.app_count; ++i) {
				Scene::AppEntry const &a = _sstate.apps[i];
				if (!a.active && m.hit(_shits.app_play[i], x, y)) {
					if (a.kind == 0) _launch_app(APP_FILES);
					else if (a.kind == 1) _launch_app(APP_TERMINAL);
					else if (a.kind == 2) _open_installer();
					else if (a.kind >= 6) _open_program(a.kind);
					else if (a.kind == 5) {   /* W1: continue in the ask bar */
						_cpy(_prompt, sizeof _prompt, "https://");
						_prompt_len = 8;
						_bar_focused = true;
					}
					_dirty = true; return true;
				}
				if (a.active && a.slot >= 0 && m.hit(_shits.app_close[i], x, y)) {
					_win_open[a.slot] = false;
					_gui_root.close_cell(a.slot);
					_close_app(a.slot);
					_dirty = true; return true;
				}
			}

			/* the icon row, where no Cell lies over it */
			{
				bool covered = false;
				for (int i = 0; i < NUM_CELLS; ++i) if (_win_open[i] && _in_cell(i, x, y)) covered = true;
				if (!covered) for (int i = 0; i < _sstate.top_count; ++i)
				{
					int const kind = _sstate.top[i].kind;
					bool const held = _sstate.top[i].held;
					if (!m.hit(_shits.top[i], x, y)) continue;
					if (_sstate.top[i].second_row || held) _set_state(kind, RUNNING);
					if (!_sstate.top[i].second_row) _open_program(kind);
					return true;
				}
			}

			/* the Install button of the Welcome window */
			if (_payload_ok() && _win_open[0] && _app_kind[0] == APP_NONE) {
				Scene::Rect const r = Scene::welcome_install_rect(
					{ float(_win_x(0)), float(_win_y(0)), float(_cell_w(0)), float(_cell_h(0)) });
				if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h) { _open_installer(); return true; }
			}

			/* the System Cell's menu (all ten pages); only when it is the topmost Cell here */
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) {
				int const idx = _draw_order[oi];
				if (!_win_open[idx] || !_in_cell(idx, x, y)) continue;
				if (idx != 1 || _app_kind[1] != APP_NONE) break;
				Scene::WinRect const wr { float(_win_x(1)), float(_win_y(1)), float(_cell_w(1)), float(_cell_h(1)) };
				for (int k = 0; k < Scene::SYS_NAV; ++k) {
					Scene::Rect const r = Scene::system_nav_rect(wr, k);
					if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h) {
						_wifi_edit = false; _key_edit = false; _wish_edit = false;
						if (Scene::sys_nav_page[k] == Scene::SYS_PAGE_AGENTS) { _open_agents(); return true; }
						_sstate.sys_page = Scene::sys_nav_page[k]; _fill_sys_page(); _dirty = true; return true; }
				}
				if (_sstate.sys_page == 5 && _sstate.sound.works && _sound_mouse(x, y, true)) return true;
				/* Settings page: each row changes a value or opens its page */
				if (_sstate.sys_page == 10) {
					for (int i = 0; i < _sstate.page.row_count && i < 11; ++i) {
						Scene::Rect const r = Scene::system_row_rect(wr, i);
						if (!(float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h)) continue;
						_settings_click(_set_row[i]);
						return true;
					}
				}
				/* Users page: the keyboard row switches to the next layout */
				if (_sstate.sys_page == 6 && _kbd_row >= 0) {
					Scene::Rect const r = Scene::system_row_rect(wr, _kbd_row);
					if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h) {
						_keyboard_select(1); _settings_save();
						_fill_sys_page(); return true;
					}
				}
				/* Updates page: the one action that is possible now */
				if (_sstate.sys_page == 7 && _upd_row >= 0) {
					Scene::Rect const r = Scene::system_row_rect(wr, _upd_row);
					if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h) {
						_upd_click(); _fill_sys_page(); _dirty = true; return true;
					}
				}
				if (_sstate.sys_page == 7 && _two_row >= 0) {
					Scene::Rect const r = Scene::system_row_rect(wr, _two_row);
					if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h) {
						_two_click(); _fill_sys_page(); _dirty = true; return true;
					}
				}
				if (_sstate.sys_page == Scene::SYS_PAGE_AGENTS)
					for (int i = 0; i < _sstate.page.row_count && i < 11; ++i) {
						Scene::Rect const r = Scene::system_row_rect(wr, i);
						if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h && _agents_click(i)) {
							_bar_focused = false; _fill_sys_page(); _dirty = true; return true; }
					}
				if (_sstate.sys_page == Scene::SYS_PAGE_LOOK)
					for (int i = 0; i < _sstate.page.row_count && i < 11; ++i) {
						Scene::Rect const r = Scene::system_row_rect(wr, i);
						if (float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h && _look_click(i)) {
							_fill_sys_page(); _dirty = true; return true; }
					}
				/* AI page: who answers, the keys, the test */
				if (_sstate.sys_page == Scene::SYS_PAGE_AI) {
					auto on = [&] (int row) {
						if (row < 0) return false;
						Scene::Rect const r = Scene::system_row_rect(wr, row);
						return float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h; };
					bool hit = true;
					if      (on(_ai_who_row))  { _key_edit = false; _wipe(_key_buf, sizeof _key_buf); _key_buf_len = 0; _ai_next(); }
					else if (on(_ai_test_row)) _ai_test_start();
					else {
						hit = false;
						for (int i = 0; i < Ai::COUNT; ++i) if (on(_ai_row[i])) {
							bool const wrong = _ai == i && _ai_result[0] && !_ai_tested_ok;   /* refused: correct it, not all over again */
							_key_for = i; _key_edit = true; _key_shown = false; _wipe(_key_buf, sizeof _key_buf); _key_buf_len = 0;
							if (wrong) { _cpy(_key_buf, sizeof _key_buf, _keys[i]); _key_buf_len = unsigned(Genode::strlen(_key_buf)); }
							_bar_focused = false; hit = true;
						}
					}
					if (hit) { _fill_sys_page(); _dirty = true; return true; }
				}
				/* Network page: a network row joins it (asking for the passphrase first) */
				if (_sstate.sys_page == 3 && _wifi_enabled) {
					for (int i = 0; i < _sstate.page.row_count && i < 11; ++i) {
						if (_row_ap[i] < 0) continue;
						Scene::Rect const r = Scene::system_row_rect(wr, i);
						if (!(float(x) >= r.x && float(x) < r.x + r.w && float(y) >= r.y && float(y) < r.y + r.h)) continue;
						_wifi_from_settings = false; _wifi_try = 0; _wifi_try_at = 0;
						if (_row_ap[i] == 100) { _wifi_edit = false; _wifi_report(_radio, "", "", ""); }
						else {
							Wifi_ap const &a = _aps[_row_ap[i]];
							if (!Genode::strcmp(a.prot, "NONE")) { _wifi_edit = false; _wifi_report(a.radio, a.ssid, "NONE", ""); }
							else {
								_wifi_edit_ap = a; _wifi_edit = true;
								_wipe(_wifi_pass, sizeof _wifi_pass); _wifi_pass_len = 0;
								if (_bar_focused) _bar_focused = false;
							}
						}
						_fill_sys_page(); _dirty = true; return true;
					}
				}
				break;
			}

			/* window control buttons, topmost window under the pointer first */
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) {
				int const idx = _draw_order[oi];
				if (!_win_open[idx] || !_in_cell(idx, x, y)) continue;
				int const k = _ctrl_at(idx, x, y);
				if (k >= 0) {
					if (k == Scene::CTRL_HOLD) {
						_app_held[idx] = !_app_held[idx];
						log("HermOS cell ", idx, _app_held[idx] ? " on hold" : " continues");
						_emit_hold();
					} else if (k == Scene::CTRL_CLOSE || k == Scene::CTRL_STOP) {
						_win_open[idx] = false;
						_gui_root.close_cell(idx);
						_close_app(idx);
						log("HermOS cell ", idx, " closed: session destroyed, quota returned");
					} else if (k == Scene::CTRL_MIN) {
						_win_open[idx] = false; _win_min[idx] = true;
						log("HermOS cell ", idx, " minimized");
					} else if (k == Scene::CTRL_MAX) {
						/* a second press puts the Cell back where it was (hosted Cells have no undo control) */
						if (_maxed[idx]) {
							_geom[idx] = _pre_max[idx]; _maxed[idx] = false;
							log("HermOS cell ", idx, " restored");
						} else {
							_pre_max[idx] = _geom[idx]; _maxed[idx] = true;
							_geom[idx] = _work_area();
							log("HermOS cell ", idx, " maximized (client area)");
						}
					} else {   /* undo: back to the theme slot */
						log("HermOS cell ", idx, " restore");
						_handle_theme();
					}
					_dirty = true;
					return true;
				}
				break;
			}

			/* the left launcher dock */
			if (_sstate.left.visible()) {
				for (int k = 0; k < _shits.launcher_count; ++k) {
					if (!m.hit(_shits.launcher[k], x, y)) continue;
					switch (k) {
					case 0: _launch_app(APP_FILES);    break;
					case 1: _launch_app(APP_TERMINAL); break;
					default: _open_installer();        break;
					}
					_dirty = true;
					return true;
				}
			}

			/* grips: click a hidden panel's tab to show it */
			if (!_sstate.left.visible() && m.hit(_shits.left_grip, x, y))     { _sstate.left.toggle();   _dirty = true; return true; }
			if (!_sstate.bottom.visible() && m.hit(_shits.bottom_grip, x, y)) { _sstate.bottom.toggle(); _dirty = true; return true; }

			/* the single search field */
			if (_top_cell(x, y) < 0 && m.hit(Scene::search_rect(_sstate), x, y)) {
				_bar_focused = true; _dirty = true;
				log("HermOS search field focused");
				return true;
			}
			if (_bar_focused) { _bar_focused = false; _dirty = true; }
			return false;
		}

		void _handle_render()
		{
			if (!_render_front_cell()) _render();
		}

		/*
		 * A film or a clock changes one program's picture 30 times a second. If that program is in
		 * front and nothing lies over it, only its area is drawn; the frame, the other windows and the
		 * panels stay as they are. false: the whole picture has to be drawn.
		 */
		bool _render_front_cell()
		{
			int fresh = -1; bool several = false;
			for (int i = 0; i < NUM_CELLS; ++i) {
				Cell_session *const h = _gui_root.cells().at(i);
				bool f = h && h->take_fresh_picture();
				bool popups = false;
				_gui_root.cells().for_each_popup(i, [&] (Cell_session &) { popups = true; });
				if (popups) several = true;
				if (f) { if (fresh >= 0) several = true; fresh = i; }
			}
			if (fresh < 0 || several || _dirty || !_clean_valid || !_back_px || !_scene_ready || _server_mode || _installer_mode
			 || !_input_seen || _drag_mode != DRAG_NONE || _sstate.menu_open || _web_open || _ai_waiting || _ai_response.length() > 1
			 || !_win_open[fresh] || (fresh < MAX_APPS && _app_held[fresh])) return false;
			for (int oi = NUM_CELLS - 1; oi >= 0; --oi) {
				int const i = _draw_order[oi];
				if (!_win_open[i]) continue;
				if (i != fresh) return false;
				break;
			}
			auto still = [] (Scene::Panel const &p) { return p.t <= 0.001f || p.t >= 0.999f; };
			if (!still(_sstate.left) || !still(_sstate.right) || !still(_sstate.bottom) || _sstate.left.t > 0.5f) return false;
			int const x0 = _max2(0, _win_x(fresh)), y0 = _max2(0, _win_y(fresh)),
			          x1 = _min2(_w - _sb_w_live(), _win_x(fresh) + _cell_w(fresh)), y1 = _min2(_h, _win_y(fresh) + _cell_h(fresh));
			if (_win_x(fresh) + _cell_w(fresh) > x1 || x1 <= x0 || y1 <= y0) return false;     /* under the rail */
			if (_sstate.bottom.visible() && y1 > int(Scene::map_for(_w, _h).Y(Scene::TASKBAR_RECT.y))) return false;   /* under the bar */

			/* the two reveal grips lie over the windows: keep their few pixels */
			Scene::Map const m = Scene::map_for(_w, _h);
			struct Keep { int x, y, w, h; uint32_t px[2600]; };
			static Keep keep[2];
			keep[0] = { 0, int(m.Y(243)), int(9*m.k) + 1, int(84*m.k) + 2, { } };
			keep[1] = { int(m.X(Scene::DW/2 - 27)), int(m.Y(Scene::DH - 14)), int(54*m.k) + 2, int(8*m.k) + 2, { } };
			auto each = [&] (auto const &fn) {
				for (Keep &k : keep) for (int y = 0; y < k.h; ++y) for (int x = 0; x < k.w; ++x) {
					int const X = k.x + x, Y = k.y + y; unsigned const n = unsigned(y*k.w + x);
					if (X >= 0 && Y >= 0 && X < _w && Y < _h && n < 2600) fn(k.px[n], ((uint32_t *)_back_px)[Y*_w + X]); } };
			each([] (uint32_t &store, uint32_t &pixel) { store = pixel; });

			Pixel *const scanout = _px;
			_px = _back_px;
			_blit_cell(fresh, _gui_root.cells().at(fresh));
			_px = scanout;
			each([] (uint32_t &store, uint32_t &pixel) { pixel = store; });

			/* with the pointer's old place, which is drawn again */
			for (int y = y0; y < y1; ++y)
				Genode::memcpy(_px + size_t(y)*size_t(_w) + x0, _back_px + size_t(y)*size_t(_w) + x0, size_t(x1 - x0) * 4);
			_move_cursor();
			_fb.refresh(Rect(Point(x0, y0), Area(unsigned(x1 - x0), unsigned(y1 - y0))));
			return true;
		}

		void _handle_timer()
		{
			_wifi_retry();
			/* drive the installer's format + copy while installing */
			if (_installer_mode && _install_phase != INST_IDLE && _install_phase != INST_DONE && _install_phase != INST_FAILED) {
				_install_tick();
				_render();
				_dirty = false;
			} else {
				/* (from V4) anything that set the dirty flag outside an input event (app output, an AI
				 * reply, a theme change) is drawn on the next tick, not on the next click */
				if (_dirty) { _render(); _dirty = false; }
				if (_scene_ready) {
					/* Plasma-style panel reveal animation */
					/* advance by the real elapsed time, not by the tick count, so the
					 * reveal always takes ~240 ms however slow the frames are */
					unsigned long const now = _timer.elapsed_ms();
					float dt = _last_tick_ms ? float(now - _last_tick_ms) : 16.0f;
					_last_tick_ms = now;
					if (dt > 250.0f) dt = 250.0f;
					if (dt < 1.0f)   dt = 1.0f;
					bool moved = _sstate.left.update(dt);
					moved = _sstate.bottom.update(dt) || moved;
					moved = _sstate.right.update(dt)  || moved;
					if (moved) { _render(); _dirty = false; }
				} else {
					/* re-render while the bottom panel is mid-slide */
					int const target = _bottom_panel_visible ? (_h - _panel_h) : _h;
					if (_panel_y != target) { _render(); _dirty = false; }
				}
			}
			/* a question that nobody can answer: the agent knows HermOS itself, the rest needs MyKee */
			if (_ai_waiting && _timer.elapsed_ms() - _ai_since > 3000 && (_service_asleep(12) || _service_asleep(14))) {
				_ai_waiting = false;
				(void)_ui_intent.generate([&] (Generator &) { });   /* taken back: not answered at the next start */
			}
			if (_agent_pause && !--_agent_pause) _emit_services();
			if (_volume_changed && _timer.elapsed_ms() - _volume_changed > 1500) { _volume_changed = 0; _settings_save(); }
			_test_tick();
			_power_tick();
			_greet_tick();
			if (!_input_seen && ++_input_ticks == NO_INPUT_TICKS) _dirty = true;
			_timer.trigger_once(16 * 1000);   /* re-arm the next tick */
		}

		/* map a theme slot id ("0".."5") to the slot index */
		static int _cell_index(char const *id)
		{
			int v = 0;
			char const *p = id;
			while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); ++p; }
			return (v >= 0 && v < NUM_CELLS) ? v : -1;
		}

		/* parse a "r,g,b,a" color string into its components */
		static void _parse_color(char const *s, uint8_t &r, uint8_t &g, uint8_t &b, unsigned &a)
		{
			int vals[4] = { 0, 0, 0, 255 };
			int n = 0;
			char const *p = s;
			while (*p && n < 4) {
				int v = 0;
				while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); ++p; }
				vals[n++] = v;
				while (*p && *p != ',') ++p;
				if (*p == ',') ++p;
			}
			r = (uint8_t)vals[0]; g = (uint8_t)vals[1];
			b = (uint8_t)vals[2]; a = (unsigned)vals[3];
		}

		/* consume the theme_state ROM: parse the colors + the SLOT layout
		 * (x, y, w, h, chamfer) and apply them to the slot geometry.
		 * The builder is a dumb compositor: it knows slots, not apps.
		 * Uses the modern with_optional_sub_node API: the deprecated
		 * sub_node(char const *) double-raises on missing nodes (Guard
		 * destructor) and would abort the component. */
		void _handle_theme()
		{
			_theme_state->update();
			Node const theme_state = _theme_state->node();

			theme_state.with_optional_sub_node("theme", [&] (Node const &theme) {

				theme.with_optional_sub_node("colors", [&] (Node const &colors) {
					_parse_color(colors.attribute_value("glass",    String<32>("13,18,30,220")).string(),
					             _glass_r,    _glass_g,    _glass_b,    _glass_a);
					_parse_color(colors.attribute_value("active",   String<32>("254,186,121,255")).string(),
					             _active_r,   _active_g,   _active_b,   _active_a);
					_parse_color(colors.attribute_value("inactive", String<32>("252,252,253,255")).string(),
					             _inactive_r, _inactive_g, _inactive_b, _inactive_a);
					_parse_color(colors.attribute_value("paused", String<32>("150,150,150,255")).string(),
					             _paused_r,   _paused_g,   _paused_b,   _paused_a);
					});

					/* Step 4: the cell-icon paths from the theme */
					theme.with_optional_sub_node("icons", [&] (Node const &icons) {
						_copy_icon_path(_icon_close,
						                icons.attribute_value("close",    String<64>("")).string());
						_copy_icon_path(_icon_minimize,
						                icons.attribute_value("minimize", String<64>("")).string());
						_copy_icon_path(_icon_mic,
						                icons.attribute_value("mic",      String<64>("")).string());
						_copy_icon_path(_icon_pause,
						                icons.attribute_value("pause",    String<64>("")).string());
					});

					/* Step 4: load the icon PNGs from those paths */
					_load_theme_icon(_icon_close,    _ti_close);
					_load_theme_icon(_icon_minimize, _ti_minimize);
					_load_theme_icon(_icon_mic,      _ti_mic);
					_load_theme_icon(_icon_pause,    _ti_pause);

				theme.with_optional_sub_node("layout", [&] (Node const &layout) {
					layout.for_each_sub_node("slot", [&] (Node const &slot) {
						String<16> const id = slot.attribute_value("id", String<16>(""));
						int const i = _cell_index(id.string());
						if (i < 0 || i >= NUM_CELLS) return;
						/* a maximized Cell stays maximized; the theme slot is where it is restored to */
						Cell_geom &g = _maxed[i] ? _pre_max[i] : _geom[i];
						g.x = (int)slot.attribute_value("x", 0UL);
						g.y = (int)slot.attribute_value("y", 0UL);
						g.w = (int)slot.attribute_value("w", 0UL);
						g.h = (int)slot.attribute_value("h", 0UL);
						_chamfer[i] = (int)slot.attribute_value("chamfer", 15UL);
					});
				});

				/* the sidebar rectangle (absolute pixels from the theme) */
				theme.with_optional_sub_node("sidebar", [&] (Node const &sb) {
					_sb_x = (int)sb.attribute_value("x", (unsigned long)_sb_x);
					_sb_y = (int)sb.attribute_value("y", (unsigned long)_sb_y);
					_sb_w = (int)sb.attribute_value("w", (unsigned long)_sb_w);
					_sb_h = (int)sb.attribute_value("h", (unsigned long)_sb_h);
				});

				theme.with_optional_sub_node("appcell", [&] (Node const &n) {
					_appcell.x = (int)n.attribute_value("x", 0UL);  _appcell.y = (int)n.attribute_value("y", 0UL);
					_appcell.w = (int)n.attribute_value("w", 0UL);  _appcell.h = (int)n.attribute_value("h", 0UL);
					_appcell.cascade = (int)n.attribute_value("cascade", 0UL);
					_appcell.valid = _appcell.w > 0 && _appcell.h > 0;
				});

				/* Shiro Command Bar style (canvas pixels, computed by the theme engine) */
				theme.with_optional_sub_node("commandbar", [&] (Node const &n) {
					Scene::CmdBar &b = _sstate.cmdbar;
					auto f = [&] (char const *k) { return float(n.attribute_value(k, 0UL)); };
					b.x = f("x"); b.y = f("y"); b.w = f("w"); b.font = f("font");
					b.pad_x = f("pad_x"); b.pad_y = f("pad_y"); b.spacing = f("spacing");
					b.tip = f("tip"); b.greet_font = f("greet_font"); b.sub_font = f("sub_font");
					b.valid = b.w > 0 && b.font > 0;
					_scene_valid = false;
				});

				/* Cell frame look (theme.hid `+ frame`): lengths arrive in tenths of a screen pixel */
				theme.with_optional_sub_node("frame", [&] (Node const &n) {
					Scene::FrameStyle &fs = _sstate.frame;
					float const to_design = float(Scene::DH) / (10.0f * float(_h));
					auto len = [&] (char const *k, float dflt) {
						unsigned long const v = n.attribute_value(k, 0UL);
						return v ? float(v) * to_design : dflt; };
					auto col = [&] (char const *k, Scene::Rgba dflt, float alpha) {
						String<16> const v = n.attribute_value(k, String<16>(""));
						int c[3] { 0, 0, 0 }; int idx = 0; bool ok = false;
						for (char const *p = v.string(); *p && idx < 3; ++p) {
							if (*p >= '0' && *p <= '9') { c[idx] = c[idx] * 10 + (*p - '0'); ok = true; }
							else if (*p == ',') ++idx;
						}
						return ok && idx == 2 ? Scene::Rgba { float(c[0]), float(c[1]), float(c[2]), alpha } : dflt; };
					fs.border       = len("border",       fs.border);
					fs.glow_reach   = len("glow_reach",   fs.glow_reach);
					fs.glow_sigma   = len("glow_sigma",   fs.glow_sigma);
					fs.shadow_reach = len("shadow_reach", fs.shadow_reach);
					fs.shadow_sigma = len("shadow_sigma", fs.shadow_sigma);
					fs.bloom_reach  = len("bloom_reach",  fs.bloom_reach);
					fs.bloom_sigma  = len("bloom_sigma",  fs.bloom_sigma);
					fs.bezel        = len("bezel",        fs.bezel);
					fs.bloom_alpha  = float(n.attribute_value("bloom_alpha", 85UL)) / 100.0f;
					fs.bezel_alpha  = float(n.attribute_value("bezel_alpha", 80UL)) / 100.0f;
					fs.core         = col("core", fs.core, 1.0f);
					fs.glow     = col("glow",     fs.glow,     float(n.attribute_value("glow_alpha",   58UL)) / 100.0f);
					fs.shadow   = Scene::Rgba { 0, 0, 0,       float(n.attribute_value("shadow_alpha", 38UL)) / 100.0f };
					fs.active_a = col("active_a", fs.active_a, 1.0f);
					fs.active_b = col("active_b", fs.active_b, 1.0f);
					fs.carbon_a = col("carbon_a", fs.carbon_a, 1.0f);
					fs.carbon_b = col("carbon_b", fs.carbon_b, 1.0f);
					_scene_valid = false;
				});

				/* OS-wide ink (theme.hid `+ ink`) */
				theme.with_optional_sub_node("ink", [&] (Node const &n) {
					Scene::Ink &ink = _sstate.ink;
					auto col = [&] (char const *k, Scene::Rgba dflt) {
						String<16> const v = n.attribute_value(k, String<16>(""));
						int c[3] { 0, 0, 0 }; int idx = 0; bool ok = false;
						for (char const *p = v.string(); *p && idx < 3; ++p) {
							if (*p >= '0' && *p <= '9') { c[idx] = c[idx] * 10 + (*p - '0'); ok = true; }
							else if (*p == ',') ++idx;
						}
						return ok && idx == 2 ? Scene::Rgba { float(c[0]), float(c[1]), float(c[2]), 1.0f } : dflt; };
					ink.accent      = col("accent",      ink.accent);
					ink.carbon      = col("carbon",      ink.carbon);
					ink.carbon_text = col("carbon_text", ink.carbon_text);
					ink.dim         = float(n.attribute_value("carbon_dim", 40UL)) / 100.0f;
					_scene_valid = false;
				});

				_theme_frame = _sstate.frame;
				_look_apply();

				/* Plasma-style panels: visibility mode + thickness (design px) */
				theme.with_optional_sub_node("panels", [&] (Node const &panels) {
					auto apply = [&] (Scene::Panel &pn, Node const &n) {
						String<16> const m = n.attribute_value("mode", String<16>("visible"));
						if      (m == "hidden")   pn.mode = Scene::Visibility::Hidden;
						else if (m == "autohide") pn.mode = Scene::Visibility::AutoHide;
						else                      pn.mode = Scene::Visibility::AlwaysVisible;
						pn.thickness = float(n.attribute_value("size", (unsigned long)pn.thickness));
					};
					panels.with_optional_sub_node("left",   [&] (Node const &n) { apply(_sstate.left,   n); });
					panels.with_optional_sub_node("bottom", [&] (Node const &n) { apply(_sstate.bottom, n); });
					panels.with_optional_sub_node("right",  [&] (Node const &n) {
						apply(_sstate.right, n);
						_sstate.right_slim = float(n.attribute_value("slim", (unsigned long)_sstate.right_slim));
						_sstate.right_rail = float(n.attribute_value("rail", (unsigned long)_sstate.right_rail));
					});
					_sstate.left.t   = _sstate.left.wants_shown()   ? 1.0f : 0.0f;
					_sstate.bottom.t = _sstate.bottom.wants_shown() ? 1.0f : 0.0f;
					_sstate.right.t  = _sstate.right.wants_shown()  ? 1.0f : 0.0f;
				});

				/* Step 3: the normalized snap slots (quick tiling) */
				_snap_count = 0;
				theme.with_optional_sub_node("snaps", [&] (Node const &snaps) {
					snaps.for_each_sub_node("snap", [&] (Node const &snap) {
						if (_snap_count >= MAX_SNAPS) return;
						Snap_def &s = _snaps[_snap_count];
						s.valid = true;
						char const *sid = snap.attribute_value("id", String<16>("")).string();
						size_t const sl = Genode::strlen(sid);
						size_t const cp = sl < 15 ? sl : 15;
						Genode::memcpy(s.id, sid, cp);
						s.id[cp] = 0;
						s.x_pct = (int)snap.attribute_value("x", 0L);
						s.w_pct = (int)snap.attribute_value("w", 0L);
						++_snap_count;
					});
				});

				/* the scene takes the exact slot rectangles from the theme;
				 * only the legacy renderer uses the fixed 3x2 tile grid */
				if (!_scene_ready) _compute_grid();

			log("HermOS theme applied: sidebar=(", _sb_x, ",", _sb_y, " ", _sb_w, "x", _sb_h, ")");
			log("HermOS theme applied: cell0=(", _geom[0].x, ",", _geom[0].y,
				    " ", _geom[0].w, "x", _geom[0].h, ") chamfer=", _chamfer[0],
				    " glass=", (int)_glass_r, ",", (int)_glass_g, ",", (int)_glass_b,
				    " active=", (int)_active_r, ",", (int)_active_g, ",", (int)_active_b);
			});

			_dirty = true;
			_render();
			}

		/* consume the bottom_dock's dock_state report:
		 * <dock_state visible="..." height="..."/> (root attributes) */
		void _handle_dock()
		{
			_dock_state_rom.update();
			try {
				Genode::Node dock = _dock_state_rom.node();
				bool visible = dock.attribute_value("visible", false);
				int height = (int)dock.attribute_value("height", 0UL);

				/* calculate the Y offset (shift cells up while visible) */
				_dock_y_offset = visible ? height : 0;

				log("HermOS dock_state: visible=", visible,
				    " offset=", _dock_y_offset);

				/* trigger the redraw so the shift appears immediately */
				_render();
			} catch (...) {
				/* the report content is not ready yet */
				_dock_y_offset = 0;
			}
		}

		/* draw the Agents & Workers content over the composited sidebar panel */
		void _draw_sidebar_content(Surface<Pixel> &s)
		{
			int const sx = _sb_x, sy = _sb_y, sw = _sb_w, sh = _sb_h;
			if (sw < 40 || sh < 80) return;

			_text(s, sx + 16, sy + 24, 15.0f, _white(), "Agents & Workers");

			_text(s, sx + 16, sy + 56, 11.0f, _muted(), "Fonts are missing: simple view");
		}

		/* Step 5b: composite the agents_sidebar framebuffer at the theme's
		 * <sidebar> rectangle, BEHIND the floating cells (lower z-order) */
		void _blit_sidebar()
		{
			Cell_session *sb = _gui_root.sidebar();
			if (!sb || !sb->fb_valid()) return;
			if (_sb_w < 1 || _sb_h < 1) return;

			int const sw = _min2(sb->fb_w(), _sb_w);
			int const sh = _min2(sb->fb_h(), _sb_h);

			Pixel const *src = sb->fb_pixels();
			for (int y = 0; y < sh; ++y) {
				int const dy = _sb_y + y;
				if (dy < 0 || dy >= _h) continue;
				for (int x = 0; x < sw; ++x) {
					int const dx = _sb_x + x;
					if (dx < 0 || dx >= _w) continue;
					_px[dy * _w + dx] = src[y * sb->fb_w() + x];
				}
			}
		}

		/*
		 * Real-hardware help: when no keyboard or mouse event arrived within about a minute,
		 * the desktop shows the input and driver messages it has (log_tap), because a laptop
		 * has no serial console (ACEMAGIC N97, V11, 2026-12-25: no input at all).
		 */
		bool     _input_seen  = false;
		unsigned _input_ticks = 0;
		enum { NO_INPUT_TICKS = 60 * 1000 / 16 };

		void _draw_input_help(Surface<Pixel> &surface)
		{
			if (_input_seen || _input_ticks < NO_INPUT_TICKS) return;
			enum { ROW = 20, PAD = 16 };
			int const pw = _w - 80 < 900 ? _w - 80 : 900;
			int const px = (_w - pw) / 2, py = 24;
			int const n  = _drv_log_count;
			int const ph = 2 * PAD + (3 + (n ? n : 1)) * ROW;
			_fill_rrect_glass(px, py, pw, ph, 12, 18, 20, 24, 245);
			_stroke_rrect(px, py, pw, ph, 12, _accent_r, _accent_g, _accent_b);
			_draw_text(surface, px + PAD, py + PAD, _solar(),
			           "No keyboard or mouse input has reached HermOS.");
			_draw_text(surface, px + PAD, py + PAD + ROW, _muted(),
			           "Driver messages (please take a photo of this panel):");
			if (!n)
				_draw_text(surface, px + PAD, py + PAD + 3 * ROW, _white(), "(no driver messages yet)");
			for (int k = 0; k < n; ++k)
				_draw_text(surface, px + PAD, py + PAD + (3 + k) * ROW, _white(), _drv_log[k]);
		}

		void _handle_input()
		{
			_input.for_each_event([&] (Input::Event const &ev) {
				if (!_input_seen) { _input_seen = true; _dirty = true; }

				ev.handle_absolute_motion([&] (int x, int y) {
					_pointer_x = x * (_w - 1) / 32767;
					_pointer_y = y * (_h - 1) / 32767;
					if (_scene_ready) _pointer_moved = true; else _dirty = true;
				});

				ev.handle_relative_motion([&] (int x, int y) {
					_pointer_x += x;
					_pointer_y += y;
					if (_pointer_x < 0) _pointer_x = 0;
					if (_pointer_y < 0) _pointer_y = 0;
					if (_pointer_x >= _w) _pointer_x = _w - 1;
					if (_pointer_y >= _h) _pointer_y = _h - 1;
					if (_scene_ready) _pointer_moved = true; else _dirty = true;
				});

				/* apply an active drag/resize to the pointer's new position */
				_drag_to(_pointer_x, _pointer_y);
				if (_sstate.sound.held >= 0) (void)_sound_mouse(_pointer_x, _pointer_y, false);

				/* bottom panel: show when the cursor reaches the bottom edge,
				 * hide when it leaves the panel area */
				if (_scene_ready) _scene_pointer();
				else if (_pointer_y >= _h - 10) _bottom_panel_visible = true;
				else if (_pointer_y < _h - _panel_h) _bottom_panel_visible = false;

				/* a shortcut belongs to the desktop: the app must not also receive its keys */
				bool shortcut_consumed = false;

				ev.handle_release([&] (Input::Keycode key) {
					if (key == Input::BTN_LEFT) { _sound_release(); _drag_end(); }
					if (key == Input::KEY_LEFTMETA || key == Input::KEY_RIGHTMETA) {
						_meta_down = false;
						shortcut_consumed = true;
						if (_meta_alone && _scene_ready && !_installer_mode) _menu_show(!_sstate.menu_open);
						_meta_alone = false;
					}
				});

				ev.handle_press([&] (Input::Keycode key, Input::Codepoint cp) {
					if (_audio_enabled() && (key == Input::KEY_VOLUMEUP || key == Input::KEY_VOLUMEDOWN)) {
						_volume_key(key == Input::KEY_VOLUMEUP ? 5 : -5);
						return;
					}
					if (key == Input::KEY_LEFTMETA || key == Input::KEY_RIGHTMETA) {
						_meta_down = true; _meta_alone = true;
						shortcut_consumed = true;
						return;
					}
					_meta_alone = false;
					if (_sstate.menu_open && !_meta_down && key != Input::BTN_LEFT) { shortcut_consumed = true; _menu_key(key); return; }
					if (_meta_down) {
						_meta_down = false;   /* consumed */
						shortcut_consumed = true;
						if (cp.valid() && cp.value == 'a') key = Input::KEY_A;        /* AZERTY: A and Q are swapped */
						else if (key == Input::KEY_A)      key = Input::KEY_UNKNOWN;
						switch (key) {
						case Input::KEY_L:        _sstate.left.toggle();   _dirty = true; return;
						case Input::KEY_B:        _sstate.bottom.toggle(); _dirty = true; return;
						case Input::KEY_A:        _sstate.right.toggle();  _dirty = true; return;   /* Agents & Workers */
						case Input::KEY_K:        _kill_focused();         return;                  /* Kill Mode */
						case Input::KEY_D:        _toggle_show_desktop();  _dirty = true; return;   /* hide/show all Cells */
						case Input::KEY_T:        _toggle_tile();  return;
						case Input::KEY_LEFT:     _quick_tile(0);  return;
						case Input::KEY_RIGHT:    _quick_tile(1);  return;
						case Input::KEY_UP:       _quick_tile(2);  return;
						case Input::KEY_DOWN:     _quick_tile(3);  return;
						case Input::KEY_HOME:     _quick_tile(4);  return;
						case Input::KEY_PAGEUP:   _quick_tile(5);  return;
						case Input::KEY_END:      _quick_tile(6);  return;
						case Input::KEY_PAGEDOWN: _quick_tile(7);  return;
						case Input::KEY_F:        _quick_tile(8);  return;
						case Input::KEY_R:        _quick_tile(9);  return;
						default: shortcut_consumed = false; break;   /* not ours: the app gets it */
						}
					}
					if (key == Input::BTN_LEFT) {
						if (_click(_pointer_x, _pointer_y)) shortcut_consumed = true;
					} else if (key == Input::KEY_ESC && _bar_focused && (_web_open || _ai_response.length() > 1)) {
						_web_open = false; _ai_response = Genode::String<2048>(); _dirty = true;
					} else if (_wish_edit && _sstate.sys_page == Scene::SYS_PAGE_AGENTS && _typing_in_system()) {
						shortcut_consumed = true;
						_wish_key(key, cp);
						_fill_sys_page(); _dirty = true;
					} else if (_key_edit && _sstate.sys_page == Scene::SYS_PAGE_AI && _typing_in_system()) {
						shortcut_consumed = true;   /* the key never reaches an app */
						if (key == Input::KEY_ENTER) {
							if (_key_buf_len >= 16) {
								_key_edit = false;
								_cpy(_keys[_key_for], sizeof _keys[0], _key_buf);
								_wipe(_key_buf, sizeof _key_buf); _key_buf_len = 0;
								bool const other = _ai != _key_for;
								_ai = _key_for;   /* whoever types a key wants this AI */
								_ai_changed(); _ai_test_start(); if (other) _greet_start();
							} else if (!_key_buf_len) {
								_key_edit = false; _wipe(_keys[_key_for], sizeof _keys[0]);
								bool const other = _ai == _key_for;
								if (other) _ai = -1;
								_ai_changed(); if (other) _greet_start();
							}
						} else if (key == Input::KEY_ESC) {
							_key_edit = false; _wipe(_key_buf, sizeof _key_buf); _key_buf_len = 0;
						} else if (key == Input::KEY_TAB) {
							_key_shown = !_key_shown;
						} else if (key == Input::KEY_BACKSPACE) {
							if (_key_buf_len > 0) _key_buf[--_key_buf_len] = 0;
						} else if (cp.valid()) {
							unsigned const v = cp.value;
							bool const ok = (v >= 'a' && v <= 'z') || (v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')
							             || v == '-' || v == '_' || v == '.';
							if (ok && _key_buf_len + 1 < sizeof _key_buf) {
								_key_buf[_key_buf_len++] = char(v); _key_buf[_key_buf_len] = 0; }
						}
						_fill_sys_page(); _dirty = true;
					} else if (_wifi_edit && _sstate.sys_page == 3 && _typing_in_system()) {
						shortcut_consumed = true;   /* the passphrase never reaches an app */
						if (key == Input::KEY_ENTER && _wifi_pass_len < 8) {
							/* WPA passphrases have 8 to 63 characters */
						} else if (key == Input::KEY_ENTER) {
							_wifi_edit = false;
							_wifi_report(_wifi_edit_ap.radio, _wifi_edit_ap.ssid, _wifi_edit_ap.prot, _wifi_pass);
							_wipe(_wifi_pass, sizeof _wifi_pass); _wifi_pass_len = 0;
						} else if (key == Input::KEY_ESC) {
							_wifi_edit = false;
							_wipe(_wifi_pass, sizeof _wifi_pass); _wifi_pass_len = 0;
						} else if (key == Input::KEY_BACKSPACE) {
							if (_wifi_pass_len > 0) _wifi_pass[--_wifi_pass_len] = 0;
						} else if (cp.valid()) {
							unsigned const v = cp.value;
							if (v >= 32 && v < 127 && _wifi_pass_len < 63) {
								_wifi_pass[_wifi_pass_len++] = char(v);
								_wifi_pass[_wifi_pass_len] = 0;
							}
						}
						_fill_sys_page(); _dirty = true;
					} else if (_bar_focused) {
						if (key == Input::KEY_ENTER) {
							_submit_prompt();
						} else if (key == Input::KEY_BACKSPACE) {
							if (_prompt_len > 0) _prompt[--_prompt_len] = 0;
							_dirty = true;
						} else if (cp.valid()) {
							unsigned const v = cp.value;
							if (v >= 32 && v < 127 && _prompt_len < 255) {
								_prompt[_prompt_len++] = char(v);
								_prompt[_prompt_len] = 0;
								_dirty = true;
							}
						}
					} else {
						log("HermOS key press: ", Input::key_name(key));
					}
				});

				/* forward the event into the hosted Cell (if any) */
				if (!shortcut_consumed) _forward_input(ev);
			});

			if (_dirty) { _render(); _dirty = false; }
			else if (_pointer_moved) { _pointer_moved = false; _move_cursor(); }
		}

		Main(Env &env) : _env(env)
		{
			Framebuffer::Mode const mode = _fb.mode();
			_w = int(mode.area.w);
			_h = int(mode.area.h);
			_panel_y = _h;   /* bottom panel starts hidden (off-screen) */
			_fb.mode_sigh(_fb_mode_sigh);

			/* publish the exact screen dimensions for the theme engine */
			_screen_state.enabled(true);
			(void)_screen_state.generate([&] (Generator &g) {
				g.attribute("width",  _w);
				g.attribute("height", _h);
			});
			log("HermOS screen_state published: ", _w, "x", _h);

			/* installer detection: the Block session is connected LAZILY on
			   installer launch (_connect_block) — a bare ISO with no disk would
			   hang the desktop here at boot (base-lib DENIED -> sleep_forever). */
			log("HermOS block: deferred (connect on installer launch)");

			_server_mode = _config.node().attribute_value("server", false);
			log("HermOS server mode: ", _server_mode ? "YES" : "NO");

			/* apply the <vfs> config from our config ROM (mount /assets etc.) */
			_config.node().with_optional_sub_node("vfs", [&] (Node const &vfs) {
				_vfs.apply_config(vfs);
			});

			/* load the TrueType font from the /assets VFS */
			if (_read_file(_vfs, "/assets/Roboto-Regular.ttf", _asset_heap, _font_data, _font_size))
				_font.load(_font_data);
			log("HermOS font: ", _font.ok()
			    ? "Roboto-Regular loaded from /assets"
			    : "FONT LOAD FAILED");

			/* load the PNG icons from the /assets VFS */
			for (Icon &ic : _icons) {
				if (_read_file(_vfs, ic.path, _asset_heap, ic.data, ic.size))
					log("HermOS icon loaded: ", ic.name);
				else
					log("HermOS icon MISSING: ", ic.name);
			}

			/* load the app registry (populates the left dock) */
			_load_registry();

			/* bind the native stb allocator to the asset heap before decoding */
			_stb_alloc = &_asset_heap;

			/* load the real wallpaper image from /assets/wallpaper.png */
			{
				void *data = nullptr; size_t size = 0;
				if (_read_file(_vfs, "/assets/wallpaper.png", _asset_heap, data, size)) {
					Png_rgb const img = load_png_rgb(data, size);
					if (img.px && img.w > 0 && img.h > 0) {
						_wall_rgb = (uint8_t *)_asset_heap.alloc((size_t)_w * _h * 3);
						/* aspect-fill (cover) scale, centered crop */
						float const sc = (float(_w) / img.w > float(_h) / img.h)
						               ? float(_w) / img.w : float(_h) / img.h;
						float const cw = img.w * sc, ch = img.h * sc;
						float const ox = (cw - _w) / 2, oy = (ch - _h) / 2;
						for (int y = 0; y < _h; ++y)
							for (int x = 0; x < _w; ++x) {
								int const ix = int((x + ox) * float(img.w) / cw);
								int const iy = int((y + oy) * float(img.h) / ch);
								if (ix < 0 || iy < 0 || ix >= img.w || iy >= img.h) continue;
								int const di = (y * _w + x) * 3;
								int const si = (iy * img.w + ix) * 3;
								_wall_rgb[di]     = img.px[si];
								_wall_rgb[di + 1] = img.px[si + 1];
								_wall_rgb[di + 2] = img.px[si + 2];
							}
						stbi_image_free(img.px);
						log("HermOS wallpaper: loaded /assets/wallpaper.png (",
						    img.w, "x", img.h, " -> ", _w, "x", _h, ")");
					} else {
						log("HermOS wallpaper: /assets/wallpaper.png decode failed");
					}
				} else {
					log("HermOS wallpaper: /assets/wallpaper.png missing (dark background)");
				}
			}

			_pointer_x = _w / 2;
			_pointer_y = _h / 2;

			_init_scene();

			/* only Welcome and System are real windows; the other four slots are for apps.
			 * The mock-up preview windows (Files, Hydroponics, Create Worker, Updates)
			 * show invented content and are off unless config preview="yes". */
			_preview = _config.node().attribute_value("preview", false);
			_hardware_enabled = _config.node().attribute_value("hardware", false);
			_wifi_enabled     = _config.node().attribute_value("wifi", false);
			try { _net_state_rom.construct(_env, "network_state"); _net_state_rom->sigh(_net_sigh); } catch (...) { }
			if (_wifi_enabled) {
				for (int r = 0; r < RADIOS; ++r) {
					auto name = [&] (char const *n) { return Genode::String<32>(r == STICK ? "usb_" : "", n); };
					try { _wifi_aps_rom[r].construct(_env, name("wifi_accesspoints").string()); _wifi_aps_rom[r]->sigh(_net_sigh); } catch (...) { }
					try { _wifi_state_rom[r].construct(_env, name("wifi_state").string());      _wifi_state_rom[r]->sigh(_net_sigh); } catch (...) { }
					try { _wifi_dev_rom[r].construct(_env, name("wifi_devices").string());      _wifi_dev_rom[r]->sigh(_net_sigh); } catch (...) { }
					try {
						_wifi_config[r].construct(_env, "wifi_config", name("wifi_config").string(), 4096);
						_wifi_config[r]->enabled(true);
					} catch (...) { }
				}
				try { _drv_log_rom.construct(_env, "driver_log");         _drv_log_rom->sigh(_net_sigh); } catch (...) { }
				try { _drv_state_rom.construct(_env, "drivers_state");    _drv_state_rom->sigh(_net_sigh); } catch (...) { }
				_wifi_report(BUILT_IN, "", "", "");   /* scan, join nothing until the user chooses */
			}
			_apply_settings();
			_handle_net();
			if (!_preview) for (int i = 2; i < NUM_CELLS; ++i) _win_open[i] = false;

			/* installable disks, reported by the ahci/nvme drivers */
			try { _ahci_ports.construct(_env, "ahci_ports"); _ahci_ports->sigh(_disks_sigh); } catch (...) { }
			try { _nvme_ctrl.construct(_env, "nvme_controller"); _nvme_ctrl->sigh(_disks_sigh); } catch (...) { }
			_handle_disks();

			/* read the wall clock (best-effort; the desktop still boots without it) */
			try { _rtc.construct(_env); }
			catch (...) { log("HermOS desktop_builder: RTC unavailable"); }

			if (_rtc.constructed()) {
				log("HermOS RTC time: ", _rtc->current_time());
				_greet(_wall().hour);
			}

			log("HermOS desktop_builder owns framebuffer ", _w, "x", _h,
			    " (no nitpicker in this composition)");

			_input.sigh(_input_sigh);

			_timer.sigh(_timer_sigh);
			_timer.trigger_once(16 * 1000);   /* start the animation tick loop */

			_env.parent().announce(_env.ep().manage(_gui_root));
			log("HermOS desktop_builder announces 'Gui' service for hosted Cells");

			_apps_report.enabled(true);
			_emit_apps_config();
			_init_services();
			_init_shell();
			log("HermOS desktop_builder launching app sandbox (2 cells)");

			/* Phase 2 bridge: subscribe to the reply, then send the prompt */
			try {
				_ai_command.construct(_env, "ai_command");
				_ai_command->sigh(_ai_sigh);
				log("HermOS desktop_builder: ai_command ROM connected");
			} catch (...) {
				log("HermOS desktop_builder: ai_command ROM unavailable");
			}

			if (_web_enabled()) {
				try {
					_web_answer_rom.construct(_env, "web_answer");
					_web_answer_rom->sigh(_web_sigh);
					log("HermOS desktop_builder: web reader connected");
				} catch (...) {
					log("HermOS desktop_builder: web_answer ROM unavailable");
				}
			}

			try { _ai_state_rom.construct(_env, "ai_state"); _ai_state_rom->sigh(_ai_state_sigh); }
			catch (...) { log("HermOS desktop_builder: ai_state ROM unavailable"); }

			if (_web_enabled()) {
				try {
					_upd_info_rom.construct(_env, "update_info");   _upd_info_rom->sigh(_upd_sigh);
					_upd_state_rom.construct(_env, "update_state"); _upd_state_rom->sigh(_upd_sigh);
				} catch (...) { log("HermOS desktop_builder: update ROMs unavailable"); }
			}

			/* Theme bridge: consume the theme_engine's report as a ROM */
			try {
				_theme_state.construct(_env, "theme_state");
				_theme_state->sigh(_theme_sigh);
				log("HermOS desktop_builder: theme_state ROM connected");
				_handle_theme();   /* apply the already-published theme (if any) */
			} catch (...) {
				log("HermOS desktop_builder: theme_state ROM unavailable (using defaults)");
			}

			/* Dock bridge: the bottom_dock's dock_state ROM + the signal
			 * handler wiring, exactly per the Step 4 pattern */
			_dock_state_rom.sigh(_dock_sigh);
			log("HermOS desktop_builder: dock_state ROM connected");
			_handle_dock();   /* apply the already-published state (if any) */

			_ui_intent.enabled(true);
			_hermes_command.enabled(true);
			try { _hermes_rom.construct(_env, "hermes_state"); _hermes_rom->sigh(_hermes_sigh); } catch (...) { error("HermOS: no word from Hermes"); }
			log("HermOS desktop_builder: ui_intent reporter ready (prompts sent on demand)");

			/* Step 2: spawn theme_engine as a child with the exact screen
			 * size handed over in its generated config. */
			try {
				_theme_child.construct(_env, _w, _h);
				log("HermOS desktop_builder: theme_engine child spawned (",
				    _w, "x", _h, ")");
			} catch (Genode::Out_of_ram) {
				Genode::error("Theme spawn failed: Out_of_ram");
			} catch (Genode::Out_of_caps) {
				Genode::error("Theme spawn failed: Out_of_caps");
			} catch (Genode::Service_denied) {
				Genode::error("Theme spawn failed: Service_denied");
			} catch (Genode::Insufficient_ram_quota) {
				Genode::error("Theme spawn failed: Insufficient_ram_quota");
			} catch (Genode::Insufficient_cap_quota) {
				Genode::error("Theme spawn failed: Insufficient_cap_quota");
			} catch (...) {
				Genode::error("Theme spawn failed: Unknown exception");
			}

			/* Step 5b: spawn the agents_sidebar child (ram 32M, caps 200);
			 * its Gui session is served locally by our own Cell_root. */
			try {
				_sidebar_child.construct(_env, _gui_root);
				log("HermOS desktop_builder: agents_sidebar child spawned");
			} catch (Genode::Out_of_ram) {
				Genode::error("Sidebar spawn failed: Out_of_ram");
			} catch (Genode::Out_of_caps) {
				Genode::error("Sidebar spawn failed: Out_of_caps");
			} catch (Genode::Service_denied) {
				Genode::error("Sidebar spawn failed: Service_denied");
			} catch (Genode::Insufficient_ram_quota) {
				Genode::error("Sidebar spawn failed: Insufficient_ram_quota");
			} catch (Genode::Insufficient_cap_quota) {
				Genode::error("Sidebar spawn failed: Insufficient_cap_quota");
			} catch (...) {
				Genode::error("Sidebar spawn failed: Unknown exception");
			}

			_render();

			log("HermOS desktop_builder ready: input connected, Cells interactive");

			/* test of the web reader without input devices (run/web_reader_desktop.run) */
			if (_config.node().has_attribute("web_selftest"))
				(void)_submit_web(_config.node().attribute_value("web_selftest", Genode::String<255>()).string());

			/* CI boot test of the W1 browser (run option --hermos-w1-browser-selftest yes) */
			if (_w1_browser_enabled() && _config.node().attribute_value("w1_browser_selftest", false)) {
				log("HermOS W1 browser self-test: opening the W1 browser");
				_launch_app(APP_W1_BROWSER);
			}

			/* CI boot test of the NetSurf Cell (run option --hermos-netsurf-selftest yes) */
			if (_config.node().attribute_value("netsurf_selftest", false)) {
				log("HermOS NetSurf self-test: launching the NetSurf Cell");
				_launch_app(APP_NETSURF);
			}
		}
	};
}

/* the drawing code calls deep and keeps tables on the stack; the default is 64 KiB */
Genode::size_t Component::stack_size() { return 512*1024; }

void Component::construct(Genode::Env &env)
{
	/* the scene's text arena is a global object */
	env.exec_static_constructors();

	static Hermos::Main main(env);
}
