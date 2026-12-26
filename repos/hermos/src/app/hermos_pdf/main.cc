/*
 * \brief  The PDF Cell: opens one PDF for Notes, without network, files, and screen
 * \author HermOS
 * \date   2026-12-26
 *
 * ROM "document" is the PDF, ROM "request" one question, report "answer" the reply (hermos_pdf/protocol.h).
 * Notes starts a fresh Cell for every PDF and destroys it afterwards.
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <report_session/connection.h>
#include <util/reconstructible.h>

#include "engine.h"

namespace Pdf_cell { using namespace Genode; struct Main; }


struct Pdf_cell::Main
{
	Env &_env;

	Attached_rom_dataspace _config   { _env, "config" };
	Attached_rom_dataspace _document { _env, "document" };
	Attached_rom_dataspace _request  { _env, "request" };

	Report::Connection     _report { _env, "answer", Hermos_pdf::ANSWER_BYTES };
	Attached_dataspace     _answer { _env.rm(), _report.dataspace() };

	size_t const _size { min(size_t(_config.node().attribute_value("size", 0UL)), _document.size()) };

	Constructible<Hermos_pdf::Engine> _engine { };

	Signal_handler<Main> _request_handler { _env.ep(), *this, &Main::_handle_request };

	unsigned _last = 0;

	void _handle_request()
	{
		_request.update();
		if (_request.size() < Hermos_pdf::REQUEST_BYTES) return;
		Hermos_pdf::Request const &q = *_request.local_addr<Hermos_pdf::Request const>();
		if (q.magic != Hermos_pdf::REQUEST_MAGIC || q.id == _last) return;
		_last = q.id;

		size_t used = 0;
		Libc::with_libc([&] {
			if (!_engine.constructed()) _engine.construct(_document.local_addr<Hermos_pdf::u8 const>(), _size);
			used = _engine->handle(q, *_answer.local_addr<Hermos_pdf::Answer>(), _answer.size());
		});
		_report.submit(used);
	}

	Main(Env &env) : _env(env)
	{
		_request.sigh(_request_handler);
		_handle_request();
	}
};


Genode::size_t Libc::Component::stack_size() { return 960*1024; }

void Libc::Component::construct(Libc::Env &env) { static Pdf_cell::Main main(env); }
