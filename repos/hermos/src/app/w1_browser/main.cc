/*
 * \brief  Iris: the HermOS web browser, built around the W1 web engine
 *
 * The browser draws pages as W1 delivers them and lets the user follow their
 * links. It has neither network nor a parser. For each page it reports a
 * request to its own web_reader, which lets page_fetch download the page and
 * creates a W1 cell that reads it. What reaches the browser is W1's card:
 * the text of the page in blocks, and the links within it.
 *
 *   w1_browser --request--> web_reader --fetch--> page_fetch (network)
 *        ^                      |                     |
 *        +------- card -------- w1 cell <---- page ---+
 *
 * Report request  "request | id: N | browse: yes" with the address as quoted "ask"
 * ROM    answer   "<id>\n<working|done|failed>\n<text>" from web_reader
 *        card     W1's card of the page
 * ROM    Inter-Regular.ttf, Inter-SemiBold.ttf, Inter-Medium.ttf
 * config "start" address loaded at startup (CI test), optional
 */

#include <base/attached_dataspace.h>
#include <base/attached_ram_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/heap.h>
#include <base/log.h>
#include <gui_session/connection.h>
#include <input/event.h>
#include <input/keycodes.h>
#include <os/reporter.h>
#include <timer_session/connection.h>
#include <report_session/connection.h>
#include <util/reconstructible.h>
#include <util/string.h>

#include <w1/ask.h>

#include "pages.h"

namespace W1_browser {
	using namespace Genode;
	struct Main;
}


struct W1_browser::Main
{
	using Url = String<2048>;

	static constexpr unsigned MAX_HISTORY = 64;
	static constexpr size_t   GLYPH_BYTES = 6u << 20;

	Env &_env;

	Heap _heap { _env.ram(), _env.rm() };

	Attached_rom_dataspace _config { _env, "config" };
	Attached_rom_dataspace _answer { _env, "answer" };
	Attached_rom_dataspace _card   { _env, "card" };

	Attached_rom_dataspace _font_rom[3] { { _env, "Inter-Regular.ttf" },
	                                      { _env, "Inter-SemiBold.ttf" },
	                                      { _env, "Inter-Medium.ttf" } };
	W1b::Font _fonts[3] { };

	Constructible<Expanding_reporter> _done_report { };

	Expanding_reporter _request { _env, "request", "request",
	                              Expanding_reporter::Initial_buffer_size { 4096 } };

	/* downloads: written by a component that sees Videos, Music, and Downloads, and nothing else */
	bool const _can_load { _config.node().attribute_value("downloads", false) };
	Constructible<Report::Connection> _load_report { };
	Constructible<Attached_dataspace> _load_report_ds { };
	Constructible<Attached_rom_dataspace> _load_state { };
	unsigned   _load_id = 0;
	bool       _load_runs = false, _load_page = false, _own_page = false;
	String<2048> _file_url { };                    /* the file the page on the screen offers */
	String<160>  _load_name { };                   /* "Videos/Big Buck Bunny.mp4" */

	Timer::Connection _timer { _env };

	/* glyphs stay, documents and their layout come and go */
	Attached_ram_dataspace _glyph_ram { _env.ram(), _env.rm(),
	                                    GLYPH_BYTES + sizeof(W1b::Glyph_cache::Glyph)*W1b::Glyph_cache::SLOTS + 4096 };
	W1b::Pool        _glyph_pool { _glyph_ram.local_addr<W1b::u8>(), _glyph_ram.size(), 0 };
	W1b::Glyph_cache _gc { };

	Constructible<Attached_ram_dataspace> _doc_ram { };
	W1b::Pool     _doc_pool { };
	W1b::Document _doc { };
	W1b::Layout   _lay { };

	/* GUI */
	Gui::Connection _gui { _env, "w1_browser" };
	Gui::View_id const _view { 1 };
	bool _view_created = false;
	Constructible<Attached_dataspace> _fb { };
	int _w = 0, _h = 0;

	/* navigation */
	unsigned long _req_id  = 0;
	bool          _loading = false;
	Url           _url     { };            /* of the page shown, or being loaded */
	Url           _history[MAX_HISTORY] { };
	unsigned      _hist_len = 0, _hist_pos = 0;   /* _history[_hist_pos - 1] is shown */
	String<160>   _status  { };
	String<64>    _status_right { };
	String<64>    _scripts_note { };   /* for the page being loaded */
	int           _scroll  = 0;

	/* address field */
	enum { ADDR_MAX = 1024 };
	char   _addr[ADDR_MAX] { };
	size_t _addr_len = 0, _cursor = 0;
	bool   _addr_focus = false, _select_all = false;

