/*
 * \brief  Shell of the small HermOS apps: one program, one component, one Cell
 * \author HermOS
 * \date   2026-12-26
 *
 * The config names the program ("app: notes"). The component gets the GUI session of its Cell, the
 * clock, a timer, and the directories mounted by its config, nothing else: no network, no other files.
 * The programs themselves are plain code (kit.h) and are tested on the host (src/test/app_host).
 */

#include <base/attached_dataspace.h>
#include <base/attached_ram_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
#include <base/log.h>
#include <gui_session/connection.h>
#include <input/event.h>
#include <input/keycodes.h>
#include <os/vfs.h>
#include <rtc_session/connection.h>
#include <os/reporter.h>
#include <timer_session/connection.h>
#include <util/reconstructible.h>
#include <hermos_compat/vfs.h>

#include "calculator.h"
#include "calendar.h"
#include "clock.h"
#include "files.h"
#include "notes.h"
#include "pdf_cell.h"
#include "media_cell.h"
#include "player.h"
#include "zone.h"

namespace Hermos_app { using namespace Genode; struct System; struct Main; }


/* files, time, and memory for the program */
struct Hermos_app::System : App::Host, Pdf_child::Reader
{
	using Path = Directory::Path;

	Env               &_env;
	Heap              &_heap;
	Timer::Connection &_timer;
	Constructible<Root_directory> _files { };
	Rtc::Connection    _rtc { _env };
	bool const         _persistent;

	Constructible<Pdf_child>   _pdf   { };    /* Notes only */
	Constructible<Media_child> _media { };    /* Lira only */
	bool _demo = false;
	App::Program            *_program = nullptr;
	Signal_context_capability redraw { };

	System(Env &env, Heap &heap, Timer::Connection &timer, Node const &config)
	:
		_env(env), _heap(heap), _timer(timer), _persistent(config.attribute_value("persistent", false))
	{
		/* the folders of a new data partition have to exist before they are opened */
		if (config.attribute_value("ready", false)) Attached_rom_dataspace { env, "ready" };
		config.with_optional_sub_node("vfs", [&] (Node const &vfs) { _files.construct(_env, _heap, vfs); });
		if (!_files.constructed()) _files.construct(_env, _heap, Hermos::empty_vfs_config());
		if (config.attribute_value("app", String<32>()) == "notes") _pdf.construct(_env, _heap, *this);
		config.with_optional_sub_node("media", [&] (Node const &media) {
			_demo = media.attribute_value("demo", false);
			_media.construct(_env, _heap, media); });
	}

	int tz = 0;     /* minutes */
	App::Time now() override
	{
		Rtc::Timestamp const t = _rtc.current_time();
		if (t.year <= 2000 || !t.month || t.month > 12 || !t.day) return { };   /* no usable clock */
		/* the computer's clock is UTC, the desktop knows the time zone */
		Zone::Time const l = Zone::time(tz*60 + Zone::unix_time({ int(t.year), int(t.month), int(t.day), int(t.hour), int(t.minute), int(t.second) }));
		return { l.year, l.month, l.day, l.hour, l.minute, l.second, true };
	}

	::uint64_t ms() override { return _timer.elapsed_ms(); }

	bool read(char const *path, char *buf, size_t cap, size_t &got) override
	{
		got = 0;
		try {
			if (!_files->file_exists(Path(path))) return false;
			Readonly_file const file(*_files, Path(path));
			while (got < cap) {
				size_t const n = file.read(Readonly_file::At { got }, Byte_range_ptr(buf + got, cap - got));
				if (!n) break;
				got += n;
			}
			return true;
		} catch (...) { return false; }
	}

	bool _write(Path const &path, char const *buf, size_t size)
	{
		try {
			{
				New_file file = Hermos::new_file(*_files, path);
				if (size && file.append(buf, size) != New_file::Append_result::OK) return false;
			}
			return _files->file_exists(path) && _files->file_size(path) == size;
		} catch (...) { return false; }
	}

