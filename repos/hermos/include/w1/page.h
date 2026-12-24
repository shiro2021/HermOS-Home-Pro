/*
 * \brief  Structure and main content of a web page
 *
 * The page is parsed in one pass into a flat list of elements and text blocks.
 * Each block remembers the byte range of the original it was taken from. The
 * main content is then found by scoring text density, link density, and names.
 */

#ifndef _W1__PAGE_H_
#define _W1__PAGE_H_

#include <w1/html.h>
#include <w1/url.h>

namespace W1 {
	struct Element;
	struct Block;
	struct Link;
	struct Field;
	class  Page;

	/**
	 * Position in the original document
	 */
	struct Range { size_t begin, end; };

	enum class State { OK, EMPTY, NEEDS_JS, LOGIN, BLOCKED, NOT_HTML,
	                   UNSUPPORTED_CHARSET, OUT_OF_MEMORY };

	static inline char const *state_name(State s)
	{
		switch (s) {
		case State::OK:                  return "ok";
		case State::EMPTY:               return "empty";
		case State::NEEDS_JS:            return "needs_js";
		case State::LOGIN:               return "login";
		case State::BLOCKED:             return "blocked";
		case State::NOT_HTML:            return "not_html";
		case State::UNSUPPORTED_CHARSET: return "unsupported_charset";
		case State::OUT_OF_MEMORY:       return "out_of_memory";
		}
		return "";
	}
}


struct W1::Element
{
	enum Flags : u16 { HIDDEN = 1, JUNK = 2, DROPPED = 4, LINK = 8, PRE = 16,
	                   ARTICLE = 32, DATA_TABLE = 64, CONTENT = 128, ROOT = 256,
	                   NAMED_JUNK = 512 };

	u32 parent;
	u32 text;    /* bytes of text in the subtree */
	u32 link;    /* bytes of link text in the subtree */
	u32 prose;   /* bytes of text in proper sentences in the subtree */
	int score;
	u16 flags;
	Tag tag;
};


struct W1::Block
{
	enum class Kind : u8 { PARA, HEADING, ITEM, ROW, HEAD_ROW, QUOTE, PRE, CAPTION };

	size_t text_begin, text_end;   /* position in the decoded text */
	Range  source;                 /* position in the original */
	u32    elem;
	u32    link;                   /* bytes of link text */
	u32    heading;                /* number of governing heading block + 1 */
	Kind   kind;
	u8     level;                  /* heading level */
	bool   content;

	size_t len() const { return text_end - text_begin; }

	static char const *kind_name(Kind k)
	{
		switch (k) {
		case Kind::PARA:     return "para";
		case Kind::HEADING:  return "heading";
		case Kind::ITEM:     return "item";
		case Kind::ROW:      return "row";
		case Kind::HEAD_ROW: return "head_row";
		case Kind::QUOTE:    return "quote";
		case Kind::PRE:      return "pre";
		case Kind::CAPTION:  return "caption";
		}
		return "";
	}
};


struct W1::Link
{
	Str   raw_href;
	Str   url;                     /* resolved, for content links only */
	u32   elem;
	u32   block;
	size_t text_begin, text_end;
};


/**
 * Piece of metadata together with its place in the original
 */
struct W1::Field
{
	Str   text { };
	Range source { 0, 0 };

	bool valid() const { return text.n > 0; }
};


class W1::Page
{
	public:

		struct Meta
		{
			Field title { }, site { }, author { }, published { }, modified { },
			      description { }, canonical { }, price { }, currency { };
			char  lang[12] { };
		};

		Str     html    { };
		Charset charset = Charset::UTF8;
		State   state   = State::EMPTY;
		Meta    meta    { };
		Text    text    { };        /* text of all blocks */
		Text    misc    { };        /* metadata and URLs */

		Element *elems  = nullptr;  u32 num_elems  = 0;
		Block   *blocks = nullptr;  u32 num_blocks = 0;
		Link    *links  = nullptr;  u32 num_links  = 0;

		size_t hidden_bytes   = 0;   /* text that a human would not have seen */
		size_t script_bytes   = 0;
		size_t disguised      = 0;   /* removed invisible characters */
		bool   truncated      = false;

	private:

		static constexpr u32 MAX_DEPTH = 256;

		Page(Page const &) = delete;
		Page &operator = (Page const &) = delete;

		Str   _page_url { };
		u32   _max_elems = 0, _max_blocks = 0, _max_links = 0;
		u32   _stack[MAX_DEPTH] { };
		u32   _depth = 0;
		bool  _password_field = false;
		bool  _app_root       = false;
		bool  _noscript_js    = false;
		Str   _base_href { };

		/* block under construction */
		bool   _open = false, _gap = false;
		size_t _text_begin = 0, _src_begin = 0, _src_end = 0;
		u32    _block_elem = 0, _block_link = 0;
		u32    _cells = 0;
		bool   _head_cells = false, _data_cells = false;

		/* link under construction */
		bool   _in_link = false;

		Element       &_top()       { return elems[_stack[_depth - 1]]; }
		Element const &_top() const { return elems[_stack[_depth - 1]]; }

		static bool _heading(Tag t) { return t >= Tag::H1 && t <= Tag::H6; }

