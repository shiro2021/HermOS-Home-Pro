/*
 * \brief  Read a web page on behalf of the user
 *
 * The component connects the desktop, page_fetch, and W1. For each request, it
 *
 * 1. lets page_fetch download the page,
 * 2. creates a W1 cell that can read this single page and nothing else,
 * 3. turns the card of W1 into the text shown to the user, and
 * 4. destroys the cell.
 *
 * It has neither network access nor does it ever see the page itself, with
 * one exception for the W1 browser: when W1 finds that a page needs
 * JavaScript and the request allows scripts, the reader
 *
 * 5. lets page_fetch download the page's scripts,
 * 6. hands page and scripts to a script cell (w1_script) that runs them
 *    without network, and
 * 7. creates a W1 cell that reads the page as the scripts left it.
 *
 * For that, it copies the page and the scripts into one bundle. It does not
 * interpret them. While the scripts run, the reader also downloads what they
 * load with fetch() or XMLHttpRequest (GET, any site, at most 40 per page),
 * one after the other through page_fetch, and hands each answer to the
 * script cell. The script cell itself has no network access.
 *
 * A request with "search: yes" holds a question instead of an address. The reader lets a W1 cell list the
 * links of DuckDuckGo's result page, then reads the best pages one after the other, each in a fresh cell,
 * and shows the sentences that answer the question, word for word, with their sources. Pages without an
 * answer do not appear, and if there is none, it says so.
 *
 * ROM    request  "request | id: N" with the user's words as quoted "ask" node,
 *                  "browse: yes" asks for the whole page and its links (W1 browser):
 *                  the reader of the card then shows the page itself
 *        status   "<id>\n<state>\n<url>\n<charset>\n<detail>\n<bytes>\n"
 *        card     report of W1
 *        page, js_result  (only with scripts) the downloaded file, result of the script cell
 *        net_request      (only with scripts) downloads the scripts wait for
 * Report fetch    "<id>\n<url>\n"
 *        bundle   (only with scripts) page and scripts for the script cell
 *        net_response     (only with scripts) "W1NR 1\n<seq> <status> <length>\n<body>"
 *        cell     config of the init that hosts the W1 cell
 *        answer   "<id>\n<working|done|failed>\n<text>"
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <os/reporter.h>
#include <report_session/connection.h>
#include <base/attached_ram_dataspace.h>
#include <timer_session/connection.h>
#include <util/reconstructible.h>

#include <w1/ask.h>
#include <w1/search.h>
#include <w1/url.h>

namespace Web_reader {
	using namespace Genode;
	struct Raw_report;
	struct Text;
	struct Main;
}


struct Web_reader::Raw_report
{
	size_t const       _size;
	Report::Connection _report;
	Attached_dataspace _ds;

	Raw_report(Env &env, char const *label, size_t size)
	: _size(size), _report(env, label, size), _ds(env.rm(), _report.dataspace()) { }

	void submit(char const *s, size_t n)
	{
		n = min(n, _size);
		memcpy(_ds.local_addr<char>(), s, n);
		_report.submit(n);
	}

	/* a head followed by a body, without a copy in between */
	void submit(char const *head, size_t head_len, char const *body, size_t body_len)
	{
		head_len = min(head_len, _size);
		body_len = min(body_len, _size - head_len);
		memcpy(_ds.local_addr<char>(), head, head_len);
		if (body_len) memcpy(_ds.local_addr<char>() + head_len, body, body_len);
		_report.submit(head_len + body_len);
	}
};


/**
 * Text buffer that never cuts an UTF-8 character
 */
struct Web_reader::Text
{
	static constexpr size_t CAPACITY = 2000;

	char   buf[CAPACITY + 1] { };
	size_t len = 0;

	static bool _continuation(char c) { return (c & 0xc0) == 0x80; }

	static size_t _whole_chars(char const *s, size_t n, size_t max)
	{
		if (n <= max) return n;
		while (max && _continuation(s[max])) max--;
		return max;
	}

	void append(char const *s, size_t n)
	{
		n = _whole_chars(s, n, CAPACITY - len);
		memcpy(buf + len, s, n);
		len += n;
		buf[len] = 0;
	}

	void append(char const *s) { append(s, strlen(s)); }

	/**
	 * Append at most 'max' bytes, cut at a word, without line breaks
	 */
	void excerpt(char const *s, size_t max)
	{
		size_t const n = strlen(s);
		size_t end = _whole_chars(s, n, max);
		if (end < n) {
			size_t space = end;
			while (space && s[space] != ' ') space--;
			if (space > max/2) end = space;
		}
		for (size_t i = 0; i < end; i++) {
			char const c = s[i];
			if ((unsigned char)c >= 0x20 || (c == '\n' || c == '\t')) {
				char const out = (c == '\n' || c == '\t') ? ' ' : c;
				if (len < CAPACITY) { buf[len++] = out; buf[len] = 0; }
			}
		}
		if (end < n) append("...");
	}
};