	/* input */
	int  _mx = -1, _my = -1;
	bool _ctrl = false, _alt = false, _shift = false;
	int  _hover_link = -1;
	W1b::Chrome::Button _hover_button = W1b::Chrome::NONE;
	unsigned _tick = 0;

	Signal_handler<Main> _info_handler   { _env.ep(), *this, &Main::_handle_info };
	Signal_handler<Main> _input_handler  { _env.ep(), *this, &Main::_handle_input };
	Signal_handler<Main> _answer_handler { _env.ep(), *this, &Main::_handle_answer };
	Signal_handler<Main> _card_handler   { _env.ep(), *this, &Main::_handle_card };
	Signal_handler<Main> _load_handler   { _env.ep(), *this, &Main::_handle_load };
	Signal_handler<Main> _timer_handler  { _env.ep(), *this, &Main::_handle_timer };

	int _page_y() const { return W1b::Chrome::BAR_H; }
	int _page_h() const { return max(0, _h - W1b::Chrome::BAR_H - W1b::Chrome::STATUS_H); }

	/*******************
	 ** Documents     **
	 *******************/

	/**
	 * Make room for a document of 'bytes' text, 'blocks' blocks and 'links' links
	 */
	bool _new_doc(size_t bytes, unsigned blocks, unsigned links)
	{
		_own_page = false;      /* until one of our own writers says otherwise */
		W1b::u32 const runs  = W1b::u32(bytes/3 + blocks*2 + 2048);
		W1b::u32 const decos = blocks*2 + 64;
		size_t const size = bytes + 64 + sizeof(W1b::Block)*(blocks + 2) + sizeof(W1b::Link)*(links + 2)
		                  + sizeof(W1b::Run)*runs + sizeof(W1b::Deco)*decos + 16*1024;
		_doc_ram.destruct();
		_doc = W1b::Document { };
		_lay = W1b::Layout { };
		try { _doc_ram.construct(_env.ram(), _env.rm(), size); }
		catch (...) { error("w1_browser: no memory for a page of ", bytes, " bytes"); return false; }
		_doc_pool = { _doc_ram->local_addr<W1b::u8>(), size, 0 };
		return _doc.init(_doc_pool, bytes, blocks, links) && _lay.init(_doc_pool, runs, decos);
	}

	void _layout()
	{
		if (!_doc.valid() || _w <= 0) return;
		W1b::Layouter(_doc, _lay, _gc).run(_w, "");
		_clamp_scroll();
	}

	void _clamp_scroll()
	{
		int const max_scroll = max(0, _lay.height - _page_h());
		_scroll = min(max(0, _scroll), max_scroll);
	}

	void _show_start_page()
	{
		if (_new_doc(16*1024, 64, 32)) W1b::write_start_page(_doc);
		_scroll = 0;
		_layout();
	}

	void _show_message(char const *heading, char const *text, bool js_hint)
	{
		size_t const n = strlen(text) + _url.length() + 1024;
		_load_page = false;
		if (_new_doc(n, 16, 4)) W1b::write_message_page(_doc, heading, text, _url.string(), js_hint);
		_own_page = true;
		_scroll = 0;
		_layout();
	}

	/*******************
	 ** Navigation    **
	 *******************/

	static bool _starts_with(char const *s, char const *prefix)
	{
		return strcmp(s, prefix, strlen(prefix)) == 0;
	}

	static int _hex(char c)
	{
		if (c >= '0' && c <= '9') return c - '0';
		if (c >= 'a' && c <= 'f') return c - 'a' + 10;
		if (c >= 'A' && c <= 'F') return c - 'A' + 10;
		return -1;
	}

	/**
	 * DuckDuckGo's result links go through a page that needs JavaScript:
	 * take the destination from its 'uddg' parameter
	 */
	static Url _unwrap_redirect(Url const &url)
	{
		char const *s = url.string();
		if (!(_starts_with(s, "https://duckduckgo.com/l/") || _starts_with(s, "https://html.duckduckgo.com/l/")))
			return url;
		char const *p = s;
		for (; *p; p++)
			if ((p[0] == '?' || p[0] == '&') && _starts_with(p + 1, "uddg=")) break;
		if (!*p) return url;
		p += 6;
		char out[2048]; size_t n = 0;
		for (; *p && *p != '&' && n + 1 < sizeof(out); p++) {
			if (*p == '%' && _hex(p[1]) >= 0 && _hex(p[2]) >= 0) {
				out[n++] = char(_hex(p[1])*16 + _hex(p[2])); p += 2;
			} else out[n++] = (*p == '+') ? ' ' : *p;
		}
		out[n] = 0;
		return Url(Cstring(out));
	}