	/* the old file stays until the new one is complete */
	bool write(char const *path, char const *buf, size_t size) override
	{
		Path const tmp { path, ".tmp" };
		if (!_write(tmp, buf, size)) { try { _files->unlink(tmp); } catch (...) { } return false; }
		return _move(tmp, Path(path));
	}

	bool _move(Path const &from, Path const &to)
	{
		try {
			_files->rename(from, to);
			if (_files->file_exists(from) || !_files->file_exists(to)) return false;
			Hermos::sync_file(*_files, to);
			return true;
		} catch (...) { return false; }
	}

	/* directories are mounts of their own, so moving a file into another one means copying it */
	bool rename(char const *from, char const *to) override
	{
		size_t a = 0; while (from[a] && from[a] == to[a] && from[a] != '/') a++;
		if (from[a] == '/' && to[a] == '/') return _move(Path(from), Path(to));

		try {
			size_t const size = size_t(_files->file_size(Path(from)));
			char *buf = (char *)_heap.alloc(size + 1);
			size_t got = 0;
			bool const ok = read(from, buf, size, got) && got == size && write(to, buf, size);
			_heap.free(buf, size + 1);
			if (!ok) return false;
			_files->unlink(Path(from));
			return !_files->file_exists(Path(from));
		} catch (...) { return false; }
	}

	unsigned list(char const *dir, App::Name *names, unsigned max) override
	{
		unsigned n = 0;
		try {
			if (!_files->directory_exists(Path(dir))) return 0;
			Directory const d(*_files, Path(dir));
			d.for_each_entry([&] (Directory::Entry const &e) {
				if (n < max && !e.dir()) names[n++] = App::Name(e.name().string()); });
		} catch (...) { }
		return n;
	}

	unsigned entries(char const *dir, App::Entry *e, unsigned max) override
	{
		unsigned n = 0;
		try {
			Path const path(dir);
			if (!_files->directory_exists(path)) return 0;
			Directory const d(*_files, path);
			d.for_each_entry([&] (Directory::Entry const &x) {
				if (n == max) return;
				e[n] = App::Entry(); e[n].name = App::Str<256>(x.name().string()); e[n].dir = x.dir(); n++; });
			for (unsigned i = 0; i < n; i++)
				if (!e[i].dir) try { e[i].size = _files->file_size(Path(dir, "/", (char const *)e[i].name.s)); } catch (...) { }
		} catch (...) { }
		return n;
	}

	bool exists(char const *path) override
	{ try { return _files->directory_exists(Path(path)) || _files->file_exists(Path(path)); } catch (...) { return false; } }

	bool make_dir(char const *path) override
	{ try { Hermos::create_directory(*_files, Path(path)); return _files->directory_exists(Path(path)); } catch (...) { return false; } }

	bool remove(char const *path) override
	{ try { _files->unlink(Path(path)); return !exists(path); } catch (...) { return false; } }

	bool move(char const *from, char const *to) override
	{
		if (exists(to)) return false;
		try { _files->rename(Path(from), Path(to)); return !exists(from) && exists(to); } catch (...) { return false; }
	}

	bool read_at(char const *path, ::uint64_t at, char *buf, size_t size, size_t &got) override
	{
		got = 0;
		try {
			Readonly_file const file(*_files, Path(path));
			while (got < size) {
				size_t const n = file.read(Readonly_file::At { at + got }, Byte_range_ptr(buf + got, size - got));
				if (!n) break;
				got += n;
			}
			return true;
		} catch (...) { return false; }
	}

	bool append(char const *path, char const *buf, size_t size) override
	{
		try { Append_file file = Hermos::append_file(*_files, Path(path)); return file.append(buf, size) == Append_file::Append_result::OK; }
		catch (...) { return false; }
	}