struct Web_reader::Main
{
	using Id    = unsigned long;
	using Line  = String<2048>;
	using State = String<32>;
	using Name  = String<64>;

	static constexpr uint64_t FETCH_TIMEOUT_SEC = 150, READ_TIMEOUT_SEC = 30;

	Env &_env;

	Attached_rom_dataspace _request { _env, "request" };
	Attached_rom_dataspace _status  { _env, "status" };
	Attached_rom_dataspace _card    { _env, "card" };

	Raw_report _fetch  { _env, "fetch",  4096 };
	Raw_report _answer { _env, "answer", 4096 };

	Expanding_reporter _cell { _env, "config", "cell",
	                           Expanding_reporter::Initial_buffer_size { 8192 } };

	Timer::Connection _timer { _env };

	enum class Stage { IDLE, FETCHING, READING, SCRIPT_FETCHING, SCRIPTING } _stage = Stage::IDLE;

	Id _id = 0;

	/*
	 * Search: number of the download and cell within the request. page_fetch and W1 know only this
	 * number, so the answer for one page is never taken for that of another.
	 */
	static constexpr unsigned MAX_TRIES = 6, WANTED_PAGES = 3, MAX_HITS = 6;
	static constexpr uint64_t PAGE_TIMEOUT_SEC = 25;

	struct Hit { String<340> text { }; String<90> source { }; unsigned cover = 0; };

	bool     _search   = false;
	unsigned _step     = 0;      /* 0: result page, 1...: pages */
	unsigned _found    = 0;      /* pages worth reading */
	Line     _results[MAX_TRIES] { };
	unsigned _pages_read = 0;
	Hit      _hits[MAX_HITS] { };
	unsigned _num_hits = 0;

	Id _job() const { return _search ? _id*100 + _step : _id; }

	bool _browse = false;   /* whole page and links for the W1 browser, no question */

	/*
	 * Scripts (W1 browser only): page and scripts go into one bundle for the
	 * script cell; the W1 cell then reads the page the scripts made
	 */
	static constexpr size_t   MAX_BUNDLE = 32*1024*1024, MAX_SCRIPT = 16*1024*1024;   /* app bundles reach 10 MB */
	static constexpr unsigned MAX_SCRIPTS = 16;
	static constexpr uint64_t SCRIPT_TIMEOUT_SEC = 120;

	bool _scripts_allowed = false;   /* the request says so */
	bool _rendered        = false;   /* the W1 cell reads the page after its scripts */

	Constructible<Attached_rom_dataspace> _page_rom  { };
	Constructible<Attached_rom_dataspace> _js_result { };
	Constructible<Attached_ram_dataspace> _bundle_ram { };
	Constructible<Raw_report>             _bundle    { };
	size_t   _bundle_len = 0;
	Line     _scripts[MAX_SCRIPTS] { };
	unsigned _num_scripts = 0, _next_script = 0, _scripts_fetched = 0;
	unsigned _scripts_ran = 0, _network_blocked = 0;

	/* downloads for the scripts: one at a time, each answer taken before the next */
	static constexpr unsigned MAX_NET = 40;
	Constructible<Attached_rom_dataspace> _net_request  { };
	Constructible<Raw_report>             _net_response { };
	unsigned _net_answered = 0;   /* last request answered */
	unsigned _net_fetching = 0;   /* request being downloaded, or 0 */
	unsigned _net_count    = 0;
	unsigned _scripts_requested = 0;

	Constructible<W1::Ask> _ask { };

	Line   _url     { };   /* after redirects */
	Name   _charset { };
	size_t _bytes = 0;

	Signal_handler<Main> _request_handler { _env.ep(), *this, &Main::_handle_request };
	Signal_handler<Main> _status_handler  { _env.ep(), *this, &Main::_handle_status };
	Signal_handler<Main> _card_handler    { _env.ep(), *this, &Main::_handle_card };
	Signal_handler<Main> _js_handler      { _env.ep(), *this, &Main::_handle_js_result };
	Signal_handler<Main> _net_handler     { _env.ep(), *this, &Main::_handle_net_request };

	Timer::One_shot_timeout<Main> _timeout { _timer, *this, &Main::_handle_timeout };

	bool _question() const { return _ask->question[0] != 0; }

	/**
	 * Host name without scheme and path
	 */
	static Name _host(char const *url)
	{
		char const *s = url;
		for (char const *p = url; *p; p++)
			if (p[0] == '/' && p[1] == '/') { s = p + 2; break; }
		size_t n = 0;
		while (s[n] && s[n] != '/' && s[n] != '?' && s[n] != '#') n++;
		return Name(Cstring(s, n));
	}

	void _report_answer(char const *state, Text const &text)
	{
		String<64> const head { _id, "\n", state, "\n" };
		static char buf[64 + Text::CAPACITY];
		size_t const n = head.length() - 1;
		memcpy(buf, head.string(), n);
		memcpy(buf + n, text.buf, text.len);
		_answer.submit(buf, n + text.len);
	}