	static Url _search_url(char const *words)
	{
		static char const hexd[] = "0123456789ABCDEF";
		char out[1600]; size_t n = 0;
		char const *base = "https://html.duckduckgo.com/html/?q=";
		for (char const *b = base; *b; ) out[n++] = *b++;
		for (char const *p = words; *p && n + 4 < sizeof(out); p++) {
			unsigned char const c = (unsigned char)*p;
			bool const plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
			                || c == '-' || c == '_' || c == '.' || c == '~';
			if (plain)         out[n++] = char(c);
			else if (c == ' ') out[n++] = '+';
			else { out[n++] = '%'; out[n++] = hexd[c >> 4]; out[n++] = hexd[c & 15]; }
		}
		out[n] = 0;
		return Url(Cstring(out));
	}

	/**
	 * What the user typed: a web address, or words to search for
	 */
	static Url _address_for(char const *typed)
	{
		while (*typed == ' ') typed++;
		if (_starts_with(typed, "w1:")) return Url(typed);
		/* without a colon: not everybody finds it on the keyboard */
		static char const *const names[] = { "free films", "free music", "hermos films" };
		for (char const *name : names) {
			char const *t = typed, *n = name;
			while (*n && (*t | 0x20) == *n) { ++t; ++n; }
			while (*t == ' ') ++t;
			if (!*n && !*t) return Url("w1:free");
		}
		W1::Ask const ask(typed);
		if (ask.valid && !ask.question[0]) return Url(Cstring(ask.url));
		return _search_url(typed);
	}

	/*******************
	 ** Downloads     **
	 *******************/

	/* films and music are not even tried as a page */
	static bool _is_media(Url const &url)
	{
		char const *s = url.string(), *dot = nullptr;
		for (char const *p = s; *p && *p != '?' && *p != '#'; p++) { if (*p == '.') dot = p; if (*p == '/') dot = nullptr; }
		if (!dot) return false;
		char e[8] { }; size_t n = 0;
		for (char const *p = dot; *p && *p != '?' && *p != '#'; p++) { if (n == 7) return false; e[n++] = (*p >= 'A' && *p <= 'Z') ? char(*p + 32) : *p; }
		static char const *const list[] = { ".mp4", ".mkv", ".webm", ".avi", ".mov", ".mp3", ".flac", ".wav", ".ogg", ".oga", ".opus", ".m4a", ".aac", ".zip", ".iso", ".pdf" };
		for (char const *x : list) if (!strcmp(e, x)) return true;
		return false;
	}

	void _file_page(char const *heading, char const *name, char const *text, char const *action, char const *label)
	{
		int const scroll = _load_page ? _scroll : 0;
		if (_new_doc(strlen(text) + _file_url.length() + 2048, 16, 4))
			W1b::write_file_page(_doc, heading, name, _file_url.string(), text, action, label);
		_own_page = true; _scroll = scroll;
		_layout();
	}

	void _offer_file(Url const &url, char const *kind)
	{
		_loading = false; _req_id++; _url = url; _file_url = url; _load_page = false;
		_set_address(url.string());
		_status = String<160>(""); _status_right = String<64>("");
		if (!_can_load)
			_file_page("This is a file", "", "Files can be downloaded once HermOS is installed on a disk. "
			           "The live system would lose them.", nullptr, "");
		else if (_load_runs)
			_file_page("This is a file", "", "Another download is still running. This one can start afterwards.", nullptr, "");
		else
			_file_page("This is a file", kind, "It can be downloaded into Videos, Music, or Downloads. "
			           "Files from the internet can be harmful: download only what you trust.", "w1:load", "Download");
	}

	void _send_load(char const *what)
	{
		String<2100> const s { _load_id, "\n", what, "\n" };
		memcpy(_load_report_ds->local_addr<char>(), s.string(), s.length());
		_load_report->submit(s.length());
	}

