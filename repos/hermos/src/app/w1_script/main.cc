/*
 * \brief  W1 script cell: runs a page's scripts, without network
 *
 * The web reader starts this component in the cell of a page that W1 found to
 * need JavaScript. It gets the page and the scripts the page loads in one ROM,
 * runs them with QuickJS against W1's DOM (dom.js), and reports the page as
 * the scripts left it. A W1 cell then reads that page instead of the original.
 *
 * The component has no network, no files, and no GUI. What scripts load with
 * fetch() or XMLHttpRequest (GET), it lists in its net_request report; the
 * web reader downloads it with page_fetch and answers in the net_response ROM.
 * Memory, CPU time per step, and the whole time (wall_ms) are limited.
 *
 * ROM    net_response  "W1NR 1\n<seq> <status> <length>\n<body>": answer to a request
 * Report net_request   "net_request | id | ack: <last answer taken>" with
 *                      "request | seq | url" for each download the scripts wait for
 * ROM    bundle    "W1JS 1\n" followed by records "<kind> <length>\n<bytes>\n":
 *                  url (of the page), page (HTML), then src (script URL) and
 *                  js (its text) for each external script
 * Report rendered  the HTML after the scripts ran
 *        result    "result | id: N | state: ok|timeout|failed | ran: N | ..."
 * config "id", "time_ms" (default 6000), "memory_mb" (default 96),
 *        "virtual_ms" (page time for timers, default 5000)
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <os/reporter.h>
#include <report_session/connection.h>
#include <timer_session/connection.h>
#include <util/reconstructible.h>

#include <stdlib.h>
#include <string.h>

#include "engine.h"

extern char _binary_dom_js_start[];
extern char _binary_dom_js_end[];

namespace W1_script {

	struct Bundle
	{
		char const *url = nullptr;  size_t url_len  = 0;
		char const *page = nullptr; size_t page_len = 0;

		enum { MAX_SCRIPTS = 32 };
		Script   scripts[MAX_SCRIPTS] { };
		unsigned num_scripts = 0;
		bool     valid = false;

		/* records "<kind> <length>\n<bytes>\n" */
		Bundle(char const *s, size_t size)
		{
			char const *end = s + size;
			if (size < 7 || memcmp(s, "W1JS 1\n", 7) != 0) return;
			s += 7;
			while (s < end && *s) {   /* a ROM is padded with zeros up to a full page */
				char kind[8] { }; size_t k = 0;
				while (s < end && *s != ' ' && k + 1 < sizeof(kind)) kind[k++] = *s++;
				if (s >= end || *s != ' ') return;
				s++;
				size_t len = 0;
				while (s < end && *s >= '0' && *s <= '9') len = len*10 + size_t(*s++ - '0');
				if (s >= end || *s != '\n' || len > size_t(end - s - 1)) return;
				s++;
				char const *data = s;
				s += len;
				if (s < end && *s == '\n') s++;

				if      (!strcmp(kind, "url"))  { url = data;  url_len  = len; }
				else if (!strcmp(kind, "page")) { page = data; page_len = len; }
				else if (!strcmp(kind, "src") && num_scripts < MAX_SCRIPTS) {
					scripts[num_scripts] = { data, len, nullptr, 0 };
				}
				else if (!strcmp(kind, "js") && num_scripts < MAX_SCRIPTS && scripts[num_scripts].url) {
					scripts[num_scripts].text = data; scripts[num_scripts].len = len;
					num_scripts++;
				}
			}
			valid = url && page;
		}
	};

	struct Main;
}


struct W1_script::Main
{
	Genode::Env &_env;

	Genode::Attached_rom_dataspace _config { _env, "config" };
	Genode::Attached_rom_dataspace _bundle { _env, "bundle" };

	Timer::Connection _timer { _env };

	Genode::Expanding_reporter _result      { _env, "result", "result" };
	Genode::Expanding_reporter _net_request { _env, "net_request", "net_request" };

	/* answers to the scripts' requests, from the web reader */
	Genode::Constructible<Genode::Attached_rom_dataspace> _net_response { };

	/* the page after the scripts: stays reported until the reader ends the cell */
	Genode::Constructible<Report::Connection>         _rendered    { };
	Genode::Constructible<Genode::Attached_dataspace> _rendered_ds { };

	Genode::Constructible<Engine> _engine { };

	unsigned long _id = 0;
	unsigned _time_ms = 6000, _wall_ms = 30000;
	Genode::uint64_t _deadline = 0;
	unsigned _calls = 0;
	unsigned _delivered = 0;   /* last request answered */
	bool _timed_out = false, _done = false;

	Genode::Signal_handler<Main> _net_handler  { _env.ep(), *this, &Main::_handle_net_response };
	Genode::Signal_handler<Main> _wall_handler { _env.ep(), *this, &Main::_handle_wall_time };

	static int _interrupt(JSRuntime *, void *opaque)
	{
		Main &m = *(Main *)opaque;
		if (++m._calls % 8) return 0;   /* ask the timer now and then */
		if (m._timer.elapsed_ms() < m._deadline) return 0;
		m._timed_out = true;
		return 1;
	}

	void _cpu_budget() { _deadline = _timer.elapsed_ms() + _time_ms; }