	void _working(char const *what, Name const &host)
	{
		Text t { };
		t.append(what);
		t.append(host.string());
		t.append("...");
		_report_answer("working", t);
	}

	bool _timeout_again = false;
	bool _in_timeout = false;   /* a timeout must not be discarded from its own handler */

	void _finish(char const *state, Text const &text)
	{
		_stage = Stage::IDLE;
		if (!_in_timeout) _timeout.discard();
		/*
		 * The browser reads the card while it is shown: its cell lives until the next
		 * request replaces it (that cell still reaches its page and nothing else).
		 */
		if (!_browse || strcmp(state, "done") != 0) _destroy_cell();
		_report_answer(state, text);
	}

	void _fail(char const *reason, State const &state)
	{
		/* one page of a search that cannot be read does not matter, the next one may */
		if (_search && _step) {
			log("search ", _id, ": page ", _step, " not read (", state, ")");
			_next_page();
			return;
		}
		log("request ", _id, ": failed, ", state);
		Text t { };
		t.append(_search ? "Internet search" : _host(_ask.constructed() ? _ask->url : "").string());
		t.append("\n");
		t.append(reason);
		_finish("failed", t);
	}

	void _handle_timeout(Duration)
	{
		_in_timeout = true;
		_handle_timeout_stage();
		_in_timeout = false;
		if (_timeout_again) {
			_timeout_again = false;
			_timeout.schedule(Microseconds { PAGE_TIMEOUT_SEC*1000*1000 });
		}
	}

	void _handle_timeout_stage()
	{
		if (_stage == Stage::FETCHING) _fail("The page did not arrive in time.", "timeout");
		if (_stage == Stage::READING)  _fail("W1 did not finish reading the page.", "read timeout");
		if (_stage == Stage::SCRIPT_FETCHING) _fail("The page's scripts did not arrive in time.", "script timeout");
		if (_stage == Stage::SCRIPTING) _fail("The page's scripts did not finish in time.", "script timeout");
	}

	static constexpr char const *PARENT_SERVICES[] = { "ROM", "PD", "RM", "CPU", "LOG", "Report", "Timer" };

	void _with_cell_config(auto const &fn)
	{
		_cell.generate([&] (Generator &g) {
			g.node("parent-provides", [&] {
				for (char const *s : PARENT_SERVICES)
					g.node("service", [&] { g.attribute("name", s); }); });
			fn(g);
		});
	}

	void _destroy_cell() { _with_cell_config([&] (Generator &) { }); }

	void _create_cell()
	{
		_with_cell_config([&] (Generator &g) {
			if (_rendered) _js_start(g);
			g.node("start", [&] {
				g.attribute("name", "w1");
				g.attribute("version", _job());
				g.attribute("caps", 150);
				g.attribute("ram", String<32>((_browse || _search ? 24 : 16) + (_bytes >> 20)*(_browse ? 16 : 12), "M"));
				g.node("config", [&] {
					g.attribute("id",          _job());
					g.attribute("url",         _url);
					if (_rendered) {
						g.attribute("rendered", true);   /* the scripts ran already */
						g.attribute("charset",  "utf-8");
					} else if (_charset.length() > 1) g.attribute("charset", _charset);
					g.attribute("content",     true);
					if (_search && !_step) {
						g.attribute("max_facts",   0);
						g.attribute("links",       true);
						g.attribute("max_content", 1);
					} else if (_browse) {
						g.attribute("max_facts",   0);
						g.attribute("links",       true);
						g.attribute("max_content", 600000);
					} else {
						g.attribute("question",    (char const *)_ask->question);
						g.attribute("max_facts",   3);
						g.attribute("max_content", 1500);
					}
				});
				g.node("route", [&] {
					g.node("service", [&] {
						g.attribute("name", "ROM");
						g.attribute("label", "page");
						g.node("parent", [&] { g.attribute("label", _rendered ? "rendered" : "page"); }); });
					for (char const *s : PARENT_SERVICES)
						g.node("service", [&] {
							g.attribute("name", s);
							g.node("parent", [&] { }); });
				});
			});
		});
	}

	void _fetch_url(char const *url)
	{
		String<Line::capacity() + 64> const out { _job(), "\n", Cstring(url), "\n" };
		_fetch.submit(out.string(), out.length() - 1);
	}

	/************
	 ** Search **
	 ************/

	void _start_search(char const *question)
	{
		_step = _found = _pages_read = _num_hits = 0;
		_ask.construct("");
		copy_cstring(_ask->question, question, sizeof(_ask->question));

		static char url[Line::capacity()];
		if (!_question() || !W1::Search::address(url, sizeof(url), question)) {
			_fail("There is nothing to search for.", "no words");
			return;
		}
		log("search ", _id, ": started");
		_stage = Stage::FETCHING;
		_timeout.schedule(Microseconds { 2*PAGE_TIMEOUT_SEC*1000*1000 });
		_working("Searching with ", "DuckDuckGo");
		_fetch_url(url);
	}