		/**
		 * Judge element by the names its author has given it
		 */
		static int _name_weight(Str const &names, bool &junk, bool &alien)
		{
			/* prose, but not the author's */
			static constexpr Str never[] = {
				"comments", "disqus", "cookie", "consent", "gdpr", "replies",
				"related", "recommend", "newsletter", "outbrain", "taboola" };

			static constexpr Str bad[] = {
				"comment", "cookie", "consent", "gdpr", "sidebar", "social",
				"share", "sharing", "promo", "advert", "sponsor", "related",
				"newsletter", "subscribe", "breadcrumb", "menu", "footer",
				"popup", "modal", "banner", "widget", "toolbar", "paginat",
				"pager", "recommend", "disqus", "outbrain", "taboola", "masthead",
				"navbar", "navigation", "skip-link", "remark", "replies", "rss",
				"shoutbox", "skyscraper", "supplemental", "agegate",
				"most-read", "read-more", "teaser", "signup", "login" };
			static constexpr Str good[] = {
				"article", "body", "content", "entry", "main", "page", "post",
				"text", "blog", "story", "column", "shadow" };

			int weight = 0;
			for (Str const &s : bad)  if (names.contains(s)) { weight -= 2500; break; }
			for (Str const &s : good) if (names.contains(s)) { weight += 2500; break; }
			if (weight < 0) junk = true;
			for (Str const &s : never) if (names.contains(s)) { alien = true; break; }

			/* whole words only, they are part of too many others */
			for (size_t i = 0; i < names.n; ) {
				size_t const at = i;
				while (i < names.n && (alpha(names.at(i)) || digit(names.at(i)))) i++;
				Str const word = names.sub(at, i - at);
				if (word.is("ad") || word.is("ads") || word.is("nav") || word.is("noprint"))
					junk = true;
				if (i == at) i++;
			}
			return weight;
		}

		static bool _invisible_style(Str const &style)
		{
			/* compare without spaces */
			char buf[256];
			size_t n = 0;
			for (size_t i = 0; i < style.n && n < sizeof(buf); i++)
				if (!space(style.at(i))) buf[n++] = char(lower(style.at(i)));
			Str const s(buf, n);

			auto zero = [&] (Str const &prop) {
				size_t const at = s.find(prop);
				if (at == Str::NONE) return false;
				size_t i = at + prop.n;
				bool any = false;
				for (; digit(s.at(i)) || s.at(i) == '.'; i++) {
					any = true;
					if (s.at(i) >= '1' && s.at(i) <= '9') return false;
				}
				return any;
			};
			return s.contains("display:none") || s.contains("visibility:hidden")
			    || zero("font-size:") || zero("opacity:")
			    || s.contains("left:-999") || s.contains("text-indent:-999");
		}

		/*********************
		 ** Text collection **
		 *********************/

		void _flush()
		{
			if (!_open) return;
			_open = false;
			_gap  = false;

			size_t end = text.len();
			while (end > _text_begin && (space(u8(text.str(end - 1, end).at(0))))) end--;

			/* skip rows that consist of separators only */
			bool any = false;
			Str const s = text.str(_text_begin, end);
			for (size_t i = 0; i < s.n && !any; i++)
				any = s.at(i) != ' ' && s.at(i) != '|';

			if (!any) { text.rewind(_text_begin); return; }
			if (num_blocks == _max_blocks) { truncated = true; text.rewind(_text_begin); return; }

			Block &b = blocks[num_blocks];
			b.text_begin = _text_begin;
			b.text_end   = end;
			b.source     = { _src_begin, _src_end };
			b.elem       = _block_elem;
			b.link       = _block_link;
			b.kind       = Block::Kind::PARA;
			b.level      = 0;

			/* the innermost characteristic element determines the kind */
			for (u32 e = _block_elem; ; e = elems[e].parent) {
				Tag const t = elems[e].tag;
				bool found = true;
				if (_heading(t)) {
					b.kind  = Block::Kind::HEADING;
					b.level = u8(int(t) - int(Tag::H1) + 1);
				}
				else if (t == Tag::PRE)                   b.kind = Block::Kind::PRE;
				else if (t == Tag::LI || t == Tag::DD
				      || t == Tag::DT)                    b.kind = Block::Kind::ITEM;
				else if (t == Tag::CAPTION
				      || t == Tag::FIGCAPTION)            b.kind = Block::Kind::CAPTION;
				else if (t == Tag::TR)
					b.kind = (_cells < 2)                ? Block::Kind::PARA
					       : (_head_cells && !_data_cells) ? Block::Kind::HEAD_ROW
					                                       : Block::Kind::ROW;
				else if (t == Tag::BLOCKQUOTE)            b.kind = Block::Kind::QUOTE;
				else found = false;
				if (found || !e) break;
			}

			Element &e = elems[b.elem];
			e.text += u32(b.len());
			e.link += min(_block_link, u32(b.len()));
			if (b.kind != Block::Kind::HEADING && b.len() >= 100
			 && _block_link*4 < b.len()) e.prose += u32(b.len());
			num_blocks++;
		}

		/**
		 * Return element that a new block belongs to, ignoring inline markup
		 */
		u32 _block_owner() const
		{
			u32 e = _stack[_depth - 1];
			while (e && !(_is_block(elems[e].tag))) e = elems[e].parent;
			return e;
		}

		static bool _is_block(Tag t)
		{
			return t != Tag::A && t != Tag::SPAN && t != Tag::INL
			    && t != Tag::LABEL && t != Tag::OTHER;
		}

		void _begin_text(size_t at)
		{
			if (_open) return;
			_open       = true;
			_gap        = false;
			_text_begin = text.len();
			_src_begin  = at;
			_src_end    = at;
			_block_elem = _block_owner();
			_block_link = 0;
		}

