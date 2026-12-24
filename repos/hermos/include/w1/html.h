/*
 * \brief  HTML tokenizer, character decoding, and tag properties
 */

#ifndef _W1__HTML_H_
#define _W1__HTML_H_

#include <w1/base.h>
#include <w1/entities.h>

namespace W1 {

	/**
	 * Decode one character at position 'i' and advance 'i'
	 *
	 * Broken bytes yield U+FFFD, the function always makes progress.
	 */
	static inline u32 next_char(Str const &s, size_t &i, Charset cs,
	                            bool entities = true, bool attr = false)
	{
		u8 const c = s.at(i);

		if (c == '&' && entities) {

			size_t k = i + 1;

			if (s.at(k) == '#') {
				k++;
				bool const hex = (s.at(k) | 32) == 'x';
				if (hex) k++;
				u32 v = 0;
				size_t const start = k;
				for (; k < s.n; k++) {
					u8 const d = lower(s.at(k));
					u32 const x = digit(d) ? d - '0'
					            : (hex && d >= 'a' && d <= 'f') ? d - 'a' + 10 : 99;
					if (x == 99) break;
					if (v < 0x200000) v = v*(hex ? 16 : 10) + x;
				}
				if (k > start) {
					if (s.at(k) == ';') k++;
					i = k;
					if (v >= 0x80 && v < 0xa0) return cp1252(u8(v));
					if (!v || v > 0x10ffff || (v >= 0xd800 && v < 0xe000))
						return 0xfffd;
					return v;
				}
			} else {
				while (k < s.n && k - i < 12 && (alpha(s.at(k)) || digit(s.at(k)))) k++;

				Str const name = s.sub(i + 1, k - i - 1);

				if (s.at(k) == ';') {
					if (u32 const v = named_entity(name)) { i = k + 1; return v; }
				} else if (!attr) {
					/* sloppy pages omit the semicolon of the basic ones */
					Str const basic[] = { "amp", "lt", "gt", "quot", "nbsp" };
					for (Str const &b : basic)
						if (name == b) { i = k; return named_entity(name); }
				}
			}
			i++;
			return '&';
		}

		if (c < 0x80) { i++; return c; }

		if (cs == Charset::CP1252) { i++; return cp1252(c); }
		if (cs == Charset::CP1251) { i++; return cp1251(c); }

		u32 cp = 0;
		unsigned const len = decode_utf8(s, i, cp);
		if (len) { i += len; return cp; }
		i++;
		return 0xfffd;
	}


	/**
	 * Append decoded text on a single line, without disguising characters
	 */
	static inline Str decode_line(Text &out, Str const &raw, Charset cs,
	                              bool entities = true, size_t max_len = 1000)
	{
		size_t const start = out.len();
		bool gap = false;
		for (size_t i = 0; i < raw.n; ) {
			u32 const c = next_char(raw, i, cs, entities, true);
			if (c == 0xa0 || (c < 0x80 && space(u8(c)))) { gap = true; continue; }
			if (invisible(c)) continue;
			if (out.len() - start + 5 > max_len) break;
			if (gap && out.len() > start) out.append(" ", 1);
			gap = false;
			out.codepoint(c);
		}
		return out.str(start, out.len());
	}


	enum Tag_flags : u32 {
		VOID = 1,       /* never has content */
		BLOCK = 2,      /* separates text */
		RAW = 4,        /* content is no markup */
		DROP = 8,       /* content is never shown as text */
		CLOSES_P = 16,
		JUNK_TAG = 32,  /* navigation and the like */
		SCOPE = 64,     /* implied end tags don't reach beyond */
		INLINE = 128,
	};

	enum class Tag : u8 {
		OTHER, HTML, HEAD, BODY, TITLE, META, LINK, BASE, SCRIPT, STYLE,
		NOSCRIPT, TEMPLATE, SVG, MATH, IFRAME, OBJECT, VIDEO, AUDIO, CANVAS,
		SELECT, OPTION, TEXTAREA, BUTTON, DIALOG, FORM, INPUT, LABEL, FIELDSET,
		NAV, FOOTER, ASIDE, HEADER, ARTICLE, MAIN, SECTION, DIV, P, PRE,
		BLOCKQUOTE, H1, H2, H3, H4, H5, H6, UL, OL, LI, DL, DT, DD, TABLE,
		CAPTION, THEAD, TBODY, TFOOT, TR, TD, TH, BR, HR, IMG, A, SPAN, INL,
		FIGURE, FIGCAPTION, ADDRESS, DETAILS, SUMMARY, CENTER, VOIDS };