	/* the result page: remember the best places, one per site */
	void _take_results(Node const &card)
	{
		Line wiki { };   /* read last, only if the other places do not fill the three pages */
		card.with_optional_sub_node("links", [&] (Node const &links) {
			links.for_each_sub_node("link", [&] (Node const &link) {
				if (_found == MAX_TRIES) return;
				Line const url = link.attribute_value("url", Line());
				static char to[Line::capacity()];
				if (!W1::Search::destination(to, sizeof(to), url.string())) return;
				for (unsigned i = 0; i < _found; i++)
					if (W1::Search::same_host(_results[i].string(), to)) return;
				if (W1::Search::host_is(W1::Search::host(to), "wikipedia.org")) {
					if (wiki.length() <= 1) wiki = Line(Cstring(to));
					return;
				}
				_results[_found++] = Line(Cstring(to));
			});
		});
		if (wiki.length() > 1) {
			if (_found == MAX_TRIES) _found--;
			_results[_found++] = wiki;
		}
		log("search ", _id, ": ", _found, " places to look at");
		if (!_found) { _fail("The search found nothing, or DuckDuckGo refuses automatic questions right now.", "no results"); return; }
		_next_page();
	}

	void _next_page()
	{
		if (_step >= _found || _pages_read >= WANTED_PAGES) { _finish_search(); return; }
		_step++;
		_stage = Stage::FETCHING;
		if (_in_timeout) _timeout_again = true;   /* scheduled when the handler returns */
		else _timeout.schedule(Microseconds { PAGE_TIMEOUT_SEC*1000*1000 });
		_working("Reading ", _host(_results[_step - 1].string()));
		_fetch_url(_results[_step - 1].string());
	}

	/* a page was read: keep the sentences that cover most of the question */
	void _take_facts(Node const &card)
	{
		_pages_read++;
		unsigned taken = 0;
		card.for_each_sub_node("fact", [&] (Node const &fact) {
			unsigned const cover = fact.attribute_value("cover", 0u);
			if (taken == 2 || _num_hits == MAX_HITS || cover < 50) return;
			Hit h { };
			h.cover = cover;
			Text t { };
			_with_text(fact, "text", [&] (char const *s) { t.excerpt(s, 320); });
			if (!t.len) return;
			h.text = Cstring(t.buf);
			Text from { };
			from.append(_host(_url.string()).string());
			_with_text(card, "published", [&] (char const *s) { from.append(", "); from.excerpt(s, 10); });
			h.source = Cstring(from.buf);
			for (unsigned i = 0; i < _num_hits; i++) if (_hits[i].text == h.text) return;
			_hits[_num_hits++] = h;
			taken++;
		});
		log("search ", _id, ": page ", _step, " read, ", taken, " sentences");
		_next_page();
	}

	void _finish_search()
	{
		Text t { };
		t.append(_num_hits ? "Found on the internet\n" : "Not found\n");
		t.append(String<64>(_pages_read, _pages_read == 1 ? " page read" : " pages read").string());
		if (_num_hits) t.append(", word for word from them:");
		t.append("\n");

		/* best first: how much of the question a sentence covers, then the order of the search */
		for (unsigned shown = 0; shown < _num_hits && shown < 4; shown++) {
			unsigned best = MAX_HITS;
			for (unsigned i = 0; i < _num_hits; i++)
				if (_hits[i].cover && (best == MAX_HITS || _hits[i].cover > _hits[best].cover)) best = i;
			if (best == MAX_HITS) break;
			t.append("\n- "); t.append(_hits[best].text.string());
			t.append("\n   "); t.append(_hits[best].source.string());
			_hits[best].cover = 0;
		}
		if (!_num_hits) {
			t.append("\nNo sentence on these pages answers the question, and I do not want to guess.\nI looked at:");
			for (unsigned i = 0; i < _step; i++) {
				t.append(i ? ", " : " "); t.append(_host(_results[i].string()).string()); }
			t.append("\n\nOther words may help, or search with Iris.");
		}
		log("search ", _id, ": done, ", _pages_read, " pages, ", _num_hits, " sentences");
		_finish("done", t);
	}

	void _handle_request()
	{
		_request.update();
		Node const &node = _request.node();
		if (!node.has_type("request")) return;

		Id const id = node.attribute_value("id", 0ul);
		if (!id || id == _id) return;
		_id = id;
		_browse = node.attribute_value("browse", false);
		_scripts_allowed = _browse && node.attribute_value("scripts", false);
		_rendered = false;
		_bundle.destruct();
		_bundle_ram.destruct();

		String<W1::Ask::MAX> words { };
		node.with_optional_sub_node("ask", [&] (Node const &n) {
			words = String<W1::Ask::MAX>(Node::Quoted_content(n)); });

		/* a new request replaces the current one */
		_destroy_cell();
		_search = node.attribute_value("search", false) && !_browse;
		if (_search) { _start_search(words.string()); return; }
		_ask.construct(words.string());

		if (!_ask->valid) {
			_fail("There is no web address in that.", "no address");
			return;
		}

		log("request ", _id, ": fetching", _question() ? ", with question" : "");
		_stage = Stage::FETCHING;
		_timeout.schedule(Microseconds { FETCH_TIMEOUT_SEC*1000*1000 });
		_working("Fetching ", _host(_ask->url));
		_fetch_url(_ask->url);
	}