		void _add_text(size_t from, size_t to)
		{
			u16 const flags = _top().flags;

			if (flags & Element::DROPPED) return;

			Str const s = html.sub(from, to - from);

			if (flags & Element::HIDDEN) {
				hidden_bytes += s.trimmed().n;
				return;
			}

			bool const pre  = flags & Element::PRE;
			bool const link = flags & Element::LINK;

			for (size_t i = 0; i < s.n; ) {
				size_t const at = i;
				u32 const c = next_char(s, i, charset);

				if (pre && _open && c == '\n') {
					text.append("\n", 1);
					_gap = false;
					continue;
				}
				if ((c < 0x80 && space(u8(c))) || c == 0xa0) {
					if (!_open) continue;
					if (pre) text.append(" ", 1); else _gap = true;
					continue;
				}
				if (invisible(c)) {
					/* soft hyphens and joiners are common and harmless */
					if (c != 0xad && c != 0x200b && c != 0x200c && c != 0x200d && c != 0xfeff)
						disguised++;
					continue;
				}
				_begin_text(from + at);
				size_t const before = text.len();
				if (_gap && before > _text_begin && text.last() != ' ') text.append(" ", 1);
				_gap = false;
				text.codepoint(c);
				if (link) _block_link += u32(text.len() - before);
				_src_end = from + i;
			}
		}

		/********************
		 ** Element stack  **
		 ********************/

		void _pop()
		{
			Element const &e = _top();

			if (e.tag == Tag::A && _in_link) {
				_in_link = false;
				Link &l = links[num_links - 1];
				l.text_end = text.len();
				l.block    = num_blocks;
				if (l.text_end <= l.text_begin) num_links--;
			}
			if (_is_block(e.tag) && e.tag != Tag::TD && e.tag != Tag::TH)
				_boundary();

			_depth--;
		}

		/* end of a paragraph, except within the cell of a data table */
		void _boundary()
		{
			bool cell = false;
			for (u32 d = _depth; d-- > 1; ) {
				Element const &e = elems[_stack[d]];
				if (e.tag == Tag::TD || e.tag == Tag::TH) {
					cell = (e.flags & Element::DATA_TABLE);
					break;
				}
				if (e.tag == Tag::TR || e.tag == Tag::TABLE) break;
			}
			if (cell) _gap = true; else _flush();
		}

		/**
		 * Close open element of type 'a' or 'b', but not beyond scope limits
		 */
		void _close_implied(Tag a, Tag b, Tag limit_a, Tag limit_b)
		{
			for (u32 d = _depth; d-- > 1; ) {
				Tag const t = elems[_stack[d]].tag;
				if (t == a || t == b) {
					while (_depth > d) _pop();
					return;
				}
				if (t == limit_a || t == limit_b || t == Tag::TABLE
				 || ((t == Tag::TD || t == Tag::TH) && a != Tag::TD)) return;
			}
		}

		void _end_tag(Str const &name, Tag_info const &info)
		{
			if (info.tag == Tag::BR || (info.tag == Tag::P && !_on_stack(Tag::P))) {
				_boundary();
				return;
			}
			if (info.flags & VOID || info.tag == Tag::BODY || info.tag == Tag::HTML)
				return;

			(void)name;
			bool const inl = info.flags & INLINE;

			for (u32 d = _depth; d-- > 1; ) {
				Element const &e = elems[_stack[d]];

				if (e.tag == info.tag || (_heading(e.tag) && _heading(info.tag))) {

					/* misnested inline markup must not close its containers */
					if (inl) {
						bool blocks_above = false;
						for (u32 k = d + 1; k < _depth; k++)
							blocks_above |= _is_block(elems[_stack[k]].tag);
						if (blocks_above) return;
					}
					while (_depth > d) _pop();
					return;
				}
				bool const table_part = info.tag >= Tag::TABLE && info.tag <= Tag::TH;
				if (!table_part && (e.tag == Tag::TD || e.tag == Tag::TH
				                 || e.tag == Tag::TABLE)) return;
				if (inl && _is_block(e.tag) && info.tag != Tag::A) return;
			}
		}

		bool _on_stack(Tag t) const
		{
			for (u32 d = _depth; d-- > 1; ) {
				Tag const s = elems[_stack[d]].tag;
				if (s == t) return true;
				if (s == Tag::TD || s == Tag::TH || s == Tag::TABLE) return false;
			}
			return false;
		}

		/**
		 * Tell tables with data apart from tables used for layout
		 */
		bool _data_table(size_t from) const
		{
			size_t const LIMIT = 256*1024;
			size_t cells = 0, rows = 0, i = from;
			for (; i < html.n && i - from < LIMIT; i++) {
				if (html.at(i) != '<') continue;
				Str const s = html.sub(i, 12);
				if (s.starts("</table")) break;
				if (s.starts("<table") || s.starts("<h1") || s.starts("<h2")
				 || s.starts("<h3") || s.starts("<form")) return false;
				if (s.starts("<td") || s.starts("<th>") || s.starts("<th ")) cells++;
				if (s.starts("<tr")) rows++;
			}
			return rows && cells >= 2*rows && (i - from)/cells < 1200;
		}

