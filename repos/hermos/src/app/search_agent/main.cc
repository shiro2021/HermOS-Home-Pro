/*
 * \brief  HermOS search agent, prototype
 *
 * The agent gets a question and a list of pages. For each page, it lets a
 * fresh F1 cell read the page, collects the card, and destroys the cell. Pages
 * that need JavaScript take a second way via a full browser. Finally, it
 * compares the answers.
 *
 * It is a coordinator without any intelligence. It never sees a web page, only
 * the cards of F1. It has no network and starts cells solely by generating the
 * configuration of a subordinate init, which decides what a cell can access.
 */

#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <os/reporter.h>
#include <timer_session/connection.h>

namespace Search_agent {
	using namespace Genode;
	struct Page;
	struct Main;
}


struct Search_agent::Page
{
	using Url   = String<512>;
	using Label = String<64>;
	using Value = String<64>;
	using Text  = String<600>;
	using State = String<24>;
	using Hash  = String<65>;

	enum class Stage { UNUSED, WAITING, PLAIN, WAITING_JS, JS, DONE };

	Stage stage = Stage::UNUSED;

	Url    url   { };
	Label  plain { };        /* ROM with the page as delivered by the server */
	Label  js    { };        /* ROM with the page as rendered by a browser */

	State  state { };        /* result of F1, or "timeout" */
	Value  value { };
	Text   text  { };
	Hash   hash  { };
	unsigned long from = 0, to = 0, hidden = 0;
	unsigned cover = 0;
	bool   used_js = false;

	Constructible<Attached_rom_dataspace> card { };

	Microseconds started { 0 };

	bool running() const { return stage == Stage::PLAIN || stage == Stage::JS; }
	bool waiting() const { return stage == Stage::WAITING || stage == Stage::WAITING_JS; }

	bool answered() const { return text.valid(); }

	Label cell_name(unsigned i) const {
		return Label("f1-", i, stage == Stage::JS ? "-js" : ""); }
};


struct Search_agent::Main
{
	static constexpr unsigned MAX_PAGES = 16;

	Env &_env;

	Attached_rom_dataspace _config { _env, "config" };

	Timer::Connection _timer { _env };

	Expanding_reporter _cells  { _env, "config", "cells",
	                             Expanding_reporter::Initial_buffer_size { 16*1024 } };
	Expanding_reporter _result { _env, "result", "result",
	                             Expanding_reporter::Initial_buffer_size { 32*1024 } };

	Page     _pages[MAX_PAGES] { };
	unsigned _num_pages = 0;
	unsigned _skipped   = 0;
	bool     _finished  = false;

	/* limits, a search must always come to an end */
	unsigned const _max_pages    = min(_config.node().attribute_value("max_pages",    8u), MAX_PAGES);
	unsigned const _max_parallel = max(_config.node().attribute_value("max_parallel", 2u), 1u);
	uint64_t const _page_timeout = _config.node().attribute_value("page_timeout_sec", 20u)*1000*1000ull;

	using Question = String<512>;
	Question const _question = _config.node().attribute_value("question", Question());

	Signal_handler<Main> _handler { _env.ep(), *this, &Main::_handle };

	void _handle_timeout(Duration) { _handle(); }

	Timer::One_shot_timeout<Main> _timeout { _timer, *this, &Main::_handle_timeout };

	uint64_t _now() { return _timer.curr_time().trunc_to_plain_us().value; }

	/**
	 * Tell the subordinate init which cells should exist
	 */
	void _update_cells()
	{
		static constexpr char const *PARENT_SERVICES[] = { "ROM", "PD", "RM", "CPU", "LOG", "Report" };
		static constexpr char const *CELL_SERVICES[]   = { "PD", "CPU", "LOG", "RM", "ROM" };

		_cells.generate([&] (Generator &g) {

			g.node("parent-provides", [&] {
				for (char const *s : PARENT_SERVICES)
					g.node("service", [&] { g.attribute("name", s); }); });

			for (unsigned i = 0; i < _num_pages; i++) {
				Page const &p = _pages[i];
				if (!p.running()) continue;

				g.node("start", [&] {
					g.attribute("name", p.cell_name(i));
					g.attribute("caps", 120);
					g.attribute("ram",  "16M");
					g.node("binary", [&] { g.attribute("name", "f1"); });
					g.node("config", [&] {
						g.attribute("url",       p.url);
						g.attribute("question",  _question);
						g.attribute("max_facts", 1);
						if (p.stage == Page::Stage::JS) g.attribute("rendered", true);
					});
					g.node("route", [&] {
						/* the cell reaches this single page and nothing else */
						g.node("service", [&] {
							g.attribute("name", "ROM");
							g.attribute("label", "page");
							g.node("parent", [&] {
								g.attribute("label", p.stage == Page::Stage::JS ? p.js : p.plain); });
						});
						g.node("service", [&] {
							g.attribute("name", "Report");
							g.node("parent", [&] { }); });
						for (char const *s : CELL_SERVICES)
							g.node("service", [&] {
								g.attribute("name", s);
								g.node("parent", [&] { }); });
					});
				});
			}
		});
	}

	void _import_card(Page &p, Node const &card)
	{
		p.state   = card.attribute_value("state",  Page::State());
		p.hash    = card.attribute_value("sha256", Page::Hash());
		p.hidden += card.attribute_value("hidden_bytes", 0ul);

		card.with_optional_sub_node("fact", [&] (Node const &fact) {
			p.cover = fact.attribute_value("cover", 0u);
			p.from  = fact.attribute_value("from", 0ul);
			p.to    = fact.attribute_value("to",   0ul);
			fact.with_optional_sub_node("text",  [&] (Node const &n) {
				p.text  = Page::Text (Node::Quoted_content(n)); });
			fact.with_optional_sub_node("value", [&] (Node const &n) {
				p.value = Page::Value(Node::Quoted_content(n)); });
		});
	}