	/**
	 * Return line 'n' of the status ROM
	 */
	template <typename STRING>
	STRING _status_line(unsigned n) const
	{
		char const *s = _status.local_addr<char const>();
		size_t const size = _status.size();
		size_t begin = 0;
		for (; n && begin < size && s[begin]; begin++) if (s[begin] == '\n') n--;
		if (n) return STRING();
		size_t len = 0;
		while (begin + len < size && s[begin + len] && s[begin + len] != '\n') len++;
		return STRING(Cstring(s + begin, len));
	}

	void _handle_status()
	{
		_status.update();
		if (_stage == Stage::SCRIPT_FETCHING && _status.valid()) { _handle_script_status(); return; }
		if (_stage == Stage::SCRIPTING && _net_fetching && _status.valid()) { _handle_net_status(); return; }
		if (_stage != Stage::FETCHING || !_status.valid()) return;

		if (_status_line<Name>(0) != Name(_job())) return;

		State const state  = _status_line<State>(1);
		Name  const detail = _status_line<Name>(4);

		if (state == "ok") {
			_url     = _status_line<Line>(2);
			_charset = _status_line<Name>(3);
			Name const bytes = _status_line<Name>(5);
			_bytes = 0;
			ascii_to(bytes.string(), _bytes);
			if (!_bytes) { _fail("The page is empty.", "empty"); return; }

			log("request ", _id, ": reading ", _bytes, " bytes in a cell of its own");
			_stage = Stage::READING;
			_timeout.schedule(Microseconds { READ_TIMEOUT_SEC*1000*1000 });
			_working("Reading ", _host(_url.string()));
			_create_cell();
			return;
		}

		struct { char const *state, *text; } const reasons[] = {
			{ "no_host",         "No such address, or no internet connection." },
			{ "no_connection",   "The server does not answer." },
			{ "timeout",         "The server took too long." },
			{ "bad_certificate", "The server cannot prove that it is the right one (bad certificate). "
			                     "Nothing was read." },
			{ "private_address", "This address leads into the local network. W1 only reads public web pages." },
			{ "too_large",       "The page is larger than 3 MB." },
			{ "bad_address",     "This is not a usable web address." } };

		for (auto const &r : reasons)
			if (state == r.state) { _fail(r.text, state); return; }

		if (state == "http_error") {
			_fail(detail == "404" || detail == "410"
			      ? "This page does not exist (any more)."
			      : String<100>("The server reports error ", detail, ".").string(), state);
			return;
		}
		if (state == "not_a_page") {
			_fail(String<128>("This is not a web page but a file (", detail, ").").string(), state);
			return;
		}
		_fail(String<128>("The page could not be loaded. ", detail).string(), state);
	}

	static void _with_text(Node const &node, char const *type, auto const &fn)
	{
		using Quoted = String<2048>;
		node.with_optional_sub_node(type, [&] (Node const &n) {
			Quoted const s { Node::Quoted_content(n) };
			if (s.length() > 1) fn(s.string()); });
	}

