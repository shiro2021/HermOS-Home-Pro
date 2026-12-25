/*
 * \brief  W1 script cell: runs a page's scripts, without network
 *
 * The web reader starts this component in the cell of a page that W1 found to
 * need JavaScript. It gets the page and the scripts the page loads in one ROM,
 * runs them with QuickJS against W1's DOM (dom.js), and reports the page as
 * the scripts left it. A W1 cell then reads that page instead of the original.
 *
 * The component has no network, no files, and no GUI. Scripts that try to
 * reach the network get an error. Memory and time are limited.
 *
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

	Genode::Expanding_reporter _result { _env, "result", "result" };

	/* the page after the scripts: stays reported until the reader ends the cell */
	Genode::Constructible<Report::Connection>         _rendered    { };
	Genode::Constructible<Genode::Attached_dataspace> _rendered_ds { };

	unsigned long _id = 0;
	Genode::uint64_t _deadline = 0;
	unsigned _calls = 0;
	bool _timed_out = false;

	static int _interrupt(JSRuntime *, void *opaque)
	{
		Main &m = *(Main *)opaque;
		if (++m._calls % 8) return 0;   /* ask the timer now and then */
		if (m._timer.elapsed_ms() < m._deadline) return 0;
		m._timed_out = true;
		return 1;
	}

	void _report(char const *state, Result const &r, size_t bytes)
	{
		_result.generate([&] (Genode::Generator &g) {
			g.attribute("id",      _id);
			g.attribute("state",   state);
			g.attribute("ran",     r.ran);
			g.attribute("missing", r.missing);
			g.attribute("skipped", r.skipped);
			g.attribute("blocked", r.blocked);
			g.attribute("errors",  r.errors);
			g.attribute("bytes",   (unsigned long)bytes);
		});
	}

	Main(Genode::Env &env) : _env(env)
	{
		Genode::log("w1_script: started, bundle of ", _bundle.size(), " bytes");
		Genode::Node const &config = _config.node();
		_id = config.attribute_value("id", 0ul);
		unsigned const time_ms    = config.attribute_value("time_ms",    6000u);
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
			Genode::log("w1_script: in libc");
			char *url = (char *)malloc(b.url_len + 1);
			Genode::log("w1_script: malloc ok");
			memcpy(url, b.url, b.url_len); url[b.url_len] = 0;

			_deadline = _timer.elapsed_ms() + time_ms;
			Engine engine(size_t(memory_mb) << 20, _interrupt, this);
			if (!engine.valid()) { _report("failed", Result { }, 0); return; }
			Genode::log("w1_script: engine ready, running");

			Result const r = engine.run(_binary_dom_js_start, size_t(_binary_dom_js_end - _binary_dom_js_start),
			                            b.page, b.page_len, url, b.scripts, b.num_scripts, virtual_ms);
			free(url);

			char const *state = r.failed ? "failed" : (_timed_out || r.out_of_time) ? "timeout" : "ok";
			Genode::log("w1_script: ", state, ", ", r.ran, " scripts ran, ", r.missing, " missing, ",
			            r.blocked, " network uses blocked, ", r.errors, " errors, ",
			            (unsigned long)r.html_len, " bytes",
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
		});
	}
};


/* QuickJS recurses deeply (parser, regular expressions, nested calls) */
Genode::size_t Libc::Component::stack_size() { return 960*1024; }   /* a Genode stack is at most 1 MiB */


void Libc::Component::construct(Libc::Env &env)
{
	static W1_script::Main main(env);
}