	App::Media_cell *media() override { return _media.constructed() ? &*_media : nullptr; }
	/* Files asks the desktop to open a file with another program: '<number> <program> <path below Home>' */
	Constructible<Expanding_reporter> _open_report { };
	unsigned _open_nr = 0;
	bool open_with(char const *program, char const *path) override
	{
		/* Lira and Notes see the files directly in these folders, nothing below them */
		static char const *const lyra[] = { "Videos/", "Music/", "Downloads/", nullptr }, *const notes[] = { "Documents/", "Downloads/", nullptr };
		if (strcmp(path, "Home/", 5)) return false;
		path += 5;
		bool ok = false;
		for (char const *const *f = strcmp(program, "lyra") ? notes : lyra; *f; ++f)
			if (!strcmp(path, *f, strlen(*f))) {
				ok = true;
				for (char const *c = path + strlen(*f); *c; ++c) if (*c == '/') ok = false;
			}
		if (!ok || strlen(path) > 220) return false;
		if (!_open_report.constructed()) _open_report.construct(_env, "open", "open_request");
		_open_report->generate([&] (Generator &g) {
			g.attribute("nr", ++_open_nr); g.attribute("program", program); g.attribute("path", path); });
		return true;
	}

	bool media_demo() override { return _demo; }

	App::Pdf_cell *pdf() override { return _pdf.constructed() ? &*_pdf : nullptr; }

	size_t pdf_size(char const *path) override
	{ try { return _files->file_exists(Path(path)) ? size_t(_files->file_size(Path(path))) : 0; } catch (...) { return 0; } }

	bool pdf_read(char const *path, char *to, size_t size) override { size_t got = 0; return read(path, to, size, got) && got == size; }

	void pdf_answer(Hermos_pdf::Answer const &a, size_t n) override
	{
		if (_program) _program->pdf_answer(a, n);
		if (redraw.valid()) Signal_transmitter(redraw).submit();
	}

	bool  persistent() override          { return _persistent; }
	void *alloc(size_t size) override    { void *p = _heap.alloc(size); for (size_t i = 0; i < size; i++) ((char *)p)[i] = 0; return p; }
	void  log(char const *text) override { Genode::log("hermos_app: ", text); }
};


struct Hermos_app::Main
{
	Env &_env;

	Heap                   _heap   { _env.ram(), _env.rm() };
	Attached_rom_dataspace _config { _env, "config" };
	Timer::Connection      _timer  { _env, "app" };

	Attached_rom_dataspace _reg  { _env, "Inter-Regular.ttf" },
	                       _med  { _env, "Inter-Medium.ttf" },
	                       _semi { _env, "Inter-SemiBold.ttf" };
	App::Fonts _fonts { };

	System _system { _env, _heap, _timer, _config.node() };

	using Name = String<32>;
	Name const    _name { _config.node().attribute_value("app", Name("calculator")) };
	App::Program &_program { _create() };

	App::Program &_create()
	{
		/* the programs keep the font files at hand, for PDFs */
		_fonts.reg.load(_reg.local_addr<void>()); _fonts.med.load(_med.local_addr<void>()); _fonts.semi.load(_semi.local_addr<void>());
		_fonts.reg_data = _reg.local_addr<void>(); _fonts.semi_data = _semi.local_addr<void>();

		if (_name == "clock")    return *new (_heap) App::Clock(_system);
		if (_name == "calendar") return *new (_heap) App::Calendar(_system);
		if (_name == "lyra")     return *new (_heap) App::Player(_system);
		if (_name == "files")    return *new (_heap) App::Files(_system, _fonts);
		if (_name == "notes")    return *new (_heap) App::Notes(_system, _fonts);
		return *new (_heap) App::Calculator(_system);
	}

	/* the drawing happens off screen, so nobody sees half a picture */
	Gui::Connection                        _gui { _env, _name.string() };
	Gui::View_id const                     _view { 1 };
	bool                                   _view_created = false;
	Constructible<Attached_dataspace>      _fb   { };
	Constructible<Attached_ram_dataspace>  _back { };
	int   _w = 0, _h = 0;
	float _scale = 1;

	App::Ui::Hit _hits[App::Ui::MAX_HITS] { };
	int   _num_hits = 0;
	float _mx = -1, _my = -1;
	bool  _down = false, _ctrl = false, _shift = false, _logged = false;