	/**
	 * Decide what happens after F1 has read a page
	 */
	void _next_stage(Page &p)
	{
		bool const js_possible = p.stage == Page::Stage::PLAIN && p.js.valid();

		if (js_possible && (p.state == "needs_js" || p.state == "empty"))
			p.stage = Page::Stage::WAITING_JS;
		else
			p.stage = Page::Stage::DONE;
	}

	void _handle()
	{
		if (_finished) return;

		bool changed = false;
		unsigned running = 0;

		for (unsigned i = 0; i < _num_pages; i++) {
			Page &p = _pages[i];
			if (!p.running()) continue;

			p.card->update();
			Node const &card = p.card->node();

			if (card.has_type("card")) {
				_import_card(p, card);
				log("cell ", p.cell_name(i), ": ", p.state, p.answered() ? ", answer found" : "",
				    ", destroyed");
				_next_stage(p);
			}
			else if (_now() - p.started.value > _page_timeout) {
				p.state = "timeout";
				warning("cell ", p.cell_name(i), ": no result in time, destroyed");
				p.stage = Page::Stage::DONE;
			}
			else { running++; continue; }

			p.card.destruct();
			changed = true;
		}

		for (unsigned i = 0; i < _num_pages && running < _max_parallel; i++) {
			Page &p = _pages[i];
			if (!p.waiting()) continue;

			p.used_js = (p.stage == Page::Stage::WAITING_JS);
			p.stage   = p.used_js ? Page::Stage::JS : Page::Stage::PLAIN;
			p.started = Microseconds { _now() };

			log("cell ", p.cell_name(i), ": created for ", p.url,
			    p.used_js ? " (via browser)" : "");

			p.card.construct(_env, Page::Label("card-", i, p.used_js ? "-js" : "").string());
			p.card->sigh(_handler);
			running++;
			changed = true;
		}

		if (changed) _update_cells();

		if (running) { _timeout.schedule(Microseconds { 1000*1000 }); return; }

		_finished = true;
		_report_result();
	}

	static void _text(Generator &g, char const *type, auto const &s)
	{
		if (s.length() > 1)
			g.node(type, [&] { g.append_quoted(s.string(), s.length() - 1); });
	}

	/* notation of the same value differs in spaces only */
	static bool _same(Page::Value const &a, Page::Value const &b)
	{
		char const *x = a.string(), *y = b.string();
		for (;;) {
			while (*x == ' ') x++;
			while (*y == ' ') y++;
			if (*x != *y) return false;
			if (!*x) return true;
			x++; y++;
		}
	}

	void _report_result()
	{
		unsigned answered = 0, groups = 0;

		auto first_of_group = [&] (unsigned i) {
			if (!_pages[i].value.valid()) return true;   /* mere text stands for itself */
			for (unsigned k = 0; k < i; k++)
				if (_pages[k].answered() && _same(_pages[k].value, _pages[i].value)) return false;
			return true;
		};
		auto same_answer = [&] (unsigned i, unsigned k) {
			return i == k || (_pages[k].answered() && _pages[i].value.valid()
			               && _same(_pages[i].value, _pages[k].value)); };

		auto group_size = [&] (unsigned i) {
			unsigned n = 0;
			for (unsigned k = 0; k < _num_pages; k++) n += same_answer(i, k);
			return n;
		};
		for (unsigned i = 0; i < _num_pages; i++)
			if (_pages[i].answered()) { answered++; groups += first_of_group(i); }

		_result.generate([&] (Generator &g) {
			g.attribute("pages",    _num_pages);
			g.attribute("answered", answered);
			g.attribute("verdict",  !answered ? "no answer" : groups == 1
			                        ? (answered > 1 ? "sources agree" : "single source")
			                        : "sources differ");
			if (_skipped) g.attribute("skipped", _skipped);

			_text(g, "question", _question);

			/* the answer with the most sources first */
			for (unsigned size = _num_pages; size; size--)
				for (unsigned i = 0; i < _num_pages; i++) {
					if (!_pages[i].answered() || !first_of_group(i) || group_size(i) != size)
						continue;
					g.node("answer", [&] {
						g.attribute("sources", size);
						_text(g, "value", _pages[i].value);
						for (unsigned k = 0; k < _num_pages; k++) {
							if (!same_answer(i, k)) continue;
							Page const &p = _pages[k];
							g.node("evidence", [&] {
								g.attribute("cover", p.cover);
								g.attribute("from",  p.from);
								g.attribute("to",    p.to);
								if (p.used_js) g.attribute("via_browser", true);
								if (p.hidden)  g.attribute("warning", "page hides text");
								g.attribute("sha256", p.hash);
								_text(g, "url",  p.url);
								_text(g, "text", p.text);
							});
						}
					});
				}

			for (unsigned i = 0; i < _num_pages; i++) {
				Page const &p = _pages[i];
				if (p.answered()) continue;
				g.node("without-answer", [&] {
					g.attribute("reason", p.state == "ok" ? Page::State("nothing found") : p.state);
					_text(g, "url", p.url);
				});
			}
		});
		log("finished");
	}

	Main(Env &env) : _env(env)
	{
		_config.node().for_each_sub_node("page", [&] (Node const &node) {
			if (_num_pages == _max_pages) { _skipped++; return; }
			Page &p = _pages[_num_pages++];
			p.url   = node.attribute_value("url",   Page::Url());
			p.plain = node.attribute_value("plain", Page::Label());
			p.js    = node.attribute_value("js",    Page::Label());
			p.stage = Page::Stage::WAITING;
		});
		_handle();
	}
};


void Component::construct(Genode::Env &env) { static Search_agent::Main main(env); }