	struct Tag_info { char const *name; Tag tag; u32 flags; };

	static constexpr Tag_info tag_info[] = {
		{ "a", Tag::A, INLINE }, { "span", Tag::SPAN, INLINE },
		{ "div", Tag::DIV, BLOCK|CLOSES_P }, { "p", Tag::P, BLOCK|CLOSES_P },
		{ "li", Tag::LI, BLOCK|CLOSES_P }, { "ul", Tag::UL, BLOCK|CLOSES_P },
		{ "b", Tag::INL, INLINE }, { "i", Tag::INL, INLINE },
		{ "em", Tag::INL, INLINE }, { "strong", Tag::INL, INLINE },
		{ "br", Tag::BR, VOID }, { "img", Tag::IMG, VOID },
		{ "td", Tag::TD, BLOCK|SCOPE }, { "th", Tag::TH, BLOCK|SCOPE },
		{ "tr", Tag::TR, BLOCK }, { "tbody", Tag::TBODY, BLOCK },
		{ "thead", Tag::THEAD, BLOCK }, { "tfoot", Tag::TFOOT, BLOCK },
		{ "table", Tag::TABLE, BLOCK|SCOPE|CLOSES_P },
		{ "caption", Tag::CAPTION, BLOCK|SCOPE },
		{ "h1", Tag::H1, BLOCK|CLOSES_P }, { "h2", Tag::H2, BLOCK|CLOSES_P },
		{ "h3", Tag::H3, BLOCK|CLOSES_P }, { "h4", Tag::H4, BLOCK|CLOSES_P },
		{ "h5", Tag::H5, BLOCK|CLOSES_P }, { "h6", Tag::H6, BLOCK|CLOSES_P },
		{ "ol", Tag::OL, BLOCK|CLOSES_P }, { "dl", Tag::DL, BLOCK|CLOSES_P },
		{ "dt", Tag::DT, BLOCK|CLOSES_P }, { "dd", Tag::DD, BLOCK|CLOSES_P },
		{ "script", Tag::SCRIPT, RAW|DROP }, { "style", Tag::STYLE, RAW|DROP },
		{ "noscript", Tag::NOSCRIPT, RAW|DROP },
		{ "meta", Tag::META, VOID }, { "link", Tag::LINK, VOID },
		{ "title", Tag::TITLE, RAW|DROP }, { "base", Tag::BASE, VOID },
		{ "html", Tag::HTML, BLOCK }, { "head", Tag::HEAD, BLOCK },
		{ "body", Tag::BODY, BLOCK },
		{ "article", Tag::ARTICLE, BLOCK|CLOSES_P },
		{ "main", Tag::MAIN, BLOCK|CLOSES_P },
		{ "section", Tag::SECTION, BLOCK|CLOSES_P },
		{ "header", Tag::HEADER, BLOCK|CLOSES_P },
		{ "nav", Tag::NAV, BLOCK|CLOSES_P|JUNK_TAG },
		{ "menu", Tag::NAV, BLOCK|CLOSES_P|JUNK_TAG },
		{ "footer", Tag::FOOTER, BLOCK|CLOSES_P|JUNK_TAG },
		{ "aside", Tag::ASIDE, BLOCK|CLOSES_P|JUNK_TAG },
		{ "pre", Tag::PRE, BLOCK|CLOSES_P },
		{ "blockquote", Tag::BLOCKQUOTE, BLOCK|CLOSES_P },
		{ "figure", Tag::FIGURE, BLOCK|CLOSES_P },
		{ "figcaption", Tag::FIGCAPTION, BLOCK|CLOSES_P },
		{ "address", Tag::ADDRESS, BLOCK|CLOSES_P },
		{ "details", Tag::DETAILS, BLOCK|CLOSES_P },
		{ "summary", Tag::SUMMARY, BLOCK|CLOSES_P },
		{ "center", Tag::CENTER, BLOCK|CLOSES_P },
		{ "hr", Tag::HR, VOID|BLOCK|CLOSES_P },
		{ "form", Tag::FORM, BLOCK|CLOSES_P },
		{ "fieldset", Tag::FIELDSET, BLOCK|CLOSES_P },
		{ "legend", Tag::LABEL, BLOCK },
		{ "label", Tag::LABEL, INLINE }, { "input", Tag::INPUT, VOID },
		{ "button", Tag::BUTTON, DROP|SCOPE },
		{ "select", Tag::SELECT, DROP }, { "option", Tag::OPTION, DROP },
		{ "datalist", Tag::SELECT, DROP },
		{ "textarea", Tag::TEXTAREA, RAW|DROP },
		{ "dialog", Tag::DIALOG, BLOCK|CLOSES_P|JUNK_TAG },
		{ "template", Tag::TEMPLATE, DROP }, { "svg", Tag::SVG, DROP },
		{ "math", Tag::MATH, DROP }, { "canvas", Tag::CANVAS, DROP },
		{ "iframe", Tag::IFRAME, RAW|DROP }, { "noembed", Tag::IFRAME, RAW|DROP },
		{ "noframes", Tag::IFRAME, RAW|DROP }, { "xmp", Tag::IFRAME, RAW|DROP },
		{ "object", Tag::OBJECT, DROP|SCOPE },
		{ "video", Tag::VIDEO, DROP }, { "audio", Tag::AUDIO, DROP },
		{ "abbr", Tag::INL, INLINE }, { "cite", Tag::INL, INLINE },
		{ "code", Tag::INL, INLINE }, { "del", Tag::INL, INLINE },
		{ "dfn", Tag::INL, INLINE }, { "font", Tag::INL, INLINE },
		{ "ins", Tag::INL, INLINE }, { "kbd", Tag::INL, INLINE },
		{ "mark", Tag::INL, INLINE }, { "q", Tag::INL, INLINE },
		{ "s", Tag::INL, INLINE }, { "samp", Tag::INL, INLINE },
		{ "small", Tag::INL, INLINE }, { "strike", Tag::INL, INLINE },
		{ "sub", Tag::INL, INLINE }, { "sup", Tag::INL, INLINE },
		{ "time", Tag::INL, INLINE }, { "tt", Tag::INL, INLINE },
		{ "u", Tag::INL, INLINE }, { "var", Tag::INL, INLINE },
		{ "big", Tag::INL, INLINE },
		{ "area", Tag::VOIDS, VOID }, { "col", Tag::VOIDS, VOID },
		{ "embed", Tag::VOIDS, VOID }, { "param", Tag::VOIDS, VOID },
		{ "source", Tag::VOIDS, VOID }, { "track", Tag::VOIDS, VOID },
		{ "wbr", Tag::VOIDS, VOID },
	};