	void _handle_load()
	{
		_load_state->update();
		if (!_load_state->valid()) return;
		String<400> const s { Cstring(_load_state->local_addr<char const>(), min(_load_state->size(), size_t(399))) };
		/* "<id> load <have> <size> <name>" or "<id> done <result> <name>" */
		char const *p = s.string();
		auto word = [&] { char const *b = p; while (*p && *p != ' ') p++; String<64> const w { Cstring(b, size_t(p - b)) }; if (*p) p++; return w; };
		unsigned id = 0; ascii_to(word().string(), id);
		if (id != _load_id || !_load_runs) return;
		String<64> const kind = word();
		if (kind == "load") {
			unsigned long have = 0, size = 0; ascii_to(word().string(), have); ascii_to(word().string(), size);
			_load_name = String<160>(Cstring(p));
			auto mb = [] (unsigned long b) { return String<24>(b >> 20, ".", ((b & 0xfffff)*10) >> 20, " MB"); };
			String<100> const text = size ? String<100>(mb(have), " of ", mb(size), "  (", have/(size/100 + 1), " %)") : String<100>(mb(have));
			_status_right = size ? String<64>("Download ", have/(size/100 + 1), " %") : String<64>("Download ", mb(have));
			if (_load_page) _file_page("Downloading", _load_name.string(), text.string(), "w1:cancel", "Cancel");
			_render();
			return;
		}
		String<64> const result = word(); _load_name = String<160>(Cstring(p));
		_load_runs = false;
		struct { char const *r, *text; } const why[] = {
			{ "no_network",      "The server cannot be reached." },
			{ "bad_certificate", "The server cannot prove that it is the right one (bad certificate). Nothing was kept." },
			{ "not_found",       "This file does not exist (any more)." },
			{ "a_page",          "The server sent a web page instead of the file. It may want a login." },
			{ "private_address", "This address leads into the local network. Iris loads only from the public internet." },
			{ "disk_full",       "The disk is full. Nothing was kept." },
			{ "stopped",         "Stopped. Nothing was kept." },
			{ "no_folder",       "The folder cannot be written." } };
		char const *text = "The connection broke off too often. Nothing was kept.";
		for (auto const &w : why) if (result == w.r) text = w.text;
		bool const ok = result == "ok";
		log("w1_browser: download ", result);         /* the name stays out of the log */
		String<300> const where { "It is in Home/", _load_name, ". ",
			strcmp(_load_name.string(), "Downloads/", 10) ? "Open Lira to play it." : "Open Files to see it." };
		_status_right = String<64>(ok ? "Download complete" : "Download not complete");
		/* nobody has to watch it: the desktop says when it is there */
		if (!_done_report.constructed()) _done_report.construct(_env, "load_done", "load_done");
		_done_report->generate([&] (Generator &g) {
			g.attribute("nr", _load_id); g.attribute("ok", ok); g.attribute("name", _load_name); });
		if (_load_page) _file_page(ok ? "Downloaded" : "Not downloaded", _load_name.string(), ok ? where.string() : text,
		                           ok ? nullptr : "w1:load", "Try again");
		_render();
	}

	/* only for links of Iris' own pages: a web page must never start a download by itself */
	void _own_action(Url const &url)
	{
		if (url == "w1:load" && _can_load && !_load_runs && _file_url.length() > 1) {
			_load_id++; _load_runs = _load_page = true;
			_file_page("Downloading", "", "Connecting...", "w1:cancel", "Cancel");
			_send_load(_file_url.string());
			log("w1_browser: download started");
		}
		if (url == "w1:cancel" && _load_runs) _send_load("cancel");
	}

	void _request_page(Url const &url)
	{
		if (_is_media(url)) { _offer_file(url, ""); return; }
		_load_page = false;
		_req_id++;
		_loading = true;
		_url = url;
		_status = String<160>("Connecting...");
		_scripts_note = String<64>();
		_set_address(url.string());
		_request.generate([&] (Generator &g) {
			g.attribute("id", _req_id);
			g.attribute("browse", true);
			g.attribute("scripts", true);   /* run in a cell without network, if W1 finds them needed */
			g.node("ask", [&] { g.append_quoted(url.string(), url.length() - 1); });
		});
		_timer.trigger_periodic(50*1000);
		log("w1_browser: request ", _req_id);   /* the address stays out of the log */
	}

	void _show(Url const &url)
	{
		if (url == "w1:free") {
			_loading = false; _url = url; _req_id++;
			_set_address(""); _status = String<160>(""); _load_page = false;
			if (_new_doc(8192, 32, 8)) W1b::write_free_page(_doc);
			_own_page = true; _scroll = 0;
			_layout();
			return;
		}
		if (url == "w1:start") {
			_load_page = false;
			_loading = false; _url = url; _req_id++;
			_set_address("");
			_status = String<160>("");
			_status_right = String<64>("");
			_show_start_page();
			_own_page = true;
			return;
		}
		_request_page(url);
	}

	void _navigate(Url const &target)
	{
		Url const url = _unwrap_redirect(target);
		char const *s = url.string();
		if (url == "w1:load" || url == "w1:cancel") { if (_own_page) _own_action(url); return; }
		if (!_starts_with(s, "http://") && !_starts_with(s, "https://") && !_starts_with(s, "w1:")) {
			_status = String<160>("W1 opens web pages only (http and https).");
			return;
		}
		/* a new page drops the pages one could go forward to */
		if (_hist_pos == MAX_HISTORY) {
			for (unsigned i = 1; i < MAX_HISTORY; i++) _history[i - 1] = _history[i];
			_hist_pos--;
		}
		_history[_hist_pos++] = url;
		_hist_len = _hist_pos;
		_scroll = 0;
		_show(url);
	}

	void _back()
	{
		if (_hist_pos < 2) return;
		_hist_pos--;
		_scroll = 0;
		_show(_history[_hist_pos - 1]);
	}