	void _handle_card()
	{
		_card.update();
		if (_stage != Stage::READING) return;

		Node const &card = _card.node();
		if (!card.has_type("card") || card.attribute_value("id", 0ul) != _job()) return;

		State const state = card.attribute_value("state", State());

		if (state == "needs_js" && _scripts_allowed && !_rendered) { _start_scripts(); return; }
		if (state == "needs_js" && _rendered) {
			_fail("Even with its scripts, this page shows no text. Its scripts may need a login, "
			      "POST requests, or more than 40 downloads. NetSurf may show more of it.", state);
			return;
		}

		struct { char const *state, *text; } const reasons[] = {
			{ "needs_js", "This page is empty without JavaScript. Open it in the browser." },
			{ "login",    "This page wants a login. Open it in the browser." },
			{ "blocked",  "The server refuses automatic readers. Open it in the browser." },
			{ "empty",    "There is no text on this page." },
			{ "not_html", "This is not a web page." },
			{ "unsupported_charset", "The page uses a character set that W1 cannot read yet." },
			{ "out_of_memory",       "The page is too complex for W1." } };

		for (auto const &r : reasons)
			if (state == r.state) { _fail(r.text, state); return; }

		if (_search) { if (_step) _take_facts(card); else _take_results(card); return; }

		Text t { };
		_with_text(card, "title", [&] (char const *s) { t.excerpt(s, 160); });
		if (!t.len) t.append(_host(_url.string()).string());

		/* the W1 browser draws the card itself */
		if (_browse) {
			log("request ", _id, ": done, page for the browser", _rendered ? ", after its scripts" : "");
			if (_rendered) {
				t.append("\n");
				t.append(String<96>("scripts: ", _scripts_ran, " ran, ", _net_count,
				                    " downloads").string());
			}
			_finish("done", t);
			return;
		}
		t.append("\n");
		t.append(_host(_url.string()).string());
		_with_text(card, "published", [&] (char const *s) {
			t.append(", "); t.excerpt(s, 10); });
		t.append("\n");

		unsigned facts = 0;
		card.for_each_sub_node("fact", [&] (Node const &fact) {
			facts++;
			t.append("\n- ");
			_with_text(fact, "heading", [&] (char const *s) { t.excerpt(s, 80); t.append(": "); });
			_with_text(fact, "text",    [&] (char const *s) { t.excerpt(s, 320); });
		});

		if (_question() && !facts)
			t.append("\nThe page does not answer that. It begins with:\n");

		if (!facts) {
			size_t used = 0;
			_with_text(card, "description", [&] (char const *s) {
				t.append("\n"); t.excerpt(s, 300); t.append("\n"); used += 300; });
			card.with_optional_sub_node("content", [&] (Node const &content) {
				content.for_each_sub_node([&] (Node const &block) {
					if (used > 700) return;
					String<2048> const s { Node::Quoted_content(block) };
					if (s.length() < 2) return;
					t.append("\n"); t.excerpt(s.string(), 400);
					used += min(s.length(), size_t(400));
				});
			});
		}

		t.append("\n\n");
		if (facts)
			t.append(String<96>("Word for word from the page, ", facts,
			                    facts == 1 ? " place." : " places.").string());
		else if (!_question())
			t.append("Add a question after the address to get the matching facts.");

		log("request ", _id, ": done, ", facts, " facts, cell destroyed");
		_finish("done", t);
	}

	/*************
	 ** Scripts **
	 *************/

	void _append(char const *s, size_t n)
	{
		if (!_bundle_ram.constructed() || n > MAX_BUNDLE - _bundle_len) return;
		memcpy(_bundle_ram->local_addr<char>() + _bundle_len, s, n);
		_bundle_len += n;
	}

	void _record(char const *kind, char const *data, size_t n)
	{
		String<32> const head { kind, " ", n, "\n" };
		_append(head.string(), head.length() - 1);
		_append(data, n);
		_append("\n", 1);
	}

	bool _room_for(size_t n) const { return n + 64 <= MAX_BUNDLE - _bundle_len; }

	static bool _ieq(char const *a, char const *b, size_t n)
	{
		for (size_t i = 0; i < n; i++) if (W1::lower(W1::u8(a[i])) != W1::u8(b[i])) return false;
		return true;
	}

	/**
	 * Collect the addresses of the page's external classic scripts
	 */
	void _scan_scripts(char const *html, size_t n)
	{
		_num_scripts = 0;
		static char url_mem[4096];
		for (size_t i = 0; i + 8 < n && _num_scripts < MAX_SCRIPTS; i++) {
			if (html[i] != '<' || !_ieq(html + i + 1, "script", 6)) continue;
			size_t j = i + 7;
			if (j < n && html[j] != ' ' && html[j] != '\t' && html[j] != '\n' && html[j] != '\r' && html[j] != '>') continue;

			W1::Str src { }, type { };
			bool nomodule = false;
			while (j < n && html[j] != '>') {
				while (j < n && W1::space(W1::u8(html[j]))) j++;
				size_t const k0 = j;
				while (j < n && !W1::space(W1::u8(html[j])) && html[j] != '=' && html[j] != '>') j++;
				W1::Str const key { html + k0, j - k0 };
				W1::Str val { };
				if (j < n && html[j] == '=') {
					j++;
					char const q = (j < n && (html[j] == '"' || html[j] == '\'')) ? html[j++] : 0;
					size_t const v0 = j;
					while (j < n && (q ? html[j] != q : (!W1::space(W1::u8(html[j])) && html[j] != '>'))) j++;
					val = W1::Str(html + v0, j - v0);
					if (q && j < n) j++;
				}
				if (key.n == 3 && _ieq(key.p, "src", 3))      src  = val;
				if (key.n == 4 && _ieq(key.p, "type", 4))     type = val;
				if (key.n == 8 && _ieq(key.p, "nomodule", 8)) nomodule = true;
				if (j == k0) j++;
			}
			(void)nomodule;
			bool const classic = !type.n || _ieq(type.p, "text/javascript", min(type.n, size_t(15)))
			                  || _ieq(type.p, "application/javascript", min(type.n, size_t(22)));
			if (!src.n || !classic) continue;

			W1::Arena arena(url_mem, sizeof(url_mem));
			W1::Text out; out.init(arena, sizeof(url_mem) - 64);
			W1::Str const abs = W1::resolve_url(out, W1::Str(_url.string(), _url.length() - 1), src);
			if (abs.n && abs.n < Line::capacity() - 1)
				_scripts[_num_scripts++] = Line(Cstring(abs.p, abs.n));
		}
	}

