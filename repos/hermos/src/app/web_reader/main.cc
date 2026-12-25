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
 * It has neither network access nor does it ever see the page itself.
 *
 * ROM    request  "request | id: N" with the user's words as quoted "ask" node,
 *                  "browse: yes" asks for the whole page and its links (W1 browser):
 *                  the reader of the card then shows the page itself
 *        status   "<id>\n<state>\n<url>\n<charset>\n<detail>\n<bytes>\n"
 *        card     report of W1
 * Report fetch    "<id>\n<url>\n"
 *        cell     config of the init that hosts the W1 cell
 *        answer   "<id>\n<working|done|failed>\n<text>"
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <os/reporter.h>
#include <report_session/connection.h>
#include <timer_session/connection.h>

#include <w1/ask.h>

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

	enum class Stage { IDLE, FETCHING, READING } _stage = Stage::IDLE;

	Id _id = 0;

	bool _browse = false;   /* whole page and links for the W1 browser, no question */

	Constructible<W1::Ask> _ask { };

	Line   _url     { };   /* after redirects */
	Name   _charset { };
	size_t _bytes = 0;

	Signal_handler<Main> _request_handler { _env.ep(), *this, &Main::_handle_request };
	Signal_handler<Main> _status_handler  { _env.ep(), *this, &Main::_handle_status };
	Signal_handler<Main> _card_handler    { _env.ep(), *this, &Main::_handle_card };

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

	void _finish(char const *state, Text const &text)
	{
		_stage = Stage::IDLE;
		_timeout.discard();
		/*
		 * The browser reads the card while it is shown: its cell lives until the next
		 * request replaces it (that cell still reaches its page and nothing else).
		 */
		if (!_browse || strcmp(state, "done") != 0) _destroy_cell();
		_report_answer(state, text);
	}

	void _fail(char const *reason, State const &state)
	{
		log("request ", _id, ": failed, ", state);
		Text t { };
		t.append(_host(_ask.constructed() ? _ask->url : "").string());
		t.append("\n");
		t.append(reason);
		_finish("failed", t);
	}

	void _handle_timeout(Duration)
	{
		if (_stage == Stage::FETCHING) _fail("The page did not arrive in time.", "timeout");
		if (_stage == Stage::READING)  _fail("W1 did not finish reading the page.", "read timeout");
	}

	static constexpr char const *PARENT_SERVICES[] = { "ROM", "PD", "RM", "CPU", "LOG", "Report" };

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
			g.node("start", [&] {
				g.attribute("name", "w1");
				g.attribute("version", _id);
				g.attribute("caps", 150);
				g.attribute("ram", String<32>((_browse ? 24 : 16) + (_bytes >> 20)*(_browse ? 16 : 12), "M"));
				g.node("config", [&] {
					g.attribute("id",          _id);
					g.attribute("url",         _url);
					if (_charset.length() > 1) g.attribute("charset", _charset);
					g.attribute("content",     true);
					if (_browse) {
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
						g.node("parent", [&] { g.attribute("label", "page"); }); });
					for (char const *s : PARENT_SERVICES)
						g.node("service", [&] {
							g.attribute("name", s);
							g.node("parent", [&] { }); });
				});
			});
		});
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

		String<W1::Ask::MAX> words { };
		node.with_optional_sub_node("ask", [&] (Node const &n) {
			words = String<W1::Ask::MAX>(Node::Quoted_content(n)); });

		/* a new request replaces the current one */
		_destroy_cell();
		_ask.construct(words.string());

		if (!_ask->valid) {
			_fail("There is no web address in that.", "no address");
			return;
		}

		log("request ", _id, ": fetching", _question() ? ", with question" : "");
		_stage = Stage::FETCHING;
		_timeout.schedule(Microseconds { FETCH_TIMEOUT_SEC*1000*1000 });
		_working("Fetching ", _host(_ask->url));

		String<W1::Ask::MAX + 64> const out { _id, "\n", Cstring(_ask->url), "\n" };
		_fetch.submit(out.string(), out.length() - 1);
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
		if (_stage != Stage::FETCHING || !_status.valid()) return;

		if (_status_line<Name>(0) != Name(_id)) return;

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
		if (!card.has_type("card") || card.attribute_value("id", 0ul) != _id) return;

		State const state = card.attribute_value("state", State());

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

		Text t { };
		_with_text(card, "title", [&] (char const *s) { t.excerpt(s, 160); });
		if (!t.len) t.append(_host(_url.string()).string());

		/* the W1 browser draws the card itself */
		if (_browse) {
			log("request ", _id, ": done, page for the browser");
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