		void _start_tag(Str const &name, size_t at, size_t &i)
		{
			Tag_info const info = lookup_tag(name);

			Str href, names_a, names_b, style, role, type, content, prop, rel;
			bool hidden = false;

			i = for_each_attr(html, i, [&] (Str const &n, Str const &v) {
				if      (n.is("href"))        href    = v;
				else if (n.is("class"))       names_a = v;
				else if (n.is("id"))          names_b = v;
				else if (n.is("style"))       style   = v;
				else if (n.is("role"))        role    = v;
				else if (n.is("type"))        type    = v;
				else if (n.is("content"))     content = v;
				else if (n.is("rel"))         rel     = v;
				else if (n.is("name") || n.is("property") || n.is("itemprop"))
				                              prop    = v;
				else if (n.is("hidden"))      hidden |= !v.is("until-found");
				else if (n.is("aria-hidden")) hidden |= v.is("true");
				else if (n.is("lang") && info.tag == Tag::HTML)
					for (size_t k = 0; k < v.n && k + 1 < sizeof(meta.lang); k++)
						meta.lang[k] = (alpha(v.at(k)) || v.at(k) == '-')
						             ? v.p[k] : char('-');
			});

			switch (info.tag) {
			case Tag::META:  _meta_tag(prop, content);                        return;
			case Tag::BASE:  if (!_base_href.n) _base_href = href;            return;
			case Tag::LINK:
				if (rel.is("canonical") && !meta.canonical.valid())
					_set_url(meta.canonical, href);
				return;
			case Tag::INPUT: if (type.is("password")) _password_field = true; return;
			case Tag::BR:
				if (_open && (_top().flags & Element::PRE)) text.append("\n", 1);
				else if (_open) _br(i);
				return;
			case Tag::HTML: case Tag::HEAD: return;
			case Tag::BODY:
				/* everything before belongs to the head */
				return;
			default: break;
			}

			if (info.flags & CLOSES_P)
				_close_implied(Tag::P, Tag::P, Tag::BUTTON, Tag::OBJECT);
			if (info.tag == Tag::LI)
				_close_implied(Tag::LI, Tag::LI, Tag::UL, Tag::OL);
			if (info.tag == Tag::DT || info.tag == Tag::DD)
				_close_implied(Tag::DT, Tag::DD, Tag::DL, Tag::DL);
			if (info.tag == Tag::OPTION)
				_close_implied(Tag::OPTION, Tag::OPTION, Tag::SELECT, Tag::SELECT);
			if (info.tag == Tag::TD || info.tag == Tag::TH)
				_close_implied(Tag::TD, Tag::TH, Tag::TR, Tag::TR);
			if (info.tag == Tag::TR || info.tag == Tag::TBODY || info.tag == Tag::TFOOT) {
				_close_implied(Tag::TD, Tag::TH, Tag::TR, Tag::TR);
				_close_implied(Tag::TR, Tag::TR, Tag::TABLE, Tag::TABLE);
			}
			if (info.tag == Tag::TBODY || info.tag == Tag::TFOOT)
				_close_implied(Tag::THEAD, Tag::TBODY, Tag::TABLE, Tag::TABLE);
			if (info.tag == Tag::A)
				_end_tag("a", info);

			if (info.flags & VOID) {
				if (info.flags & BLOCK) _boundary();
				return;
			}

			bool const cell = info.tag == Tag::TD || info.tag == Tag::TH;
			if ((info.flags & BLOCK) && !cell) _boundary();

			if (info.flags & RAW) { _raw(info, type, at, i); return; }

			if (_depth == MAX_DEPTH || num_elems == _max_elems) {
				truncated |= (num_elems == _max_elems);
				return;
			}

			Element const &parent = _top();
			Element       &e      = elems[num_elems];

			e.parent = _stack[_depth - 1];
			e.tag    = info.tag;
			e.flags  = parent.flags & u16(~(Element::ROOT | Element::JUNK | Element::NAMED_JUNK));

			if (info.flags & DROP)                      e.flags |= Element::DROPPED;
			if (hidden || _invisible_style(style))      e.flags |= Element::HIDDEN;
			if (info.tag == Tag::A && href.n)           e.flags |= Element::LINK;
			if (info.tag == Tag::PRE)                   e.flags |= Element::PRE;
			if (info.tag == Tag::ARTICLE || info.tag == Tag::MAIN || role.is("main"))
				e.flags |= Element::ARTICLE;
			if (info.tag == Tag::TABLE) {
				e.flags &= u16(~Element::DATA_TABLE);
				if (!role.is("presentation") && _data_table(i))
					e.flags |= Element::DATA_TABLE;
			}

			bool junk = (info.flags & JUNK_TAG)
			         || role.is("navigation") || role.is("banner")
			         || role.is("contentinfo") || role.is("complementary")
			         || role.is("dialog") || role.is("alertdialog")
			         || role.is("search") || role.is("menu") || role.is("menubar");

			int  weight = 0;
			bool named_junk = false;
			if (_is_block(info.tag) || info.tag == Tag::SPAN) {
				weight = _name_weight(names_a, named_junk, junk)
				       + _name_weight(names_b, named_junk, junk);

				/* a page header is no content, the header of an article is */
				if (info.tag == Tag::HEADER && !(e.flags & Element::ARTICLE)) junk = true;
			}
			if (info.tag == Tag::ARTICLE || info.tag == Tag::MAIN || role.is("main"))
				junk = named_junk = false;
			if (junk)            e.flags |= Element::JUNK;
			else if (named_junk) e.flags |= Element::NAMED_JUNK;

			if (names_b.is("root") || names_b.is("app") || names_b.is("__next")
			 || names_b.is("__nuxt")) _app_root = true;

			switch (info.tag) {
			case Tag::ARTICLE:                                      weight += 1000; break;
			case Tag::DIV: case Tag::MAIN:                          weight +=  500; break;
			case Tag::PRE: case Tag::BLOCKQUOTE:                    weight +=  300; break;
			case Tag::TD:                                           weight +=  300; break;
			case Tag::UL: case Tag::OL: case Tag::DL: case Tag::LI:
			case Tag::ADDRESS: case Tag::FORM:                      weight -=  300; break;
			case Tag::TH: case Tag::H1: case Tag::H2: case Tag::H3: weight -=  500; break;
			default: break;
			}
			e.score = weight;

			_stack[_depth++] = num_elems++;

			if (info.tag == Tag::TR) { _cells = 0; _head_cells = _data_cells = false; }
			if (cell) {
				if (e.flags & Element::DATA_TABLE) {
					if (_cells && _open) { text.append(" | ", 3); _gap = false; }
				} else
					_flush();
				_cells++;
				(info.tag == Tag::TH ? _head_cells : _data_cells) = true;
			}
			if (info.tag == Tag::A && href.n && !(e.flags & (Element::DROPPED|Element::HIDDEN))
			 && num_links < _max_links) {
				if (_gap && _open) { text.append(" ", 1); _gap = false; }
				_in_link = true;
				links[num_links++] = { href, Str(), _stack[_depth - 1], 0, text.len(), 0 };
			}
		}