	Input::Keycode _held { Input::KEY_UNKNOWN };

	Signal_handler<Main> _info_handler   { _env.ep(), *this, &Main::_handle_info };
	Signal_handler<Main> _input_handler  { _env.ep(), *this, &Main::_handle_input };
	Signal_handler<Main> _timer_handler  { _env.ep(), *this, &Main::_handle_timer };
	Signal_handler<Main> _redraw_handler { _env.ep(), *this, &Main::_render };

	void _handle_info()
	{
		Gui::Area const area = _gui.panorama().convert<Gui::Area>(
			[&] (Gui::Rect r) { return r.area; },
			[&] (Gui::Undefined) { return Gui::Area { 960, 640 }; });

		int const w = int(max(area.w, 320u)), h = int(max(area.h, 200u));
		if (w == _w && h == _h && _fb.constructed()) return;
		_w = w; _h = h;
		_scale = Scene::clampf(Scene::minf(float(w)/900.0f, float(h)/580.0f), 0.75f, 2.2f);

		_fb.destruct(); _back.destruct();
		_gui.buffer({ .area = { unsigned(_w), unsigned(_h) }, .alpha = false });
		_fb.construct(_env.rm(), _gui.framebuffer.dataspace());
		_back.construct(_env.ram(), _env.rm(), size_t(_w)*size_t(_h)*4);

		Gui::Rect const rect { Gui::Point(0, 0), Gui::Area(unsigned(_w), unsigned(_h)) };
		if (!_view_created) {
			_gui.view(_view, { .title = Gui::Title(_program.title()), .rect = rect, .front = true });
			_view_created = true;
		} else
			_gui.enqueue<Gui::Session::Command::Geometry>(_view, rect);
		_gui.execute();

		_render();
		if (!_logged) { log("hermos_app: ", _name, " ready ", _w, "x", _h); _logged = true; }
	}

	void _render()
	{
		if (!_fb.constructed()) return;

		uint32_t *px = _back->local_addr<uint32_t>();
		size_t const n = size_t(_w)*size_t(_h);
		for (size_t i = 0; i < n; i++) px[i] = 0x0d0f13;

		Scene::Canvas c { px, _w, _h };
		_num_hits = 0;
		App::Ui ui { c, _fonts, _scale, float(_w)/_scale, float(_h)/_scale, _mx, _my, _hits, _num_hits };
		_program.draw(ui);

		memcpy(_fb->local_addr<void>(), px, n*4);
		_gui.framebuffer.refresh({ { 0, 0 }, { unsigned(_w), unsigned(_h) } });

		unsigned const ms = _program.tick_ms();
		if (ms != _tick_ms) { _tick_ms = ms; _timer.trigger_periodic((unsigned long)(ms)*1000); }
	}
	unsigned _tick_ms = 0;

	int _hit_index() const
	{
		for (int i = _num_hits; i-- > 0; ) if (_hits[i].r.in(_mx, _my)) return i;
		return -1;
	}

	void _handle_timer() { if (_program.tick()) _render(); }

	bool _translate(Input::Keycode key, Input::Codepoint cp, App::Key_event &e)
	{
		using namespace Input;
		using App::Key;
		e = { Key::CHAR, 0, _ctrl, _shift };
		switch (key) {
		case KEY_ENTER: case KEY_KPENTER: e.key = Key::ENTER;     return true;
		case KEY_BACKSPACE:               e.key = Key::BACKSPACE; return true;
		case KEY_DELETE:                  e.key = Key::DEL;       return true;
		case KEY_LEFT:                    e.key = Key::LEFT;      return true;
		case KEY_RIGHT:                   e.key = Key::RIGHT;     return true;
		case KEY_UP:                      e.key = Key::UP;        return true;
		case KEY_DOWN:                    e.key = Key::DOWN;      return true;
		case KEY_HOME:                    e.key = Key::HOME;      return true;
		case KEY_END:                     e.key = Key::END;       return true;
		case KEY_PAGEUP:                  e.key = Key::PGUP;      return true;
		case KEY_PAGEDOWN:                e.key = Key::PGDN;      return true;
		case KEY_ESC:                     e.key = Key::ESC;       return true;
		case KEY_TAB:                     e.key = Key::TAB;       return true;
		default: break;
		}
		if (!cp.valid() || cp.value < 32 || cp.value == 127) return false;
		e.cp = cp.value;
		if (_ctrl && e.cp >= 'A' && e.cp <= 'Z') e.cp += 32;
		return true;
	}