	void _forward()
	{
		if (_hist_pos >= _hist_len) return;
		_hist_pos++;
		_scroll = 0;
		_show(_history[_hist_pos - 1]);
	}

	void _reload()
	{
		if (_loading) {   /* stop: the answer of this request is no longer awaited */
			_req_id++;
			_loading = false;
			_status = String<160>("Stopped.");
			return;
		}
		if (_hist_pos) _show(_history[_hist_pos - 1]);
	}

	void _set_address(char const *s)
	{
		_addr_len = min(strlen(s), size_t(ADDR_MAX - 1));
		memcpy(_addr, s, _addr_len);
		_addr[_addr_len] = 0;
		_cursor = _addr_len;
	}

	/*******************
	 ** Web reader    **
	 *******************/

	/* line 'n' of the answer ROM */
	template <typename S>
	S _answer_line(unsigned n) const
	{
		char const *s = _answer.local_addr<char const>();
		size_t const size = _answer.size();
		size_t b = 0;
		for (; n && b < size && s[b]; b++) if (s[b] == '\n') n--;
		if (n) return S();
		size_t len = 0;
		while (b + len < size && s[b + len] && s[b + len] != '\n') len++;
		return S(Cstring(s + b, len));
	}

	void _handle_answer()
	{
		_answer.update();
		if (!_answer.valid()) return;

		unsigned long id = 0;
		ascii_to(_answer.local_addr<char const>(), id);
		if (id != _req_id) return;

		String<16>  const state = _answer_line<String<16>>(1);
		String<400> const text  = _answer_line<String<400>>(2);
		String<400> const why   = _answer_line<String<400>>(3);

		/* the page's scripts ran (in a cell without network) */
		if (state == "done" && strcmp(why.string(), "scripts:", 8) == 0) {
			_scripts_note = String<64>("W1  ·  page scripts ran in their own cell");
			if (!_loading) { _status_right = _scripts_note; _render(); }
		}
		if (!_loading) return;

		if (state == "working") { _status = String<160>(text); _render(); return; }

		static char const file[] = "This is not a web page but a file (";
		if (state == "failed" && strcmp(why.string(), file, sizeof(file) - 1) == 0) {
			String<80> kind { Cstring(why.string() + sizeof(file) - 1) };
			char k[80] { }; copy_cstring(k, kind.string(), sizeof k); for (char &c : k) if (c == ')') c = 0;
			_offer_file(_url, k);
			_render();
			return;
		}

		if (state == "failed") {
			_loading = false;
			_status = String<160>("Not loaded.");
			bool js = false;   /* web_reader suggests the browser for pages that need JavaScript */
			for (char const *p = why.string(); *p; p++) if (strcmp(p, "browser", 7) == 0) js = true;
			_show_message("This page could not be shown", why.length() > 1 ? why.string() : text.string(), js);
			_render();
			return;
		}
		/* done: the card shows the page, it may arrive before or after this */
		_handle_card();
	}

	static void _quoted(Node const &n, auto const &fn)
	{
		bool first = true;
		n.for_each_quoted_line([&] (Node::Quoted_line const &line) {
			if (!first) fn("\n", 1);
			first = false;
			fn(line.bytes.start, line.bytes.num_bytes);
		});
	}

