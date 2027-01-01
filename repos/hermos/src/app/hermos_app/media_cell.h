/*
 * \brief  Starts the Cell that decodes films and music for Lira, and feeds the loudspeaker
 * \author HermOS
 * \date   2026-12-26
 *
 * The Cell is a child of Lira. It gets the media folders read-only, memory, CPUs, and the log: no
 * window, no sound, no network. The sound leaves in a thread of its own.
 */
#ifndef _HERMOS_APP__MEDIA_CELL_H_
#define _HERMOS_APP__MEDIA_CELL_H_

#include <base/attached_ram_dataspace.h>
#include <base/heap.h>
#include <base/node.h>
#include <base/session_object.h>
#include <hermos_media/sound.h>
#include <hermos_media/speaker.h>
#include <report_session/report_session.h>
#include <rom_session/rom_session.h>
#include <sandbox/sandbox.h>
#include <timer_session/connection.h>
#include <util/reconstructible.h>
#include "kit.h"
#include "pdf_cell.h"      /* Pdf_rom: a ROM made of our own memory */

namespace Hermos_app { struct Media_report; struct Media_child; }


struct Hermos_app::Media_report : Session_object<Report::Session>
{
	Attached_ram_dataspace &_ds;

	Media_report(Env &env, Resources const &r, Label const &l, Attached_ram_dataspace &ds)
	: Session_object<Report::Session>(env.ep(), r, l), _ds(ds) { }

	Dataspace_capability dataspace() override { return _ds.cap(); }
	void submit(size_t) override { }          /* Lira looks at the stream by itself */
	void response_sigh(Signal_context_capability) override { }
	size_t obtain_response() override { return 0; }
};


struct Hermos_app::Media_child : App::Media_cell, Sandbox::Local_service_base::Wakeup, Sandbox::State_handler
{
	using Rom_service    = Sandbox::Local_service<Pdf_rom>;
	using Report_service = Sandbox::Local_service<Media_report>;

	Env        &_env;
	Heap       &_heap;
	Node const &_config;      /* + media | sound: | fs: | demo: | threads: */
	Sandbox     _sandbox { _env, *this };
	Rom_service    _roms    { _sandbox, *this };
	Report_service _reports { _sandbox, *this };

	bool const _device  { _config.attribute_value("sound", false) };
	bool const _fs      { _config.attribute_value("fs",    false) };
	bool const _demo    { _config.attribute_value("demo",  false) };
	unsigned const _wanted  { _config.attribute_value("threads", 0u) };
	unsigned const _threads { _wanted ? _wanted : max(1u, min(8u, unsigned(_env.cpu().affinity_space().total()))) };

	Attached_ram_dataspace _control { _env.ram(), _env.rm(), size_t(Hermos_media::CONTROL_BYTES) };
	Constructible<Attached_ram_dataspace> _stream { };
	Hermos_media::Sound _sound { };
	Hermos_media::Speaker<Hermos_media::Sound> _speaker { _env, _sound, _device };
	Pdf_rom *_rom     = nullptr;
	bool     _running = false;
	unsigned _version = 0;

	Media_child(Env &env, Heap &heap, Node const &config) : _env(env), _heap(heap), _config(config)
	{ _sound.control = _control.local_addr<Hermos_media::Control>(); }

