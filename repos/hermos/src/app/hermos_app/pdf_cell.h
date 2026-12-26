/*
 * \brief  Starts the Cell that opens a PDF for Notes, and carries requests and answers
 * \author HermOS
 * \date   2026-12-26
 *
 * The Cell is a child of Notes. It gets its program files, memory, a CPU, the log, the PDF, and the
 * request, and nothing else: no window, no files, no network. A new file means a new Cell.
 */
#ifndef _HERMOS_APP__PDF_CELL_H_
#define _HERMOS_APP__PDF_CELL_H_

#include <base/attached_ram_dataspace.h>
#include <base/heap.h>
#include <base/node.h>
#include <base/session_object.h>
#include <report_session/report_session.h>
#include <rom_session/rom_session.h>
#include <sandbox/sandbox.h>
#include <util/reconstructible.h>
#include "kit.h"

namespace Hermos_app { using namespace Genode; struct Pdf_rom; struct Pdf_report; struct Pdf_child; }


struct Hermos_app::Pdf_rom : Session_object<Rom_session>
{
	Attached_ram_dataspace   &_ds;
	Signal_context_capability _sigh { };

	Pdf_rom(Env &env, Resources const &r, Label const &l, Attached_ram_dataspace &ds)
	: Session_object<Rom_session>(env.ep(), r, l), _ds(ds) { }

	Rom_dataspace_capability dataspace() override
	{ return static_cap_cast<Rom_dataspace>(static_cap_cast<Dataspace>(_ds.cap())); }

	bool update() override { return true; }     /* the dataspace stays, its content is new */
	void sigh(Signal_context_capability s) override { _sigh = s; }
	void notify() { if (_sigh.valid()) Signal_transmitter(_sigh).submit(); }
};


struct Hermos_app::Pdf_report : Session_object<Report::Session>
{
	struct Handler : Interface { virtual void pdf_report(Pdf_report &, size_t) = 0; };

	Attached_ram_dataspace _ds;
	Handler               &_handler;

	Pdf_report(Env &env, Resources const &r, Label const &l, Handler &h)
	: Session_object<Report::Session>(env.ep(), r, l), _ds(env.ram(), env.rm(), Hermos_pdf::ANSWER_BYTES), _handler(h) { }

	Dataspace_capability dataspace() override { return _ds.cap(); }
	void submit(size_t n) override { _handler.pdf_report(*this, min(n, _ds.size())); }
	void response_sigh(Signal_context_capability) override { }
	size_t obtain_response() override { return 0; }
};


struct Hermos_app::Pdf_child : App::Pdf_cell, Sandbox::Local_service_base::Wakeup, Sandbox::State_handler, Pdf_report::Handler
{
	struct Reader : Interface
	{
		virtual size_t pdf_size(char const *path) = 0;
		virtual bool   pdf_read(char const *path, char *to, size_t size) = 0;
		virtual void   pdf_answer(Hermos_pdf::Answer const &, size_t) = 0;
	};

	using Rom_service    = Sandbox::Local_service<Pdf_rom>;
	using Report_service = Sandbox::Local_service<Pdf_report>;

	Env        &_env;
	Heap       &_heap;
	Reader     &_reader;
	Sandbox     _sandbox { _env, *this };
	Rom_service    _roms    { _sandbox, *this };
	Report_service _reports { _sandbox, *this };

	Constructible<Attached_ram_dataspace> _document { };
	Constructible<Attached_ram_dataspace> _request  { };
	size_t   _size    = 0;
	unsigned _version = 0;
	bool     _running = false;

	/* an answer is handled after the RPC has returned to the Cell */
	size_t   _answer_size = 0;
	Pdf_report *_answered    = nullptr;
	Pdf_rom    *_request_rom = nullptr;
	Signal_handler<Pdf_child> _answer_handler { _env.ep(), *this, &Pdf_child::_handle_answer };

	Pdf_child(Env &env, Heap &heap, Reader &reader) : _env(env), _heap(heap), _reader(reader) { }