		/* two line breaks in a row separate paragraphs */
		void _br(size_t i)
		{
			while (i < html.n && space(html.at(i))) i++;
			if (html.sub(i, 3).is("<br")) _boundary(); else _gap = true;
		}

		/**
		 * Element whose content is no markup
		 */
		void _raw(Tag_info const &info, Str const &type, size_t, size_t &i)
		{
			size_t const begin = i;
			size_t end = html.n;
			Str const name { info.name, _strlen(info.name) };
			for (size_t k = i; k < html.n; k++)
				if (html.at(k) == '<' && html.at(k + 1) == '/'
				 && html.from(k + 2).starts(name) && !alpha(html.at(k + 2 + name.n))) {
					end = k;
					break;
				}
			Str const body = html.sub(begin, end - begin);

			i = end;
			while (i < html.n && html.at(i) != '>') i++;
			if (i < html.n) i++;

			if (info.tag == Tag::TITLE && !meta.title.valid()
			 && !(_top().flags & Element::DROPPED))
				_set(meta.title, body);

			if (info.tag == Tag::SCRIPT) {
				if (type.is("application/ld+json")) _json_ld(body);
				else                                script_bytes += body.n;
			}
			if (info.tag == Tag::NOSCRIPT)
				_noscript_js |= body.contains("javascript");
		}

		static size_t _strlen(char const *s) { size_t n = 0; while (s[n]) n++; return n; }

		/**************
		 ** Metadata **
		 **************/

		void _set(Field &f, Str const &raw, bool entities = true)
		{
			f.text = decode_line(misc, raw, charset, entities);
			if (f.text.n) f.source = { size_t(raw.p - html.p), size_t(raw.p - html.p) + raw.n };
		}

		void _set_url(Field &f, Str const &raw)
		{
			if (!raw.n) return;
			Str const url = decode_line(misc, raw, charset, true, 2000);
			f.text = resolve_url(misc, _page_url, url);
			if (f.text.n) f.source = { size_t(raw.p - html.p), size_t(raw.p - html.p) + raw.n };
		}

		void _meta_tag(Str const &n, Str const &v)
		{
			if (!n.n || !v.n) return;

			auto first = [&] (Field &f) { if (!f.valid()) _set(f, v); };

			if      (n.is("og:title"))       _set(_og_title, v);
			else if (n.is("og:site_name") || n.is("application-name"))  first(meta.site);
			else if (n.is("author") || n.is("article:author") || n.is("dc.creator")
			      || n.is("parsely-author")) {
				/* some pages name the profile page instead of the person */
				if (!v.trimmed().starts("http")) first(meta.author);
			}
			else if (n.is("article:published_time") || n.is("datepublished")
			      || n.is("date") || n.is("dc.date") || n.is("dc.date.issued")
			      || n.is("pubdate") || n.is("parsely-pub-date"))       first(meta.published);
			else if (n.is("article:modified_time") || n.is("datemodified")
			      || n.is("last-modified"))                             first(meta.modified);
			else if (n.is("description") || n.is("og:description"))     first(meta.description);
			else if (n.is("product:price:amount") || n.is("og:price:amount")
			      || n.is("price"))                                     first(meta.price);
			else if (n.is("product:price:currency") || n.is("og:price:currency")
			      || n.is("pricecurrency"))                             first(meta.currency);
		}

		Field _og_title { };

		/**
		 * Return value of the first member called 'key', strings and numbers only
		 */
		static Str _json_value(Str const &json, Str const &key, size_t from, size_t to,
		                       size_t *pos = nullptr)
		{
			for (size_t i = from; i < to; i++) {
				if (json.at(i) != '"' || !json.from(i + 1).starts(key)
				 || json.at(i + 1 + key.n) != '"') continue;
				size_t k = i + key.n + 2;
				while (space(json.at(k))) k++;
				if (json.at(k) != ':') continue;
				k++;
				while (space(json.at(k)) || json.at(k) == '[') k++;
				if (pos) *pos = k;
				if (json.at(k) == '"') {
					size_t const at = ++k;
					while (k < json.n && json.at(k) != '"') k += (json.at(k) == '\\') ? 2 : 1;
					return json.sub(at, min(k, json.n) - at);
				}
				size_t const at = k;
				while (digit(json.at(k)) || json.at(k) == '.') k++;
				if (k > at || pos) return json.sub(at, k - at);
			}
			return Str();
		}