	void _apply()
	{
		Attached_ram_dataspace buf { _env.ram(), _env.rm(), 8192 };
		size_t used = 0;
		Generator::generate({ buf.local_addr<char>(), buf.size() }, "config", [&] (Generator &g) {
			g.attribute("prio_levels", 2);      /* the decoder stands behind Lira, whose thread sends the sound */
			auto service = [&] (char const *name, char const *label, bool local) {
				g.node("service", [&] {
					g.attribute("name", name);
					if (label) g.attribute("label", label);
					if (local) g.node("local"); else g.node("parent"); }); };
			static char const *const services[] = { "ROM", "PD", "CPU", "LOG", "RM", "Timer", "File_system" };
			g.node("parent-provides", [&] {
				for (char const *s : services) g.node("service", [&] { g.attribute("name", s); }); });
			if (_running) g.node("start", [&] {
				g.attribute("priority", -1);
				g.attribute("name", "media");
				g.attribute("version", _version);
				g.attribute("caps", 500);
				g.attribute("ram", "300M");
				g.node("binary", [&] { g.attribute("name", "hermos_media"); });
				g.node("config", [&] {
					g.attribute("threads", _threads);
					g.node("vfs", [&] {
						g.node("dir", [&] { g.attribute("name", "dev"); g.node("log"); g.node("null"); });
						static char const *const folders[] = { "Videos", "Music", "Downloads" };
						if (_fs) for (char const *f : folders) g.node("dir", [&] {
							g.attribute("name", f);
							g.node("fs", [&] {
								g.attribute("label", String<32>(f, " -> /"));
								g.attribute("buffer_size", "2M"); }); });
						if (_demo) g.node("dir", [&] {
							g.attribute("name", "welcome");
							g.node("rom", [&] { g.attribute("name", "Welcome to HermOS.mp4"); g.attribute("label", "welcome.mp4"); }); });
					});
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log");
						g.node("stack", [&] { g.attribute("size", "960K"); }); });
				});
				g.node("route", [&] {
					service("ROM", "control", true);
					service("Report", "stream", true);
					for (char const *s : services) service(s, nullptr, false);
				});
			});
		}).with_result([&] (size_t n) { used = n; }, [&] (Buffer_error) { error("hermos_app: media Cell config too large"); });

		if (used) _sandbox.apply_config(Node { Const_byte_range_ptr(buf.local_addr<char const>(), used) });
	}

	/* App::Media_cell */
	bool start() override
	{
		if (_running) return true;
		_stream.construct(_env.ram(), _env.rm(), size_t(Hermos_media::STREAM_BYTES));
		Hermos_media::warm(_stream->local_addr<char>(), Hermos_media::STREAM_BYTES);
		_sound.stream = _stream->local_addr<Hermos_media::Stream const>();
		_running = true; _version++;
		_apply();
		return true;
	}

	void stop() override
	{
		if (!_running) return;
		_sound.playing = false; _sound.stream = nullptr;
		_running = false; _apply();
		_timer.msleep(25);                 /* let the sound thread finish with the memory */
		_stream.destruct();
	}
	Timer::Connection _timer { _env, "stop" };

	Hermos_media::Control      *control() override { return _control.local_addr<Hermos_media::Control>(); }
	Hermos_media::Stream const *stream()  override { return _stream.constructed() ? _stream->local_addr<Hermos_media::Stream const>() : nullptr; }
	void notify() override { if (_rom) _rom->notify(); }
	void sound(bool playing, float volume) override { _sound.volume = volume; _sound.playing = playing; }
	long long position() override { return _sound.position(); }
	int  peak() override { return int(_sound.peak*100); }
	int  gaps() override { return int(_sound.gaps); }
	int  late() override { return int(_speaker.late); }
	bool loudspeaker() override { return _device; }

	/* Sandbox::Local_service_base::Wakeup */
	void wakeup_local_service() override
	{
		_roms.for_each_requested_session([&] (Rom_service::Request &req) {
			if (!_running) return;
			_rom = new (_heap) Pdf_rom(_env, req.resources, req.label, _control);
			req.deliver_session(*_rom); });
		_reports.for_each_requested_session([&] (Report_service::Request &req) {
			if (_running) req.deliver_session(*new (_heap) Media_report(_env, req.resources, req.label, *_stream)); });
		_roms.for_each_session_to_close([&] (Pdf_rom &s) { if (_rom == &s) _rom = nullptr; destroy(_heap, &s); return Rom_service::Close_response::CLOSED; });
		_reports.for_each_session_to_close([&] (Media_report &s) { destroy(_heap, &s); return Report_service::Close_response::CLOSED; });
	}

	void handle_sandbox_state() override { }
};

#endif /* _HERMOS_APP__MEDIA_CELL_H_ */