	void _start_scripts()
	{
		try {
			if (!_page_rom.constructed())  _page_rom.construct(_env, "page");
			if (!_js_result.constructed()) { _js_result.construct(_env, "js_result"); _js_result->sigh(_js_handler); }
			if (!_net_request.constructed()) { _net_request.construct(_env, "net_request"); _net_request->sigh(_net_handler); }
			_bundle_ram.construct(_env.ram(), _env.rm(), MAX_BUNDLE);
		} catch (...) {
			_fail("This page needs JavaScript, and there is no room to run it.", "no script cell");
			return;
		}
		_page_rom->update();
		if (!_page_rom->valid() || _page_rom->size() < _bytes) {
			_fail("This page needs JavaScript, and its page went missing.", "no page");
			return;
		}
		_bundle_len = 0;
		_append("W1JS 1\n", 7);
		_record("url",  _url.string(), _url.length() - 1);
		_record("page", _page_rom->local_addr<char const>(), _bytes);

		_scan_scripts(_page_rom->local_addr<char const>(), _bytes);
		_next_script = _scripts_fetched = 0;

		log("request ", _id, ": the page needs JavaScript, ", _num_scripts, " scripts to fetch");
		_destroy_cell();
		_stage = Stage::SCRIPT_FETCHING;
		_timeout.schedule(Microseconds { SCRIPT_TIMEOUT_SEC*1000*1000 });
		_working("Loading the scripts of ", _host(_url.string()));
		_fetch_next_script();
	}

	Name _script_fetch_id() const { return Name(_id, "-", _next_script); }

	void _fetch_next_script()
	{
		if (_next_script >= _num_scripts) { _run_scripts(); return; }
		String<2048 + 64> const out { _script_fetch_id(), "\n", _scripts[_next_script], "\n" };
		_fetch.submit(out.string(), out.length() - 1);
	}

	void _handle_script_status()
	{
		if (_status_line<Name>(0) != _script_fetch_id()) return;

		State const state = _status_line<State>(1);
		size_t bytes = 0;
		ascii_to(_status_line<Name>(5).string(), bytes);

		if (state == "ok" && bytes && bytes <= MAX_SCRIPT && _room_for(bytes + _scripts[_next_script].length())) {
			_page_rom->update();
			if (_page_rom->valid() && _page_rom->size() >= bytes) {
				Line const &u = _scripts[_next_script];
				_record("src", u.string(), u.length() - 1);
				_record("js",  _page_rom->local_addr<char const>(), bytes);
				_scripts_fetched++;
			}
		}
		_next_script++;
		_fetch_next_script();
	}

	/* the script cell: stays while W1 reads its page (its reports would go away with it) */
	void _js_start(Generator &g)
	{
		g.node("start", [&] {
			g.attribute("name", "js");
			g.attribute("version", _id);
			g.attribute("caps", 250);
			g.attribute("ram", "300M");
			g.node("binary", [&] { g.attribute("name", "w1_script"); });
			g.node("config", [&] {
				g.attribute("ld_verbose", true);   /* load addresses in the log, to find crashes */
				g.attribute("id",         _id);
				g.attribute("time_ms",    8000);
				g.attribute("memory_mb",  224);
				g.attribute("virtual_ms", 5000);
				g.attribute("wall_ms",    45000);   /* with the downloads for its scripts */
				/*
				 * Without a 'libc' node, Genode's libc takes 0 as the size of the application's
				 * stack (Config::from_node), and the cell faults at 0xfffffffffffffff8 before its
				 * first line. The size is what w1_script asks for: at most 1 MiB, see there.
				 */
				g.node("vfs", [&] { g.node("dir", [&] { g.attribute("name", "dev");
					g.node("log", [&] { }); g.node("null", [&] { }); }); });
				g.node("libc", [&] {
					g.attribute("stdout", "/dev/log"); g.attribute("stderr", "/dev/log");
					g.node("stack", [&] { g.attribute("size", "960K"); }); });
			});
			g.node("route", [&] {
				g.node("service", [&] {
					g.attribute("name", "ROM");
					g.attribute("label", "bundle");
					g.node("parent", [&] { g.attribute("label", "bundle"); }); });
				g.node("service", [&] {
					g.attribute("name", "ROM");
					g.attribute("label", "net_response");
					g.node("parent", [&] { g.attribute("label", "net_response"); }); });
				for (char const *s : PARENT_SERVICES)
					g.node("service", [&] {
						g.attribute("name", s);
						g.node("parent", [&] { }); });
			});
		});
	}