		void _json_ld(Str const &json)
		{
			auto set = [&] (Field &f, Str const &raw) {
				/* values with escape sequences are resolved via '_unescape' */
				if (f.valid() || !raw.n) return;
				size_t const start = misc.len();
				for (size_t i = 0; i < raw.n; ) {
					u32 c = raw.at(i);
					if (c != '\\') { c = next_char(raw, i, charset, true, true); }
					else {
						u8 const e = raw.at(i + 1);
						i += 2;
						if (e == 'u') {
							u32 v = 0;
							auto hex4 = [&] {
								v = 0;
								for (unsigned k = 0; k < 4; k++, i++) {
									u8 const d = lower(raw.at(i));
									v = v*16 + (digit(d) ? d - '0' : (d >= 'a' && d <= 'f') ? d - 'a' + 10 : 0);
								}
							};
							hex4();
							c = v;
							if (c >= 0xd800 && c < 0xdc00 && raw.at(i) == '\\' && raw.at(i + 1) == 'u') {
								i += 2; hex4();
								c = (v >= 0xdc00 && v < 0xe000)
								  ? 0x10000 + ((c - 0xd800) << 10) + (v - 0xdc00) : 0xfffd;
							}
							if (c >= 0xd800 && c < 0xe000) c = 0xfffd;
						}
						else c = (e == 'n' || e == 't' || e == 'r' || !e) ? ' ' : e;
					}
					if (c < 0x20) c = ' ';
					if (!invisible(c) && misc.len() - start < 1000) misc.codepoint(c);
				}
				f.text   = misc.str(start, misc.len()).trimmed();
				f.source = { size_t(raw.p - html.p), size_t(raw.p - html.p) + raw.n };
			};

			set(meta.published, _json_value(json, "datePublished", 0, json.n));
			set(meta.modified,  _json_value(json, "dateModified",  0, json.n));

			size_t pos = 0;
			Str const author = _json_value(json, "author", 0, json.n, &pos);
			if (author.n && !author.starts("http")) set(meta.author, author);
			else if (pos && json.at(pos) == '{') {
				size_t end = pos;
				while (end < json.n && json.at(end) != '}' && end - pos < 1000) end++;
				set(meta.author, _json_value(json, "name", pos, end));
			}
			set(meta.price,    _json_value(json, "price",         0, json.n));
			set(meta.currency, _json_value(json, "priceCurrency", 0, json.n));
		}

		/*************
		 ** Charset **
		 *************/

		static Charset _charset_by_name(Str const &n, bool &known)
		{
			known = true;
			if (n.is("utf-8") || n.is("utf8")) return Charset::UTF8;
			if (n.is("iso-8859-1") || n.is("latin1") || n.is("windows-1252")
			 || n.is("cp1252") || n.is("us-ascii") || n.is("ascii")
			 || n.is("iso-8859-15"))           return Charset::CP1252;
			if (n.is("windows-1251") || n.is("cp1251")) return Charset::CP1251;
			known = n.n > 0;
			return Charset::UNSUPPORTED;
		}

		void _detect_charset(Str const &from_http)
		{
			if (html.at(0) == 0xef && html.at(1) == 0xbb && html.at(2) == 0xbf) return;

			if ((html.at(0) == 0xff && html.at(1) == 0xfe)
			 || (html.at(0) == 0xfe && html.at(1) == 0xff)) {
				charset = Charset::UNSUPPORTED;
				return;
			}

			/* valid UTF-8 with non-ASCII characters is no coincidence */
			bool valid = true, ascii = true;
			for (size_t i = 0; i < html.n; ) {
				if (html.at(i) < 0x80) { i++; continue; }
				ascii = false;
				u32 cp;
				unsigned const len = decode_utf8(html, i, cp);
				/* the last character may be cut off */
				if (!len) { valid = (i + 4 > html.n); break; }
				i += len;
			}

			Str name = from_http.trimmed();
			if (!name.n) {
				Str const head = html.sub(0, 4096);
				size_t at = 0;
				while ((at = head.find("charset", at)) != Str::NONE) {
					at += 7;
					while (space(head.at(at)) || head.at(at) == '=' || head.at(at) == '"'
					    || head.at(at) == '\'') at++;
					size_t const start = at;
					while (alpha(head.at(at)) || digit(head.at(at)) || head.at(at) == '-'
					    || head.at(at) == '_') at++;
					name = head.sub(start, at - start);
					if (name.n) break;
				}
			}
			bool known = false;
			Charset const named = _charset_by_name(name, known);

			if (ascii && (!known || named != Charset::UNSUPPORTED)) return;
			if (valid)                               return;
			if (known && named != Charset::UTF8)   { charset = named; return; }
			if (known)                               return;   /* damaged UTF-8 */
			charset = Charset::CP1252;
		}

		/******************
		 ** Main content **
		 ******************/

		static int _density_scaled(Element const &e)
		{
			if (!e.text) return 0;
			u64 const plain = e.text - min(e.link, e.text);
			long long const s = (long long)(e.score)*(long long)(plain)/(long long)(e.text);
			return int(s);
		}

		/**
		 * Settle which elements are navigation, advertising, and the like
		 *
		 * A name alone is no proof. The part behind a "read-more" button is often
		 * the article itself. Elements with a good amount of prose are kept.
		 */
		void _settle_junk()
		{
			for (u32 i = num_elems; i-- > 1; ) {
				Element &e = elems[i];
				if ((e.flags & Element::NAMED_JUNK) && e.prose < 700)
					e.flags |= Element::JUNK;
				if (!(e.flags & Element::JUNK))
					elems[e.parent].prose += e.prose;
			}
			for (u32 i = 1; i < num_elems; i++)
				if (elems[elems[i].parent].flags & Element::JUNK)
					elems[i].flags |= Element::JUNK;
		}

