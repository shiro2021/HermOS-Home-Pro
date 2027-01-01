/*
 * \brief  The media Cell: decodes one file for Lira, without network, window, and sound
 * \author HermOS
 * \date   2026-12-26
 *
 * ROM "control" says what to play and how much has been used, report "stream" carries the pictures and
 * the sound (hermos_media/protocol.h). The media folders are mounted read-only. Lira destroys the Cell
 * when it is closed or hangs.
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <report_session/connection.h>
#include <timer_session/connection.h>
#include <util/reconstructible.h>

#include "engine.h"

namespace Media_cell { using namespace Genode; struct Main; }


struct Media_cell::Main
{
	Env &_env;

	Attached_rom_dataspace _config  { _env, "config" };
	Attached_rom_dataspace _control { _env, "control" };
	Report::Connection     _report  { _env, "stream", Hermos_media::STREAM_BYTES };
	Attached_dataspace     _stream  { _env.rm(), _report.dataspace() };
	Timer::Connection      _timer   { _env };

	Constructible<Hermos_media::Engine> _engine { };

	Signal_handler<Main> _handler { _env.ep(), *this, &Main::_handle };

	unsigned _told = 0;

	void _handle()
	{
		if (_control.size() < Hermos_media::CONTROL_BYTES || _stream.size() < Hermos_media::STREAM_BYTES) return;

		bool more = false;
		Libc::with_libc([&] {
			if (!_engine.constructed())
				_engine.construct(*_control.local_addr<Hermos_media::Control const>(),
				                  *_stream.local_addr<Hermos_media::Stream>(),
				                  int(min(16u, max(1u, _config.node().attribute_value("threads", 3u)))));

			Genode::uint64_t const start = _timer.elapsed_ms();
			do { more = _engine->step(); } while (more && _timer.elapsed_ms() - start < 12);
		});

		/* tell Lira about a new start; it looks at the counters by itself while playing */
		unsigned const serial = _stream.local_addr<Hermos_media::Stream>()->serial;
		if (serial != _told) { _told = serial; _report.submit(sizeof(Hermos_media::Stream)); }

		if (more) _handler.local_submit();
	}

	Main(Env &env) : _env(env)
	{
		if (_stream.size() >= Hermos_media::STREAM_BYTES)
			Hermos_media::warm(_stream.local_addr<char>(), Hermos_media::STREAM_BYTES);
		_control.sigh(_handler);
		_handler.local_submit();
	}
};


Genode::size_t Libc::Component::stack_size() { return 960*1024; }

void Libc::Component::construct(Libc::Env &env) { static Media_cell::Main main(env); }