	void _run_scripts()
	{
		log("request ", _id, ": running the page's scripts (", _scripts_fetched, " of ", _num_scripts,
		    " fetched) in a cell without network");
		_stage = Stage::SCRIPTING;
		_working("Running the scripts of ", _host(_url.string()));

		_net_answered = _net_fetching = _net_count = 0;
		_net_response.destruct();
		_bundle.construct(_env, "bundle", _bundle_len);
		_bundle->submit(_bundle_ram->local_addr<char const>(), _bundle_len);

		_with_cell_config([&] (Generator &g) { _js_start(g); });
	}

	void _handle_js_result()
	{
		_js_result->update();
		if (_stage != Stage::SCRIPTING || !_js_result->valid()) return;

		Node const &r = _js_result->node();
		if (!r.has_type("result") || r.attribute_value("id", 0ul) != _id) return;

		State const state = r.attribute_value("state", State());
		size_t const bytes = r.attribute_value("bytes", 0ul);
		_scripts_ran       = r.attribute_value("ran", 0u);
		_network_blocked   = r.attribute_value("blocked", 0u);
		_scripts_requested = r.attribute_value("requested", 0u);

		log("request ", _id, ": scripts ", state, ", ", _scripts_ran, " ran, ", bytes, " bytes");

		if (!bytes) { _fail("The page's scripts could not run.", "script failed"); return; }

		/* the bundle is no longer needed: the W1 cell reads what the scripts made */
		_bundle.destruct();
		_bundle_ram.destruct();

		_rendered = true;
		_bytes    = bytes;
		_stage    = Stage::READING;
		_timeout.schedule(Microseconds { READ_TIMEOUT_SEC*1000*1000 });
		_working("Reading ", _host(_url.string()));
		_create_cell();
	}

	/**
	 * The script cell lists what its scripts wait for: download the next one
	 * once it has taken the previous answer
	 */
	void _handle_net_request()
	{
		_net_request->update();
		if (_stage != Stage::SCRIPTING || _net_fetching || !_net_request->valid()) return;

		Node const &n = _net_request->node();
		if (!n.has_type("net_request") || n.attribute_value("id", 0ul) != _id) return;
		if (n.attribute_value("ack", 0u) != _net_answered) return;   /* previous answer not taken yet */

		unsigned next = 0;
		Line url { };
		n.for_each_sub_node("request", [&] (Node const &r) {
			unsigned const seq = r.attribute_value("seq", 0u);
			if (seq > _net_answered && (!next || seq < next)) {
				next = seq;
				url  = r.attribute_value("url", Line());
			}
		});
		if (!next) return;

		bool const http = !strcmp(url.string(), "http://", 7) || !strcmp(url.string(), "https://", 8);
		if (_net_count >= MAX_NET || !http) { _answer_net(next, 0, nullptr, 0); return; }

		_net_count++;
		_net_fetching = next;
		/* more time for the page while its scripts load data */
		_timeout.schedule(Microseconds { SCRIPT_TIMEOUT_SEC*1000*1000 });
		_working("Loading data for ", _host(_url.string()));
		String<2048 + 64> const out { _id, "-n", next, "\n", url, "\n" };
		_fetch.submit(out.string(), out.length() - 1);
	}

	void _handle_net_status()
	{
		if (_status_line<Name>(0) != Name(_id, "-n", _net_fetching)) return;

		State const state  = _status_line<State>(1);
		Name  const detail = _status_line<Name>(4);
		size_t bytes = 0;
		ascii_to(_status_line<Name>(5).string(), bytes);

		unsigned status = 0;
		if (state == "ok") status = 200;
		else if (state == "http_error") ascii_to(detail.string(), status);

		char const *body = nullptr;
		if (state == "ok" && bytes) {
			_page_rom->update();
			if (_page_rom->valid() && _page_rom->size() >= bytes) body = _page_rom->local_addr<char const>();
			else bytes = 0;
		} else bytes = 0;

		log("request ", _id, ": script download ", _net_fetching, " (", state, ", ", bytes, " bytes)");
		unsigned const seq = _net_fetching;
		_net_fetching = 0;
		_answer_net(seq, status, body, bytes);
	}

	void _answer_net(unsigned seq, unsigned status, char const *body, size_t bytes)
	{
		String<64> const head { "W1NR 1\n", seq, " ", status, " ", bytes, "\n" };
		size_t const len = head.length() - 1 + bytes;
		try {
			_net_response.destruct();
			_net_response.construct(_env, "net_response", len + 1);
			_net_response->submit(head.string(), head.length() - 1, body, bytes);
		} catch (...) { error("no room for a script download of ", bytes, " bytes"); }
		_net_answered = seq;
		_handle_net_request();   /* the next one may be listed already */
	}

	Main(Env &env) : _env(env)
	{
		_request.sigh(_request_handler);
		_status .sigh(_status_handler);
		_card   .sigh(_card_handler);

		_destroy_cell();
		log("ready");
		_handle_request();
	}
};


void Component::construct(Genode::Env &env) { static Web_reader::Main main(env); }