		void _score()
		{
			for (u32 i = 0; i < num_blocks; i++) {
				Block const &b = blocks[i];
				Element const &e = elems[b.elem];
				if (b.len() < 25 || b.kind == Block::Kind::HEADING
				 || (e.flags & Element::JUNK)) continue;

				Str const s = text.str(b.text_begin, b.text_end);
				int commas = 0;
				for (size_t k = 0; k < s.n; k++) commas += (s.at(k) == ',');

				int const points = 100 + 100*min(commas, 20) + min(int(b.len()), 300);

				/* text right within a container counts for the container */
				bool const leaf = e.tag == Tag::P || e.tag == Tag::PRE || e.tag == Tag::LI
				               || e.tag == Tag::TR || e.tag == Tag::TD || e.tag == Tag::DD
				               || e.tag == Tag::FIGCAPTION;
				u32 at = leaf ? e.parent : b.elem;
				for (int div = 1; ; div = (div == 1) ? 2 : div*3/2 + 1) {
					elems[at].score += points/div;
					if (!at || div > 8) break;
					at = elems[at].parent;
				}
			}
			for (u32 i = num_elems; i-- > 1; ) {
				elems[elems[i].parent].text += elems[i].text;
				elems[elems[i].parent].link += elems[i].link;
			}
		}

		void _select()
		{
			u32 top = 0;
			int best = 0;
			for (u32 i = 1; i < num_elems; i++) {
				Element const &e = elems[i];
				if ((e.flags & (Element::JUNK|Element::HIDDEN|Element::DROPPED))
				 || !_is_block(e.tag) || e.tag == Tag::P) continue;
				int const s = _density_scaled(e);
				if (s > best) { best = s; top = i; }
			}

			/* an author's explicit <article> or <main> beats statistics */
			if (top) {
				for (u32 p = top; p; p = elems[p].parent) {
					Tag const t = elems[p].tag;
					if ((t == Tag::ARTICLE || t == Tag::MAIN)
					 && u64(elems[p].link)*2 < elems[p].text) { top = p; break; }
				}
			}

			/*
			 * An article may be spread over several containers. Climb to each
			 * ancestor that adds a good amount of prose but few links.
			 */
			for (u32 p = top ? elems[top].parent : 0; p; p = elems[p].parent) {
				if ((elems[p].flags & Element::JUNK)
				 || elems[top].tag == Tag::ARTICLE || elems[top].tag == Tag::MAIN) break;
				u64 const prose      = elems[top].prose;
				u64 const extra      = elems[p].prose - min(elems[p].prose, elems[top].prose);
				u64 const extra_text = elems[p].text  - elems[top].text;
				u64 const extra_link = elems[p].link  - elems[top].link;

				if (!extra_text || (extra*4 > prose && extra_link*12 < extra_text
				                 && extra*3 > extra_text))
					top = p;
			}

			elems[top].flags |= Element::CONTENT;

			/* siblings with substance belong to the content as well */
			u32 const parent = elems[top].parent;
			for (u32 i = 1; top && i < num_elems; i++) {
				Element &e = elems[i];
				if (e.parent != parent || (e.flags & (Element::JUNK|Element::HIDDEN))) continue;
				bool const dense = u64(e.link)*4 < e.text;
				if (dense && (_density_scaled(e) > max(1000, best/5)
				           || (e.tag == Tag::P && e.text > 80)
				           || _heading(e.tag)))
					e.flags |= Element::CONTENT;
			}
			for (u32 i = 1; i < num_elems; i++)
				if (elems[elems[i].parent].flags & Element::CONTENT)
					elems[i].flags |= Element::CONTENT;
		}

		/**
		 * Mark content blocks
		 *
		 * \return number of bytes selected
		 */
		size_t _mark(bool allow_junk)
		{
			size_t total = 0;
			for (u32 i = 0; i < num_blocks; i++) {
				Block &b = blocks[i];
				Element const &e = elems[b.elem];
				b.content = (e.flags & Element::CONTENT)
				         && (allow_junk || !(e.flags & Element::JUNK));

				/* lists of links are navigation, wherever they are */
				if (b.kind != Block::Kind::HEADING && b.kind != Block::Kind::ROW
				 && u64(b.link)*10 > b.len()*8 && b.len() < 200
				 && _link_list(b.elem)) b.content = false;

				if (b.content) total += b.len();
			}
			return total;
		}

		bool _link_list(u32 e) const
		{
			for (unsigned up = 0; e && up < 2; up++) {
				Element const &x = elems[e];
				if (x.tag == Tag::UL || x.tag == Tag::OL || x.tag == Tag::DIV
				 || x.tag == Tag::SECTION)
					return u64(x.link)*10 > u64(x.text)*7;
				e = x.parent;
			}
			return e && u64(elems[e].link)*10 > u64(elems[e].text)*7;
		}

		void _finish_headings()
		{
			u32 at[7] { };
			for (u32 i = 0; i < num_blocks; i++) {
				Block &b = blocks[i];
				u32 governing = 0;
				for (unsigned l = 1; l < 7; l++)
					if (at[l] && (b.kind != Block::Kind::HEADING || l < b.level)) governing = at[l];
				b.heading = governing;
				if (b.kind == Block::Kind::HEADING && b.content) {
					at[b.level] = i + 1;
					for (unsigned l = b.level + 1u; l < 7; l++) at[l] = 0;
				}
			}
		}

		void _finish_links()
		{
			u32 kept = 0;
			Str const base = _base_href.n
			               ? resolve_url(misc, _page_url, decode_line(misc, _base_href, charset))
			               : _page_url;
			for (u32 i = 0; i < num_links; i++) {
				Link l = links[i];
				if (l.block >= num_blocks || !blocks[l.block].content
				 || l.text_begin < blocks[l.block].text_begin
				 || l.text_begin >= blocks[l.block].text_end) continue;
				l.text_end = min(l.text_end, blocks[l.block].text_end);
				size_t const mark = misc.len();
				Str const href = decode_line(misc, l.raw_href, charset, true, 2000);
				if (href.at(0) == '#') { misc.rewind(mark); continue; }
				l.url = resolve_url(misc, base.n ? base : _page_url, href);
				if (!l.url.n) { misc.rewind(mark); continue; }
				links[kept++] = l;
			}
			num_links = kept;
		}