	void _report(char const *state, Result const &r, size_t bytes)
	{
		_result.generate([&] (Genode::Generator &g) {
			g.attribute("id",        _id);
			g.attribute("state",     state);
			g.attribute("ran",       r.ran);
			g.attribute("missing",   r.missing);
			g.attribute("skipped",   r.skipped);
			g.attribute("blocked",   r.blocked);
			g.attribute("requested", r.requested);
			g.attribute("answered",  r.answered);
			g.attribute("errors",    r.errors);
			g.attribute("bytes",     (unsigned long)bytes);
		});
	}

	/* the requests the scripts wait for; 'ack' names the last answer taken */
	void _report_requests()
	{
		_net_request.generate([&] (Genode::Generator &g) {
			g.attribute("id",  _id);
			g.attribute("ack", _delivered);
			_engine->outstanding([&] (unsigned seq, char const *url, size_t len) {
				if (len >= 2000) return;
				g.node("request", [&] {
					g.attribute("seq", seq);
					g.attribute("url", Genode::String<2048>(Genode::Cstring(url, len)));
				});
			});
		});
	}

	void _finish(Result const &r)
	{
		if (_done) return;
		_done = true;

		char const *state = r.failed ? "failed" : (_timed_out || r.out_of_time) ? "timeout" : "ok";
		Genode::log("w1_script: ", state, ", ", r.ran, " scripts ran, ", r.missing, " missing, ",
		            r.requested, " requests (", r.answered, " answered), ", r.blocked, " refused, ",
		            r.errors, " errors, ", (unsigned long)r.html_len, " bytes",
		            r.failed ? ", " : "", r.failed ? (char const *)r.error : "");

		if (r.html && r.html_len) {
			_rendered.construct(_env, "rendered", r.html_len + 1);
			_rendered_ds.construct(_env.rm(), _rendered->dataspace());
			Genode::memcpy(_rendered_ds->local_addr<char>(), r.html, r.html_len);
			_rendered->submit(r.html_len);
			/* the result announces the page: first the page, then the result */
			_report(state, r, r.html_len);
			return;
		}
		_report(state, r, 0);
	}

	/* "W1NR 1\n<seq> <status> <length>\n<body>" */
	void _handle_net_response()
	{
		if (_done) return;
		_net_response->update();
		char const *s = _net_response->local_addr<char const>();
		size_t const size = _net_response->size();
		if (!_net_response->valid() || size < 7 || Genode::memcmp(s, "W1NR 1\n", 7) != 0) return;

		char const *p = s + 7, *end = s + size;
		auto number = [&] () {
			unsigned long v = 0;
			while (p < end && *p >= '0' && *p <= '9') v = v*10 + unsigned(*p++ - '0');
			if (p < end) p++;   /* separator */
			return v;
		};
		unsigned const seq    = unsigned(number());
		unsigned const status = unsigned(number());
		size_t   const len    = Genode::min(size_t(number()), size_t(end - p));
		if (seq <= _delivered) return;

		Libc::with_libc([&] {
			_cpu_budget();
			_engine->deliver(seq, status, p, len);
			_delivered = seq;
			unsigned const left = _engine->resume(2000);
			if (left == 0 || _timed_out) _finish(_engine->finish());
			else _report_requests();
		});
	}

	void _handle_wall_time()
	{
		if (_done) return;
		Genode::log("w1_script: time is up, the page as the scripts left it");
		Libc::with_libc([&] { _finish(_engine->finish()); });
	}

	Main(Genode::Env &env) : _env(env)
	{
		Genode::Node const &config = _config.node();
		_id = config.attribute_value("id", 0ul);
		_time_ms = config.attribute_value("time_ms", 6000u);
		_wall_ms = config.attribute_value("wall_ms", 30000u);
		unsigned const memory_mb  = config.attribute_value("memory_mb",  96u);
		unsigned const virtual_ms = config.attribute_value("virtual_ms", 5000u);

		Bundle const b(_bundle.local_addr<char const>(), _bundle.size());
		if (!b.valid) {
			Genode::error("w1_script: no page in the bundle");
			_report("failed", Result { }, 0);
			return;
		}
		Genode::log("w1_script: page of ", (unsigned long)b.page_len, " bytes, ", b.num_scripts, " scripts");

		Libc::with_libc([&] {
			char *url = (char *)malloc(b.url_len + 1);
			memcpy(url, b.url, b.url_len); url[b.url_len] = 0;

			_cpu_budget();
			_engine.construct(size_t(memory_mb) << 20, _interrupt, this);
			if (!_engine->valid()) { _report("failed", Result { }, 0); free(url); return; }

			Result const r = _engine->run(_binary_dom_js_start, size_t(_binary_dom_js_end - _binary_dom_js_start),
			                              b.page, b.page_len, url, b.scripts, b.num_scripts, virtual_ms);
			free(url);

			if (!r.pending) { _finish(r); return; }

			/* the scripts wait for downloads: the web reader brings them */
			_net_response.construct(_env, "net_response");
			_net_response->sigh(_net_handler);
			_timer.sigh(_wall_handler);
			_timer.trigger_once(Genode::uint64_t(_wall_ms)*1000);
			_report_requests();
		});
	}
};


/* QuickJS recurses deeply (parser, regular expressions, nested calls) */
Genode::size_t Libc::Component::stack_size() { return 960*1024; }   /* a Genode stack is at most 1 MiB */


void Libc::Component::construct(Libc::Env &env)
{
	static W1_script::Main main(env);
}