	void _handle_card()
	{
		_card.update();
		if (!_card.valid() || !_loading) return;

		Node const &card = _card.node();
		if (!card.has_type("card") || card.attribute_value("id", 0ul) != _req_id) return;
		if (card.attribute_value("state", String<32>()) != "ok") return;   /* web_reader reports why */

		unsigned blocks = 0, links = 0;
		card.with_optional_sub_node("content", [&] (Node const &c) {
			c.for_each_sub_node([&] (Node const &) { blocks++; }); });
		card.with_optional_sub_node("links", [&] (Node const &l) {
			l.for_each_sub_node([&] (Node const &) { links++; }); });

		if (!_new_doc(card.num_bytes() + 1024, blocks + 1, links + 1)) {
			_loading = false;
			_show_message("This page is too large", "There is not enough memory to show it.", false);
			_render();
			return;
		}

		card.with_optional_sub_node("content", [&] (Node const &c) {
			c.for_each_sub_node([&] (Node const &b) {
				W1b::u32 const off = _doc.text_len;
				_quoted(b, [&] (char const *s, size_t n) { _doc.add_text(s, n); });
				Node::Type const t = b.type();
				_doc.add_block(W1b::kind_from_name(t.string(), t.length() - 1),
				               b.attribute_value("level", 0u), off,
				               W1b::u32(b.attribute_value("t", 0ul)));
			});
		});
		card.with_optional_sub_node("links", [&] (Node const &l) {
			l.for_each_sub_node("link", [&] (Node const &link) {
				Url const url = link.attribute_value("url", Url());
				W1b::u32 const off = _doc.add_text(url.string(), url.length() - 1);
				_doc.add_link(W1b::u32(link.attribute_value("t0", 0ul)),
				              W1b::u32(link.attribute_value("t1", 0ul)), off);
			});
		});
		card.with_optional_sub_node("title", [&] (Node const &t) {
			W1b::u32 const off = _doc.text_len;
			_quoted(t, [&] (char const *s, size_t n) { _doc.add_text(s, n); });
			_doc.title_off = off; _doc.title_len = _doc.text_len - off;
		});
		card.with_optional_sub_node("url", [&] (Node const &u) {
			char buf[2048]; size_t n = 0;
			_quoted(u, [&] (char const *s, size_t len) {
				len = min(len, sizeof(buf) - 1 - n); memcpy(buf + n, s, len); n += len; });
			buf[n] = 0;
			if (n) {
				_url = Url(Cstring(buf));
				if (_hist_pos) _history[_hist_pos - 1] = _url;
				if (!_addr_focus) _set_address(_url.string());
			}
		});

		_doc.hidden_bytes = W1b::u32(card.attribute_value("hidden_bytes", 0ul));
		_doc.disguised    = W1b::u32(card.attribute_value("disguised_chars", 0ul));
		_doc.finish();

		if (!_doc.num_blocks)
			W1b::Page_writer { _doc }.block(W1b::PARA, "There is no text on this page. Iris shows text only: videos, images and logins do not work yet.");

		unsigned long const hidden = _doc.hidden_bytes + _doc.disguised;
		_status_right = _scripts_note.length() > 1 ? _scripts_note
		              : hidden ? String<64>("W1  ·  no scripts  ·  ", hidden, " hidden bytes removed")
		                       : String<64>("W1  ·  no scripts");

		_loading = false;
		_status  = String<160>("");
		_scroll  = 0;
		_hover_link = -1;
		_layout();
		log("w1_browser: request ", _req_id, " shown, ", _doc.num_blocks, " blocks, ",
		    _doc.num_links, " links");
		_render();
	}

	/*******************
	 ** GUI           **
	 *******************/

	void _handle_info()
	{
		Gui::Area const area = _gui.panorama().convert<Gui::Area>(
			[&] (Gui::Rect r) { return r.area; },
			[&] (Gui::Undefined) { return Gui::Area { 960, 640 }; });

		int const w = int(max(area.w, 320u)), h = int(max(area.h, 200u));
		if (w == _w && h == _h && _fb.constructed()) return;
		_w = w; _h = h;

		_fb.destruct();
		_gui.buffer({ .area = { unsigned(_w), unsigned(_h) }, .alpha = false });
		_fb.construct(_env.rm(), _gui.framebuffer.dataspace());

		Gui::Rect const rect { Gui::Point(0, 0), Gui::Area(unsigned(_w), unsigned(_h)) };
		if (!_view_created) {
			_gui.view(_view, { .title = Gui::Title("Iris"), .rect = rect, .front = true });
			_view_created = true;
		} else
			_gui.enqueue<Gui::Session::Command::Geometry>(_view, rect);
		_gui.execute();

		_layout();
		_render();
	}

	void _render()
	{
		if (!_fb.constructed()) return;

		W1b::Canvas c(_fb->local_addr<W1b::u32>(), _w, _h);

		if (_doc.valid())
			W1b::draw_page(c, _gc, _doc, _lay, 0, _page_y(), _w, _page_h(), _scroll, _hover_link);
		else
			c.fill(0, _page_y(), _w, _page_h(), W1b::Theme::page);

		String<2048> hover_url { };
		if (_hover_link >= 0 && _doc.valid() && W1b::u32(_hover_link) < _doc.num_links) {
			W1b::Link const &l = _doc.links[_hover_link];
			hover_url = String<2048>(Cstring(_doc.text + l.off, l.len));
		}

		bool const secure = _starts_with(_url.string(), "https://");
		W1b::Chrome::State const s {
			.can_back      = _hist_pos > 1,
			.can_forward   = _hist_pos < _hist_len,
			.loading       = _loading,
			.address_focus = _addr_focus,
			.secure        = secure && !_loading,
			.stop          = _loading,
			.address       = _addr,
			.cursor        = _cursor,
			.select_all    = _select_all,
			.status_left   = hover_url.length() > 1 ? hover_url.string() : _status.string(),
			.status_right  = _status_right.string(),
			.tick          = _tick,
			.hover         = _hover_button,
		};
		W1b::Chrome::draw(c, _gc, s);

		_gui.framebuffer.refresh({ { 0, 0 }, { unsigned(_w), unsigned(_h) } });
	}