	static inline Tag_info lookup_tag(Str const &name)
	{
		for (Tag_info const &t : tag_info) {
			size_t i = 0;
			while (i < name.n && t.name[i] && lower(name.at(i)) == u8(t.name[i])) i++;
			if (i == name.n && !t.name[i]) return t;
		}
		return { "", Tag::OTHER, INLINE };
	}


	/**
	 * Call 'fn(name, raw value)' for each attribute
	 *
	 * \param i  position after the tag name
	 * \return   position after the closing '>'
	 */
	static inline size_t for_each_attr(Str const &s, size_t i, auto const &fn)
	{
		for (;;) {
			while (i < s.n && (space(s.at(i)) || s.at(i) == '/')) i++;
			if (i >= s.n)       return s.n;
			if (s.at(i) == '>') return i + 1;

			size_t const name_at = i++;   /* a leading '=' is part of the name */
			while (i < s.n && !space(s.at(i)) && s.at(i) != '/'
			                && s.at(i) != '>' && s.at(i) != '=') i++;
			Str const name = s.sub(name_at, i - name_at);

			while (i < s.n && space(s.at(i))) i++;

			Str value;
			if (s.at(i) == '=') {
				i++;
				while (i < s.n && space(s.at(i))) i++;
				u8 const quote = s.at(i);
				if (quote == '"' || quote == '\'') {
					size_t const at = ++i;
					while (i < s.n && s.at(i) != quote) i++;
					value = s.sub(at, i - at);
					if (i < s.n) i++;
				} else {
					size_t const at = i;
					while (i < s.n && !space(s.at(i)) && s.at(i) != '>') i++;
					value = s.sub(at, i - at);
				}
			}
			fn(name, value);
		}
	}
}

#endif /* _W1__HTML_H_ */