		State _judge(size_t content, bool rendered) const
		{
			auto says = [&] (Str const &s) {
				return meta.title.text.contains(s)
				    || text.str(0, min(text.len(), size_t(1500))).contains(s); };

			if (content < 1200 && (says("just a moment...") || says("captcha")
			 || says("verify you are human") || says("are you a robot")
			 || says("access denied") || says("checking your browser")))
				return State::BLOCKED;
			if (_password_field && content < 600)
				return State::LOGIN;
			if (rendered)
				return content ? State::OK : State::EMPTY;
			if (content < 300 && (_noscript_js || _app_root)
			 && (script_bytes || _app_root))
				return State::NEEDS_JS;
			if (content < 100 && script_bytes > 20000)
				return State::NEEDS_JS;
			return content ? State::OK : State::EMPTY;
		}

	public:

		struct Input
		{
			Str html;
			Str url     { };       /* address of the page, base for its links */
			Str charset { };       /* as told by the web server, optional */
			bool rendered = false; /* scripts were already executed by a browser */
		};

		/**
		 * Memory needed to process a page of the given size in all cases
		 *
		 * Allocations are sized by what the page contains, a typical page needs
		 * much less than that.
		 */
		static size_t typical_memory(size_t html_size)
		{
			return html_size*8 + 1024*1024;
		}

		Page() { }

		void parse(Arena &arena, Input const &in)
		{
			html      = in.html;
			_page_url = in.url;

			if (html.starts("%PDF") || html.starts("\x89PNG") || html.starts("GIF8")
			 || (html.at(0) == 0xff && html.at(1) == 0xd8) || html.starts("PK\x03")) {
				state = State::NOT_HTML;
				return;
			}
			_detect_charset(in.charset);
			if (charset == Charset::UNSUPPORTED) {
				state = State::UNSUPPORTED_CHARSET;
				return;
			}

			/* determine the needed capacities */
			size_t tags = 0, anchors = 0;
			for (size_t i = 0; i < html.n; i++)
				if (html.at(i) == '<' && alpha(html.at(i + 1))) {
					tags++;
					if (lower(html.at(i + 1)) == 'a' && space(html.at(i + 2))) anchors++;
				}
			size_t const growth = (charset == Charset::UTF8) ? 1 : 2;

			_max_elems  = u32(min(tags + 1,   size_t(2000000)));
			_max_blocks = u32(min(tags*2 + 2, size_t(2000000)));
			_max_links  = u32(min(anchors,    size_t(100000)));

			elems  = arena.array<Element>(_max_elems);
			blocks = arena.array<Block>(_max_blocks);
			links  = arena.array<Link>(_max_links + 1);
			text.init(arena, html.n*growth + 64);
			misc.init(arena, html.n/2 + 32*1024);

			if (!elems || !blocks || !links || !text._cap || !misc._cap) {
				num_elems = num_blocks = num_links = 0;
				state = State::OUT_OF_MEMORY;
				return;
			}

			elems[0].tag   = Tag::BODY;
			elems[0].flags = Element::ROOT;
			num_elems = _depth = 1;
			_stack[0] = 0;

			for (size_t i = 0; i < html.n; ) {

				if (html.at(i) == '<') {
					u8 const c = html.at(i + 1);

					if (alpha(c)) {
						size_t k = i + 1;
						while (k < html.n && !space(html.at(k)) && html.at(k) != '>'
						                  && html.at(k) != '/') k++;
						Str const name = html.sub(i + 1, k - i - 1);
						size_t const at = i;
						i = k;
						_start_tag(name, at, i);
						continue;
					}
					if (c == '/' && alpha(html.at(i + 2))) {
						size_t k = i + 2;
						while (k < html.n && !space(html.at(k)) && html.at(k) != '>') k++;
						Str const name = html.sub(i + 2, k - i - 2);
						while (k < html.n && html.at(k) != '>') k++;
						i = min(k + 1, html.n);
						_end_tag(name, lookup_tag(name));
						continue;
					}
					if (c == '!' && html.at(i + 2) == '-' && html.at(i + 3) == '-') {
						/* '<!-->' and '<!--->' are complete comments */
						size_t k = i + 2;
						while (k < html.n && !(html.at(k) == '-' && html.at(k + 1) == '-'
						     && (html.at(k + 2) == '>'
						      || (html.at(k + 2) == '!' && html.at(k + 3) == '>')))) k++;
						while (k < html.n && html.at(k) != '>') k++;
						i = min(k + 1, html.n);
						continue;
					}
					if (c == '!' || c == '?' || c == '/') {
						while (i < html.n && html.at(i) != '>') i++;
						if (i < html.n) i++;
						continue;
					}
				}
				size_t const at = i++;
				while (i < html.n && html.at(i) != '<') i++;
				_add_text(at, i);
			}
			while (_depth > 1) _pop();
			_flush();

			truncated |= text.full;

			if (_og_title.valid()) {
				/* prefer the title without the name of the web site */
				if (!meta.title.valid() || meta.title.text.contains(_og_title.text))
					meta.title = _og_title;
			}

			_settle_junk();
			_score();
			_select();

			size_t content = _mark(false);
			if (content < 250) {
				size_t const relaxed = _mark(true);
				if (relaxed < content*2) content = _mark(false);
				else                     content = relaxed;
			}
			if (content < 250 && elems[0].text > content) {
				/* short pages: take everything visible that is no navigation */
				for (u32 i = 0; i < num_elems; i++) elems[i].flags |= Element::CONTENT;
				content = _mark(false);
			}
			_finish_headings();
			_finish_links();
			state = _judge(content, in.rendered);
		}
};

#endif /* _W1__PAGE_H_ */