	void _handle_timer()
	{
		_tick++;
		if (!_loading && !_addr_focus) { _timer.trigger_periodic(0); return; }
		_render();
	}

	/*******************
	 ** Input         **
	 *******************/

	void _focus_address(bool focus)
	{
		_addr_focus = focus;
		_select_all = focus;
		if (focus) { _cursor = _addr_len; _timer.trigger_periodic(50*1000); }
		else _set_address(_url == "w1:start" ? "" : _url.string());
	}

	void _insert(unsigned cp)
	{
		if (_select_all) { _addr_len = _cursor = 0; _addr[0] = 0; _select_all = false; }
		char enc[4]; size_t n = 0;
		if (cp < 0x80)       { enc[n++] = char(cp); }
		else if (cp < 0x800) { enc[n++] = char(0xc0 | (cp >> 6)); enc[n++] = char(0x80 | (cp & 0x3f)); }
		else if (cp < 0x10000) {
			enc[n++] = char(0xe0 | (cp >> 12)); enc[n++] = char(0x80 | ((cp >> 6) & 0x3f));
			enc[n++] = char(0x80 | (cp & 0x3f));
		} else return;
		if (_addr_len + n >= ADDR_MAX) return;
		for (size_t i = _addr_len; i > _cursor; i--) _addr[i - 1 + n] = _addr[i - 1];
		memcpy(_addr + _cursor, enc, n);
		_addr_len += n; _cursor += n;
		_addr[_addr_len] = 0;
	}

	void _erase(bool before)
	{
		if (_select_all) { _addr_len = _cursor = 0; _addr[0] = 0; _select_all = false; return; }
		size_t from = _cursor, to = _cursor;
		if (before) { if (!from) return; from--; while (from && (_addr[from] & 0xc0) == 0x80) from--; }
		else { if (to >= _addr_len) return; to++; while (to < _addr_len && (_addr[to] & 0xc0) == 0x80) to++; }
		memmove(_addr + from, _addr + to, _addr_len - to + 1);
		_addr_len -= to - from; _cursor = from;
	}

	void _move_cursor(int dir)
	{
		_select_all = false;
		if (dir < 0 && _cursor) { _cursor--; while (_cursor && (_addr[_cursor] & 0xc0) == 0x80) _cursor--; }
		if (dir > 0 && _cursor < _addr_len) {
			_cursor++; while (_cursor < _addr_len && (_addr[_cursor] & 0xc0) == 0x80) _cursor++; }
	}

	void _scroll_by(int dy) { _scroll += dy; _clamp_scroll(); }

	bool _key_in_address(Input::Keycode key, Input::Codepoint cp)
	{
		using namespace Input;
		switch (key) {
		case KEY_ENTER: case KEY_KPENTER: {
			String<ADDR_MAX> const typed { Cstring(_addr, _addr_len) };
			_addr_focus = _select_all = false;
			if (_addr_len) _navigate(_address_for(typed.string()));
			else _focus_address(false);
			return true;
		}
		case KEY_ESC:       _focus_address(false); return true;
		case KEY_BACKSPACE: _erase(true);  return true;
		case KEY_DELETE:    _erase(false); return true;
		case KEY_LEFT:      _move_cursor(-1); return true;
		case KEY_RIGHT:     _move_cursor(+1); return true;
		case KEY_HOME:      _select_all = false; _cursor = 0; return true;
		case KEY_END:       _select_all = false; _cursor = _addr_len; return true;
		case KEY_A: if (_ctrl) { _select_all = true; return true; } break;
		default: break;
		}
		if (_ctrl || _alt) return false;
		if (cp.valid() && cp.value >= 0x20 && cp.value != 0x7f) { _insert(cp.value); return true; }
		return false;
	}

	void _key(Input::Keycode key, Input::Codepoint cp)
	{
		using namespace Input;

		if (key == KEY_LEFTCTRL  || key == KEY_RIGHTCTRL)  { _ctrl  = true; return; }
		if (key == KEY_LEFTALT   || key == KEY_RIGHTALT)   { _alt   = true; return; }
		if (key == KEY_LEFTSHIFT || key == KEY_RIGHTSHIFT) { _shift = true; return; }

		if ((_ctrl && key == KEY_L) || key == KEY_F6) { _focus_address(true); return; }
		if (_addr_focus && _key_in_address(key, cp)) return;

		if (key == KEY_F5 || (_ctrl && key == KEY_R)) { _reload(); return; }
		if (_alt && key == KEY_LEFT)  { _back();    return; }
		if (_alt && key == KEY_RIGHT) { _forward(); return; }
		if (_ctrl && key == KEY_S) { if (_own_page) { _own_action(Url("w1:load")); _render(); } return; }   /* like "Download" on the page of a file */

		int const page = max(40, _page_h() - 60);
		switch (key) {
		case KEY_BACKSPACE: _back(); break;
		case KEY_UP:        _scroll_by(-48); break;
		case KEY_DOWN:      _scroll_by(48);  break;
		case KEY_PAGEUP:    _scroll_by(-page); break;
		case KEY_PAGEDOWN:  _scroll_by(page);  break;
		case KEY_SPACE:     _scroll_by(_shift ? -page : page); break;
		case KEY_HOME:      _scroll = 0; break;
		case KEY_END:       _scroll = _lay.height; _clamp_scroll(); break;
		default: break;
		}
	}