	void _apply()
	{
		Attached_ram_dataspace buf { _env.ram(), _env.rm(), 8192 };
		size_t used = 0;
		Generator::generate({ buf.local_addr<char>(), buf.size() }, "config", [&] (Generator &g) {
			auto service = [&] (char const *name, char const *label, bool local) {
				g.node("service", [&] {
					g.attribute("name", name);
					if (label) g.attribute("label", label);
					if (local) g.node("local"); else g.node("parent"); }); };
			g.node("parent-provides", [&] {
				for_each_service([&] (char const *s) { g.node("service", [&] { g.attribute("name", s); }); }); });
			if (_running) g.node("start", [&] {
				g.attribute("name", "pdf");
				g.attribute("version", _version);
				g.attribute("caps", 300);
				g.attribute("ram", "144M");
				g.node("binary", [&] { g.attribute("name", "hermos_pdf"); });
				g.node("config", [&] {
					g.attribute("size", _size);
					g.node("vfs", [&] { g.node("dir", [&] { g.attribute("name", "dev"); g.node("log"); g.node("null"); }); });
					g.node("libc", [&] {
						g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log");
						g.node("stack", [&] { g.attribute("size", "960K"); }); });
				});
				g.node("route", [&] {
					service("ROM", "document", true);
					service("ROM", "request",  true);
					service("Report", "answer", true);
					for_each_service([&] (char const *s) { service(s, nullptr, false); });
				});
			});
		}).with_result([&] (size_t n) { used = n; }, [&] (Buffer_error) { error("hermos_app: PDF Cell config too large"); });

		if (used) _sandbox.apply_config(Node { Const_byte_range_ptr(buf.local_addr<char const>(), used) });
	}

	static void for_each_service(auto const &fn)
	{ static char const *const names[] = { "ROM", "PD", "CPU", "LOG", "RM", "Timer" }; for (char const *n : names) fn(n); }

	/* App::Pdf_cell */
	bool open(char const *path) override
	{
		close();
		size_t const size = _reader.pdf_size(path);
		if (!size || size > Hermos_pdf::MAX_DOCUMENT) return false;
		_document.construct(_env.ram(), _env.rm(), size);
		if (!_reader.pdf_read(path, _document->local_addr<char>(), size)) { _document.destruct(); return false; }
		_request.construct(_env.ram(), _env.rm(), size_t(Hermos_pdf::REQUEST_BYTES));
		_size = size; _version++; _running = true;
		_apply();
		return true;
	}

	/* the sessions of the Cell are closed by '_apply', so the memory behind them can go */
	void close() override
	{
		if (_running) { _running = false; _apply(); }
		_answered = nullptr;
		_document.destruct(); _request.destruct();
	}

	Hermos_pdf::Request *request() override { return _request.constructed() ? _request->local_addr<Hermos_pdf::Request>() : nullptr; }

	void send() override
	{
		/* a Cell that is still starting reads the request as soon as it is ready */
		if (_request_rom) _request_rom->notify();
	}

	/* Pdf_report::Handler */
	void pdf_report(Pdf_report &report, size_t n) override { _answered = &report; _answer_size = n; _answer_handler.local_submit(); }

	void _handle_answer()
	{
		if (!_answered) return;
		Pdf_report &r = *_answered; _answered = nullptr;
		if (_answer_size >= sizeof(Hermos_pdf::Answer)) _reader.pdf_answer(*r._ds.local_addr<Hermos_pdf::Answer const>(), _answer_size);
	}

	/* Sandbox::Local_service_base::Wakeup */
	void wakeup_local_service() override
	{
		_roms.for_each_requested_session([&] (Rom_service::Request &req) {
			if (!_running) return;
			bool const doc = req.label.last_element() == "document";
			Pdf_rom &rom = *new (_heap) Pdf_rom(_env, req.resources, req.label, doc ? *_document : *_request);
			if (!doc) _request_rom = &rom;
			req.deliver_session(rom); });
		_reports.for_each_requested_session([&] (Report_service::Request &req) {
			if (_running) req.deliver_session(*new (_heap) Pdf_report(_env, req.resources, req.label, *this)); });
		_roms.for_each_session_to_close([&] (Pdf_rom &s) { if (_request_rom == &s) _request_rom = nullptr; destroy(_heap, &s); return Rom_service::Close_response::CLOSED; });
		_reports.for_each_session_to_close([&] (Pdf_report &s) { if (_answered == &s) _answered = nullptr; destroy(_heap, &s); return Report_service::Close_response::CLOSED; });
	}

	void handle_sandbox_state() override { }
};

#endif /* _HERMOS_APP__PDF_CELL_H_ */
