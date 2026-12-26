/*
 * \brief  Drives web_reader without network
 *
 * Plays both the desktop (requests) and page_fetch (pages and states come from
 * the config), and prints the answers.
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <os/reporter.h>
#include <report_session/connection.h>

using namespace Genode;

struct Main
{
	Env &_env;

	Attached_rom_dataspace _config { _env, "config" };
	Attached_rom_dataspace _fetch  { _env, "fetch" };
	Attached_rom_dataspace _answer { _env, "answer" };

	struct Raw
	{
		size_t size; Report::Connection report; Attached_dataspace ds;
		Raw(Env &env, char const *l, size_t s) : size(s), report(env, l, s), ds(env.rm(), report.dataspace()) { }
		void submit(char const *s, size_t n) {
			n = min(n, size); memcpy(ds.local_addr<char>(), s, n); report.submit(n); }
	};

	Raw _page { _env, "page", 3*1024*1024 }, _status { _env, "status", 8192 };

	Expanding_reporter _request { _env, "request", "request" };

	unsigned _step = 0;

	/* requests come from the desktop, only deliver the page */
	bool const _passive = _config.node().attribute_value("passive", false);

	Signal_handler<Main> _fetch_handler  { _env.ep(), *this, &Main::_handle_fetch };
	Signal_handler<Main> _answer_handler { _env.ep(), *this, &Main::_handle_answer };

	void _with_step(auto const &fn)
	{
		unsigned i = 0;
		_config.node().for_each_sub_node("step", [&] (Node const &n) { if (++i == _step) fn(n); });
	}

	void _next()
	{
		_step++;
		if (_passive) return;
		bool exists = false;
		_with_step([&] (Node const &n) {
			exists = true;
			String<512> const ask = n.attribute_value("ask", String<512>());
			_request.generate([&] (Generator &g) {
				g.attribute("id", _step);
				if (n.attribute_value("search", false)) g.attribute("search", true);
				g.node("ask", [&] { g.append_quoted(ask.string(), ask.length() - 1); }); });
		});
		if (!exists) log("all steps finished");
	}

	void _handle_fetch()
	{
		_fetch.update();
		if (!_fetch.valid()) return;
		char const *s = _fetch.local_addr<char const>();
		unsigned id = 0; size_t const n = ascii_to(s, id);
		if (!n) return;
		log("fetch request: ", Cstring(s + n + 1));

		/* a search downloads several pages: number of the step, then two digits for the page */
		bool search = false;
		_with_step([&] (Node const &node) { search = node.attribute_value("search", false); });
		if (search) {
			if (id/100 != _step) return;
			unsigned i = 0;
			_with_step([&] (Node const &node) {
				node.for_each_sub_node("result", [&] (Node const &r) { if (i++ == id % 100) _deliver(id, r); }); });
			return;
		}
		if (id != _step) return;
		_with_step([&] (Node const &node) { _deliver(id, node); });
	}

	void _deliver(unsigned id, Node const &node)
	{
			using S = String<128>;
			S const state = node.attribute_value("state", S("ok"));
			if (state == "silent") return;   /* the page never arrives */
			size_t bytes = 0;
			if (node.has_attribute("page")) {
				Attached_rom_dataspace rom { _env, node.attribute_value("page", S()).string() };
				bytes = rom.size();
				while (bytes && !rom.local_addr<char const>()[bytes - 1]) bytes--;
				_page.submit(rom.local_addr<char const>(), bytes);
			} else if (state != "ok") _page.submit("", 0);
			String<512> const out { id, "\n", state, "\n", node.attribute_value("url", S("https://shop.example/x")),
			                        "\n\n", node.attribute_value("detail", S()), "\n", bytes, "\n" };
			_status.submit(out.string(), out.length() - 1);
	}

	void _handle_answer()
	{
		_answer.update();
		if (!_answer.valid()) return;
		char const *s = _answer.local_addr<char const>();
		unsigned id = 0; size_t const n = ascii_to(s, id);
		if (id != _step || !n) return;
		bool const working = !strcmp(s + n + 1, "working", 7);
		log("answer ", Cstring(s, 3500));
		if (!working && !_passive) { log("-- end of answer ", id); _next(); }
	}

	Main(Env &env) : _env(env)
	{
		_fetch.sigh(_fetch_handler);
		_answer.sigh(_answer_handler);
		_next();
	}
};

void Component::construct(Env &env) { static Main main(env); }