	void _handle_input()
	{
		using namespace Input;
		bool dirty = false;
		_gui.input.for_each_event([&] (Input::Event const &ev) {
			ev.handle_absolute_motion([&] (int x, int y) {
				int const before = _hit_index();
				_mx = float(x)/_scale; _my = float(y)/_scale;
				if (_down) { _program.drag(_mx, _my); dirty = true; }
				else if (_hit_index() != before) dirty = true;
			});
			ev.handle_wheel([&] (int, int y) { _program.wheel(y); dirty = true; });
			/* the pointer leaves the Cell, perhaps to close it: keep what was typed */
			if (ev.hover_leave()) { _mx = _my = -1; _program.close(); dirty = true; }

			ev.handle_press([&] (Keycode key, Codepoint cp) {
				if (key == BTN_LEFT) {
					int const i = _hit_index();
					_down = true;
					_program.ctrl = _ctrl; _program.shift = _shift;
					_program.click(i < 0 ? -1 : _hits[i].id, _mx, _my);
					dirty = true;
					return;
				}
				if (key == BTN_RIGHT) {
					int const i = _hit_index();
					_program.menu(i < 0 ? -1 : _hits[i].id, _mx, _my);
					dirty = true;
					return;
				}
				if (key == KEY_LEFTCTRL  || key == KEY_RIGHTCTRL)  { _ctrl  = true; return; }
				if (key == KEY_LEFTSHIFT || key == KEY_RIGHTSHIFT) { _shift = true; return; }
				App::Key_event e { };
				if (!_translate(key, cp, e)) return;
				/* the keyboard service repeats a held key: another press without a release */
				e.repeat = key == _held;
				_held = key;
				_program.key(e);
				dirty = true;
			});
			ev.handle_release([&] (Keycode key) {
				if (key == BTN_LEFT) { _down = false; _program.release(); dirty = true; }
				if (key == KEY_LEFTCTRL  || key == KEY_RIGHTCTRL)  _ctrl  = false;
				if (key == KEY_LEFTSHIFT || key == KEY_RIGHTSHIFT) _shift = false;
				if (key == _held) _held = KEY_UNKNOWN;
			});
		});
		if (dirty) _render();
	}

	/* the desktop names a file to open, at the start or later */
	unsigned _open_nr = 0;
	void _handle_config()
	{
		_config.update();
		if (int const tz = _config.node().attribute_value("tz", 0); tz != _system.tz) { _system.tz = tz; _render(); }
		_config.node().with_optional_sub_node("open", [&] (Node const &n) {
			unsigned const nr = n.attribute_value("nr", 0u);
			if (!nr || nr == _open_nr) return;
			_open_nr = nr;
			_program.open_file(n.attribute_value("path", String<224>()).string());
			_render(); });
	}
	Signal_handler<Main> _config_handler { _env.ep(), *this, &Main::_handle_config };

	Main(Env &env) : _env(env)
	{
		if (!_fonts.reg.ok) error("hermos_app: Inter-Regular.ttf is missing");
		_system._program = &_program;
		_system.redraw   = _redraw_handler;
		_timer.sigh(_timer_handler);
		_gui.input.sigh(_input_handler);
		_gui.info_sigh(_info_handler);   /* also delivers the first size */
		_config.sigh(_config_handler);
		_handle_config();
	}
};


void Component::construct(Genode::Env &env)
{
	env.exec_static_constructors();
	static Hermos_app::Main main(env);
}