	void _release(Input::Keycode key)
	{
		using namespace Input;
		if (key == KEY_LEFTCTRL  || key == KEY_RIGHTCTRL)  _ctrl  = false;
		if (key == KEY_LEFTALT   || key == KEY_RIGHTALT)   _alt   = false;
		if (key == KEY_LEFTSHIFT || key == KEY_RIGHTSHIFT) _shift = false;
	}

	void _update_hover()
	{
		_hover_button = W1b::Chrome::button_at(_mx, _my, _w);
		_hover_link = -1;
		if (_doc.valid() && _my >= _page_y() && _my < _page_y() + _page_h())
			_hover_link = W1b::link_at(_lay, _mx, _my - _page_y(), _scroll);
	}

	void _click()
	{
		using W1b::Chrome;
		Chrome::Button const b = Chrome::button_at(_mx, _my, _w);
		if (b == Chrome::ADDRESS) {
			if (!_addr_focus) _focus_address(true);
			else _select_all = false;
			return;
		}
		if (_addr_focus) _focus_address(false);

		switch (b) {
		case Chrome::BACK:    _back();    return;
		case Chrome::FORWARD: _forward(); return;
		case Chrome::RELOAD:  _reload();  return;
		case Chrome::HOME:    _navigate(Url("w1:start")); return;
		default: break;
		}

		/* scroll bar: jump to where it was clicked */
		if (_mx >= _w - 14 && _my >= _page_y() && _lay.height > _page_h()) {
			_scroll = (_my - _page_y())*(_lay.height - _page_h())/max(1, _page_h());
			_clamp_scroll();
			return;
		}

		if (_hover_link >= 0 && W1b::u32(_hover_link) < _doc.num_links) {
			W1b::Link const &l = _doc.links[_hover_link];
			_navigate(Url(Cstring(_doc.text + l.off, l.len)));
		}
	}

	void _handle_input()
	{
		bool dirty = false;
		_gui.input.for_each_event([&] (Input::Event const &ev) {
			ev.handle_absolute_motion([&] (int x, int y) {
				_mx = x; _my = y;
				int const link = _hover_link;
				W1b::Chrome::Button const btn = _hover_button;
				_update_hover();
				if (link != _hover_link || btn != _hover_button) dirty = true;
			});
			ev.handle_wheel([&] (int, int y) { _scroll_by(-y*72); _update_hover(); dirty = true; });
			ev.handle_press([&] (Input::Keycode key, Input::Codepoint cp) {
				if (key == Input::BTN_LEFT) _click();
				else _key(key, cp);
				_update_hover();
				dirty = true;
			});
			ev.handle_release([&] (Input::Keycode key) { _release(key); });
		});
		if (dirty) _render();
	}

	Main(Env &env) : _env(env)
	{
		for (unsigned i = 0; i < 3; i++) _fonts[i].load(_font_rom[i].local_addr<void>());
		_gc.init(_glyph_pool, GLYPH_BYTES);
		for (unsigned i = 0; i < 3; i++) _gc.fonts[i] = &_fonts[i];
		if (!_fonts[0].ok) error("w1_browser: Inter-Regular.ttf is missing");

		_answer.sigh(_answer_handler);
		if (_can_load) {
			_load_report.construct(_env, "load", 4096);
			_load_report_ds.construct(_env.rm(), _load_report->dataspace());
			_load_state.construct(_env, "load_state");
			_load_state->sigh(_load_handler);
			_send_load("cancel");              /* number 0: nothing to do yet */
		}
		_card.sigh(_card_handler);
		_timer.sigh(_timer_handler);
		_gui.input.sigh(_input_handler);
		_gui.info_sigh(_info_handler);   /* also delivers the first size */

		_history[0] = Url("w1:start"); _hist_len = _hist_pos = 1;
		_show_start_page();

		Url const start = _config.node().attribute_value("start", Url());
		if (start.length() > 1) _navigate(_address_for(start.string()));
		else _focus_address(true);

		log("w1_browser: ready");
	}
};


void Component::construct(Genode::Env &env)
{
	env.exec_static_constructors();   /* stb_truetype's arena */
	static W1_browser::Main main(env);
}
