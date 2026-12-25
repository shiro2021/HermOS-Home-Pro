/*
 * \brief  Layout and drawing of the W1 browser
 *
 * This header knows nothing of Genode: the browser component and the host
 * preview (src/test/w1_browser_host) both use it. It draws into a 32-bit
 * XRGB pixel buffer.
 *
 * A page is what W1 made of it: blocks of text (paragraph, heading, list item,
 * table row, quote, preformatted, caption) and the links inside them. No
 * script ever runs and no markup of the page reaches this code, only text.
 */

#ifndef _W1_BROWSER__PAGE_VIEW_H_
#define _W1_BROWSER__PAGE_VIEW_H_

#include "scene_gfx.h"   /* stb_truetype with its arena allocator */

namespace W1b {

	using u8  = uint8_t;
	using u16 = uint16_t;
	using u32 = uint32_t;
	using i32 = int32_t;

	static inline size_t slen(char const *s) { size_t n = 0; while (s && s[n]) n++; return n; }
	static inline void   copy(void *d, void const *s, size_t n) { HM_MEMCPY(d, s, n); }

	template <typename T> static inline T min(T a, T b) { return a < b ? a : b; }
	template <typename T> static inline T max(T a, T b) { return a > b ? a : b; }

	/**
	 * Memory handed out from one block, released as a whole
	 */
	struct Pool
	{
		u8    *base = nullptr;
		size_t size = 0, used = 0;

		void  reset() { used = 0; }
		void *alloc(size_t n)
		{
			n = (n + 15) & ~size_t(15);
			if (!base || used + n > size) return nullptr;
			void *p = base + used; used += n; return p;
		}
	};

	enum Kind : u8 { PARA, HEADING, ITEM, ROW, HEAD_ROW, QUOTE, PRE, CAPTION };

	static inline Kind kind_from_name(char const *s, size_t n)
	{
		struct { char const *name; Kind kind; } const kinds[] = {
			{ "para", PARA }, { "heading", HEADING }, { "item", ITEM }, { "row", ROW },
			{ "head_row", HEAD_ROW }, { "quote", QUOTE }, { "pre", PRE }, { "caption", CAPTION } };
		for (auto const &k : kinds)
			if (slen(k.name) == n) {
				bool same = true;
				for (size_t i = 0; i < n; i++) if (k.name[i] != s[i]) same = false;
				if (same) return k.kind;
			}
		return PARA;
	}

	struct Block
	{
		u32  off, len;      /* text in Document::text */
		u32  t;             /* position in W1's decoded text, links refer to it */
		u32  first_link, num_links;
		Kind kind;
		u8   level;
	};

	struct Link
	{
		u32 t0, t1;         /* link text, position in W1's decoded text */
		u32 off, len;       /* address in Document::text */
	};

	/**
	 * A page as W1 delivered it
	 */
	struct Document
	{
		char  *text = nullptr;  u32 text_cap = 0,   text_len = 0;
		Block *blocks = nullptr; u32 max_blocks = 0, num_blocks = 0;
		Link  *links = nullptr;  u32 max_links = 0,  num_links = 0;

		u32 title_off = 0, title_len = 0;
		u32 url_off   = 0, url_len   = 0;
		u32 hidden_bytes = 0, disguised = 0;
		bool truncated = false;

		bool init(Pool &pool, size_t bytes, u32 nblocks, u32 nlinks)
		{
			text   = (char  *)pool.alloc(bytes + 1);
			blocks = (Block *)pool.alloc(sizeof(Block)*(nblocks + 1));
			links  = (Link  *)pool.alloc(sizeof(Link) *(nlinks + 1));
			if (!text || !blocks || !links) { text = nullptr; return false; }
			text_cap = u32(bytes); max_blocks = nblocks; max_links = nlinks;
			text_len = num_blocks = num_links = 0;
			title_off = title_len = url_off = url_len = hidden_bytes = disguised = 0;
			truncated = false;
			return true;
		}

		bool valid() const { return text != nullptr; }

		/* append bytes, return their offset */
		u32 add_text(char const *s, size_t n)
		{
			n = min(n, size_t(text_cap - text_len));
			u32 const off = text_len;
			copy(text + text_len, s, n);
			text_len += u32(n);
			text[text_len] = 0;
			return off;
		}

		/* the last text added becomes a block, 't' is W1's position of it */
		void add_block(Kind kind, unsigned level, u32 off, u32 t)
		{
			if (num_blocks == max_blocks || text_len <= off) return;
			blocks[num_blocks++] = { off, text_len - off, t, 0, 0, kind, u8(level) };
		}

		void add_link(u32 t0, u32 t1, u32 off)
		{
			if (num_links == max_links || t1 <= t0) return;
			links[num_links++] = { t0, t1, off, text_len - off };
		}

		/**
		 * Assign the links to their blocks, both are in the order of the page
		 */
		void finish()
		{
			/* W1 reports both in document order; sort the links to be safe */
			for (u32 i = 1; i < num_links; i++)
				for (u32 j = i; j && links[j - 1].t0 > links[j].t0; j--) {
					Link const l = links[j]; links[j] = links[j - 1]; links[j - 1] = l; }

			u32 l = 0;
			for (u32 b = 0; b < num_blocks; b++) {
				Block &blk = blocks[b];
				while (l < num_links && links[l].t0 < blk.t) l++;
				blk.first_link = l;
				u32 n = 0;
				while (l + n < num_links && links[l + n].t0 < blk.t + blk.len) n++;
				blk.num_links = n;
				l += n;
			}
		}

		char const *str(u32 off) const { return text + off; }
	};


	/***********
	 ** Fonts **
	 ***********/

	struct Font
	{
		stbtt_fontinfo info { };
		bool ok = false;
		int  asc = 0, desc = 0, gap = 0;

		bool load(void const *data)
		{
			unsigned char const *d = (unsigned char const *)data;
			ok = d && stbtt_InitFont(&info, d, stbtt_GetFontOffsetForIndex(d, 0)) != 0;
			if (ok) stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
			return ok;
		}
	};

	static inline int decode_utf8(char const *s, char const *end, char const **next)
	{
		unsigned char const *u = (unsigned char const *)s;
		size_t const left = size_t(end - s);
		auto cont = [&] (size_t i) { return i < left && (u[i] & 0xc0) == 0x80; };
		if (u[0] < 0x80) { *next = s + 1; return u[0]; }
		if ((u[0] & 0xe0) == 0xc0 && cont(1)) { *next = s + 2; return ((u[0] & 0x1f) << 6) | (u[1] & 0x3f); }
		if ((u[0] & 0xf0) == 0xe0 && cont(1) && cont(2)) {
			*next = s + 3; return ((u[0] & 0x0f) << 12) | ((u[1] & 0x3f) << 6) | (u[2] & 0x3f); }
		if ((u[0] & 0xf8) == 0xf0 && cont(1) && cont(2) && cont(3)) {
			*next = s + 4;
			return ((u[0] & 0x07) << 18) | ((u[1] & 0x3f) << 12) | ((u[2] & 0x3f) << 6) | (u[3] & 0x3f); }
		*next = s + 1; return 0xfffd;
	}

	/**
	 * Rasterized glyphs, kept until the cache is full
	 */
	struct Glyph_cache
	{
		struct Glyph { u32 key; i32 x0, y0; u16 w, h; i32 adv; u8 *bmp; };

		enum { SLOTS = 8192 };

		Glyph  *slots = nullptr;
		Pool    bitmaps { };
		Font   *fonts[4] { };

		bool init(Pool &pool, size_t bitmap_bytes)
		{
			slots = (Glyph *)pool.alloc(sizeof(Glyph)*SLOTS);
			bitmaps.base = (u8 *)pool.alloc(bitmap_bytes);
			bitmaps.size = bitmaps.base ? bitmap_bytes : 0;
			clear();
			return slots && bitmaps.base;
		}

		void clear()
		{
			if (slots) for (unsigned i = 0; i < SLOTS; i++) slots[i].key = 0;
			bitmaps.reset();
		}

		Glyph const *get(unsigned font, unsigned px, int cp)
		{
			Font *f = fonts[font & 3];
			if (!slots || !f || !f->ok) return nullptr;
			if (cp < 0x20) cp = ' ';
			u32 const key = 1u | (u32(font & 3) << 1) | (u32(px & 127) << 3) | (u32(cp & 0x1fffff) << 10);
			u32 h = key * 2654435761u;
			for (unsigned probe = 0; probe < 64; probe++) {
				Glyph &g = slots[(h + probe) & (SLOTS - 1)];
				if (g.key == key) return &g;
				if (g.key == 0) return _make(g, key, *f, px, cp);
			}
			/* table crowded: start again */
			clear();
			return get(font, px, cp);
		}

		Glyph const *_make(Glyph &g, u32 key, Font &f, unsigned px, int cp)
		{
			float const scale = stbtt_ScaleForPixelHeight(&f.info, float(px));
			int adv, lsb;
			stbtt_GetCodepointHMetrics(&f.info, cp, &adv, &lsb);
			int x0, y0, x1, y1;
			stbtt_GetCodepointBitmapBox(&f.info, cp, scale, scale, &x0, &y0, &x1, &y1);
			int const w = max(0, x1 - x0), hgt = max(0, y1 - y0);
			u8 *bmp = nullptr;
			if (w && hgt && w <= 160 && hgt <= 160) {
				bmp = (u8 *)bitmaps.alloc(size_t(w)*hgt);
				if (!bmp) { clear(); return nullptr; }
				Scene::text_arena().reset();
				for (int i = 0; i < w*hgt; i++) bmp[i] = 0;
				stbtt_MakeCodepointBitmap(&f.info, bmp, w, hgt, w, scale, scale, cp);
			}
			g = { key, x0, y0, u16(bmp ? w : 0), u16(bmp ? hgt : 0), int(float(adv)*scale + 0.5f), bmp };
			return &g;
		}
	};


	/************
	 ** Canvas **
	 ************/

	struct Color { u8 r, g, b; };

	static inline Color mix(Color a, Color b, unsigned t /* 0..255 */)
	{
		return { u8((a.r*(255 - t) + b.r*t)/255), u8((a.g*(255 - t) + b.g*t)/255),
		         u8((a.b*(255 - t) + b.b*t)/255) };
	}

	struct Canvas
	{
		u32 *px; int w, h;
		int clip_x0 = 0, clip_y0 = 0, clip_x1 = 0, clip_y1 = 0;

		Canvas(u32 *p, int w, int h) : px(p), w(w), h(h), clip_x1(w), clip_y1(h) { }

		void clip(int x0, int y0, int x1, int y1)
		{
			clip_x0 = max(0, x0); clip_y0 = max(0, y0); clip_x1 = min(w, x1); clip_y1 = min(h, y1);
		}
		void unclip() { clip_x0 = clip_y0 = 0; clip_x1 = w; clip_y1 = h; }

		static u32 pack(Color c) { return (u32(c.r) << 16) | (u32(c.g) << 8) | c.b; }

		void blend(int x, int y, Color c, unsigned a)
		{
			if (x < clip_x0 || y < clip_y0 || x >= clip_x1 || y >= clip_y1 || !a) return;
			u32 &d = px[y*w + x];
			if (a >= 255) { d = pack(c); return; }
			unsigned const r = (d >> 16) & 0xff, g = (d >> 8) & 0xff, b = d & 0xff;
			d = (((c.r*a + r*(255 - a))/255) << 16) | (((c.g*a + g*(255 - a))/255) << 8)
			  | ((c.b*a + b*(255 - a))/255);
		}

		void fill(int x, int y, int fw, int fh, Color c)
		{
			int const x0 = max(x, clip_x0), y0 = max(y, clip_y0);
			int const x1 = min(x + fw, clip_x1), y1 = min(y + fh, clip_y1);
			u32 const v = pack(c);
			for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) px[j*w + i] = v;
		}

		void fill_alpha(int x, int y, int fw, int fh, Color c, unsigned a)
		{
			for (int j = y; j < y + fh; j++) for (int i = x; i < x + fw; i++) blend(i, j, c, a);
		}

		/* vertical gradient */
		void gradient(int x, int y, int fw, int fh, Color top, Color bottom)
		{
			for (int j = 0; j < fh; j++) fill(x, y + j, fw, 1, mix(top, bottom, unsigned(j*255/max(1, fh - 1))));
		}

		/* anti-aliased rounded rectangle, filled or as outline of thickness 'line' */
		void rrect(float x, float y, float rw, float rh, float r, Color c, float line = 0, unsigned alpha = 255)
		{
			int const x0 = int(x) - 1, y0 = int(y) - 1, x1 = int(x + rw) + 2, y1 = int(y + rh) + 2;
			float const cx = x + rw*0.5f, cy = y + rh*0.5f, hw = rw*0.5f, hh = rh*0.5f;
			for (int j = y0; j < y1; j++)
				for (int i = x0; i < x1; i++) {
					float const d = Scene::sd_rrect(float(i) + 0.5f, float(j) + 0.5f, cx, cy, hw, hh, r);
					float cov;
					if (line > 0) {
						float const e = (d < 0 ? -d : d) - line*0.5f;
						cov = 0.5f - e;
					} else cov = 0.5f - d;
					if (cov <= 0) continue;
					if (cov > 1) cov = 1;
					blend(i, j, c, unsigned(cov*float(alpha)));
				}
		}

		/* anti-aliased line segment of thickness 't' */
		void line(float ax, float ay, float bx, float by, float t, Color c)
		{
			int const x0 = int(min(ax, bx) - t) - 1, x1 = int(max(ax, bx) + t) + 2;
			int const y0 = int(min(ay, by) - t) - 1, y1 = int(max(ay, by) + t) + 2;
			float const dx = bx - ax, dy = by - ay, len2 = dx*dx + dy*dy;
			for (int j = y0; j < y1; j++)
				for (int i = x0; i < x1; i++) {
					float const px_ = float(i) + 0.5f - ax, py_ = float(j) + 0.5f - ay;
					float k = len2 > 0 ? (px_*dx + py_*dy)/len2 : 0;
					k = k < 0 ? 0 : (k > 1 ? 1 : k);
					float const ex = px_ - k*dx, ey = py_ - k*dy;
					float const d = Scene::sqrtf_(ex*ex + ey*ey) - t*0.5f;
					float cov = 0.5f - d;
					if (cov <= 0) continue;
					if (cov > 1) cov = 1;
					blend(i, j, c, unsigned(cov*255));
				}
		}

		/* anti-aliased circular arc from angle a0 to a1 (radians, clockwise from +x) */
		void arc(float cx, float cy, float r, float a0, float a1, float t, Color c)
		{
			int const steps = 24;
			float px_ = cx + r*Scene::cosf_(a0), py_ = cy + r*Scene::sinf_(a0);
			for (int s = 1; s <= steps; s++) {
				float const a = a0 + (a1 - a0)*float(s)/float(steps);
				float const nx = cx + r*Scene::cosf_(a), ny = cy + r*Scene::sinf_(a);
				line(px_, py_, nx, ny, t, c);
				px_ = nx; py_ = ny;
			}
		}
	};


	/*************
	 ** Styles  **
	 *************/

	enum Font_id { REGULAR = 0, SEMIBOLD = 1, MEDIUM = 2 };

	struct Style { u8 font; u8 px; u8 line; Color color; };

	namespace Theme {
		static constexpr Color page       { 17, 20, 25 };
		static constexpr Color text       { 226, 228, 233 };
		static constexpr Color heading    { 248, 249, 251 };
		static constexpr Color muted      { 142, 149, 160 };
		static constexpr Color link       { 255, 158, 72 };   /* Solar Orange, lighter for text on dark */
		static constexpr Color link_hover { 255, 190, 120 };
		static constexpr Color solar      { 255, 140, 40 };
		static constexpr Color rule       { 46, 52, 62 };
		static constexpr Color pre_bg     { 24, 28, 35 };
		static constexpr Color row_head   { 30, 35, 43 };
		static constexpr Color bar_top    { 30, 34, 41 };
		static constexpr Color bar_bottom { 21, 24, 30 };
		static constexpr Color field      { 12, 14, 18 };
		static constexpr Color field_line { 52, 58, 69 };
		static constexpr Color icon       { 196, 201, 210 };
		static constexpr Color icon_off   { 82, 88, 99 };
		static constexpr Color green      { 108, 196, 132 };
	}

	static inline Style style_for(Kind k, unsigned level)
	{
		switch (k) {
		case HEADING:
			switch (level) {
			case 1:  return { SEMIBOLD, 30, 40, Theme::heading };
			case 2:  return { SEMIBOLD, 24, 32, Theme::heading };
			case 3:  return { SEMIBOLD, 20, 28, Theme::heading };
			default: return { SEMIBOLD, 17, 24, Theme::heading };
			}
		case HEAD_ROW: return { SEMIBOLD, 14, 21, Theme::heading };
		case ROW:      return { REGULAR,  14, 21, Theme::text };
		case PRE:      return { REGULAR,  13, 19, { 205, 214, 200 } };
		case CAPTION:  return { MEDIUM,   13, 19, Theme::muted };
		case QUOTE:    return { REGULAR,  16, 26, { 200, 204, 212 } };
		default:       return { REGULAR,  16, 26, Theme::text };
		}
	}


	/************
	 ** Layout **
	 ************/

	struct Run
	{
		i32 x, y;          /* top left in page coordinates */
		u32 off, len;      /* text in the document */
		i32 w;             /* width of the visible text */
		i32 link;          /* index into Document::links or -1 */
		u8  style_kind, style_level;
	};

	struct Deco
	{
		enum Type : u8 { BULLET, QUOTE_BAR, PRE_BOX, ROW_LINE, HEAD_ROW_BOX, RULE };
		i32 x, y, w, h;
		Type type;
	};

	struct Layout
	{
		Run  *runs  = nullptr; u32 max_runs  = 0, num_runs  = 0;
		Deco *decos = nullptr; u32 max_decos = 0, num_decos = 0;
		i32   height = 0;
		i32   width  = 0;
		i32   column_x = 0, column_w = 0;

		bool init(Pool &pool, u32 nruns, u32 ndecos)
		{
			runs  = (Run  *)pool.alloc(sizeof(Run)*nruns);
			decos = (Deco *)pool.alloc(sizeof(Deco)*ndecos);
			max_runs = runs ? nruns : 0; max_decos = decos ? ndecos : 0;
			num_runs = num_decos = 0;
			return runs && decos;
		}

		void deco(Deco::Type t, i32 x, i32 y, i32 w, i32 h)
		{
			if (num_decos < max_decos) decos[num_decos++] = { x, y, w, h, t };
		}
	};

	/**
	 * Width of text at a style
	 */
	static inline int text_width(Glyph_cache &gc, Style const &st, char const *s, size_t n)
	{
		int w = 0;
		char const *end = s + n;
		for (char const *p = s; p < end; ) {
			char const *nxt;
			int const cp = decode_utf8(p, end, &nxt);
			if (Glyph_cache::Glyph const *g = gc.get(st.font, st.px, cp)) w += g->adv;
			p = nxt;
		}
		return w;
	}

	class Layouter
	{
		private:

			Document const &_doc;
			Layout         &_lay;
			Glyph_cache    &_gc;

			bool _space(char c) const { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

			/* link that covers W1 position 't' within block 'b', or -1 */
			i32 _link_at(Block const &b, u32 t, u32 &next_boundary) const
			{
				next_boundary = ~0u;
				for (u32 i = b.first_link; i < b.first_link + b.num_links; i++) {
					Link const &l = _doc.links[i];
					if (t >= l.t0 && t < l.t1) { next_boundary = l.t1; return i32(i); }
					if (l.t0 > t) { next_boundary = min(next_boundary, l.t0); break; }
				}
				return -1;
			}

			void _add_run(Kind k, unsigned level, i32 x, i32 y, u32 off, u32 len, i32 w, i32 link)
			{
				if (_lay.num_runs == _lay.max_runs) return;
				_lay.runs[_lay.num_runs++] = { x, y, off, len, w, link, u8(k), u8(level) };
			}

		public:

			Layouter(Document const &d, Layout &l, Glyph_cache &gc) : _doc(d), _lay(l), _gc(gc) { }

			/**
			 * Wrap the text [from, to) of block 'b' into the column [left, right)
			 *
			 * \return  y below the last line
			 */
			i32 wrap(Block const &b, u32 from, u32 to, i32 left, i32 right, i32 y, Kind k, unsigned level)
			{
				Style const st = style_for(k, level);
				int const space_w = max(1, text_width(_gc, st, " ", 1));

				i32 x = left;
				i32 run = -1;           /* index of the run being extended on this line */
				bool line_used = false;
				u32 i = from;

				while (i < to) {
					/* white space between words */
					u32 s = i;
					while (s < to && _space(_doc.text[b.off + s])) s++;
					if (s > i) {
						if (line_used) x += space_w;
						if (run >= 0) _lay.runs[run].len = (b.off + s) - _lay.runs[run].off;
						i = s;
						continue;
					}

					/* a word, or the part of it up to a link boundary */
					u32 boundary;
					i32 const link = _link_at(b, b.t + i, boundary);
					u32 e = i;
					while (e < to && !_space(_doc.text[b.off + e]) && b.t + e < boundary) e++;
					if (e == i) e = i + 1;

					char const *word = _doc.text + b.off + i;
					int ww = text_width(_gc, st, word, e - i);

					/* a word wider than the column is cut */
					if (ww > right - left) {
						u32 cut = i;
						int cw = 0;
						char const *end = _doc.text + b.off + e;
						for (char const *p = word; p < end; ) {
							char const *nxt;
							int const cp = decode_utf8(p, end, &nxt);
							Glyph_cache::Glyph const *g = _gc.get(st.font, st.px, cp);
							int const a = g ? g->adv : 0;
							if (cw + a > right - left && cut > i) break;
							cw += a; cut += u32(nxt - p); p = nxt;
						}
						e = cut; ww = cw;
					}

					bool const joined = line_used && run >= 0
					                 && _lay.runs[run].off + _lay.runs[run].len == b.off + i;

					if (line_used && x + ww > right) {
						y += st.line; x = left; run = -1; line_used = false;
					}

					if (run >= 0 && _lay.runs[run].link == link && joined) {
						_lay.runs[run].len = (b.off + e) - _lay.runs[run].off;
						_lay.runs[run].w   = x + ww - _lay.runs[run].x;
					} else {
						_add_run(k, level, x, y, b.off + i, e - i, ww, link);
						run = i32(_lay.num_runs) - 1;
					}
					x += ww;
					line_used = true;
					i = e;
				}
				return y + st.line;
			}

			/* lines of preformatted text, cut at the right edge */
			i32 pre(Block const &b, i32 left, i32 right, i32 y)
			{
				Style const st = style_for(PRE, 0);
				i32 const top = y;
				y += 10;
				u32 i = 0;
				while (i <= b.len) {
					u32 e = i;
					while (e < b.len && _doc.text[b.off + e] != '\n') e++;
					if (e > i) {
						u32 boundary;
						i32 const link = _link_at(b, b.t + i, boundary);
						_add_run(PRE, 0, left + 12, y, b.off + i, e - i,
						         text_width(_gc, st, _doc.text + b.off + i, e - i), link);
					}
					y += st.line;
					i = e + 1;
				}
				y += 10;
				_lay.deco(Deco::PRE_BOX, left, top, right - left, y - top);
				return y;
			}

			/* a table row: cells are separated by " | " in W1's text */
			i32 row(Block const &b, i32 left, i32 right, i32 y, bool head)
			{
				enum { MAX_CELLS = 12 };
				u32 from[MAX_CELLS], to[MAX_CELLS];
				unsigned n = 0;
				u32 start = 0;
				for (u32 i = 0; i + 3 <= b.len && n < MAX_CELLS - 1; i++) {
					char const *p = _doc.text + b.off + i;
					if (p[0] == ' ' && p[1] == '|' && p[2] == ' ') {
						from[n] = start; to[n] = i; n++;
						start = i + 3; i += 2;
					}
				}
				from[n] = start; to[n] = b.len; n++;

				i32 const pad = 8, colw = (right - left)/i32(n);
				i32 bottom = y;
				Kind const k = head ? HEAD_ROW : ROW;
				for (unsigned c = 0; c < n; c++) {
					i32 const cl = left + i32(c)*colw + pad, cr = left + i32(c + 1)*colw - pad;
					if (cr <= cl) continue;
					bottom = max(bottom, wrap(b, from[c], to[c], cl, cr, y + 5, k, 0) + 5);
				}
				if (head) _lay.deco(Deco::HEAD_ROW_BOX, left, y, right - left, bottom - y);
				_lay.deco(Deco::ROW_LINE, left, bottom, right - left, 1);
				return bottom;
			}

			void run(i32 view_w, char const *site_line)
			{
				_lay.num_runs = _lay.num_decos = 0;
				_lay.width = view_w;

				i32 const margin = view_w > 900 ? 48 : 24;
				i32 const col_w  = min(i32(780), view_w - 2*margin);
				i32 const left   = max(margin, (view_w - col_w)/2);
				i32 const right  = left + col_w;
				_lay.column_x = left; _lay.column_w = col_w;

				i32 y = 28;
				(void)site_line;

				Kind prev = PARA;
				for (u32 bi = 0; bi < _doc.num_blocks; bi++) {
					Block const &b = _doc.blocks[bi];
					Kind const k = b.kind;

					/* space between blocks */
					if (bi) {
						if (k == HEADING)                           y += b.level <= 2 ? 22 : 14;
						else if ((k == ROW || k == HEAD_ROW) && (prev == ROW || prev == HEAD_ROW)) y += 0;
						else if (k == ITEM && prev == ITEM)         y += 4;
						else                                        y += 12;
					}

					switch (k) {
					case HEADING:
						y = wrap(b, 0, b.len, left, right, y, HEADING, b.level ? b.level : 2);
						if (b.level == 1) { _lay.deco(Deco::RULE, left, y + 6, right - left, 1); y += 10; }
						break;
					case ITEM: {
						Style const st = style_for(ITEM, 0);
						_lay.deco(Deco::BULLET, left + 6, y + st.line/2 - 3, 6, 6);
						y = wrap(b, 0, b.len, left + 24, right, y, ITEM, 0);
						break;
					}
					case QUOTE: {
						i32 const top = y;
						y = wrap(b, 0, b.len, left + 20, right, y, QUOTE, 0);
						_lay.deco(Deco::QUOTE_BAR, left + 2, top, 3, y - top);
						break;
					}
					case PRE:      y = pre(b, left, right, y);                  break;
					case ROW:      y = row(b, left, right, y, false);           break;
					case HEAD_ROW: y = row(b, left, right, y, true);            break;
					case CAPTION:  y = wrap(b, 0, b.len, left, right, y, CAPTION, 0); break;
					default:       y = wrap(b, 0, b.len, left, right, y, PARA, 0); break;
					}
					prev = k;
				}
				_lay.height = y + 48;
			}
	};


	/*************
	 ** Drawing **
	 *************/

	static inline void draw_text(Canvas &c, Glyph_cache &gc, Style const &st, int x, int y,
	                             char const *s, size_t n, Color col)
	{
		Font const *f = gc.fonts[st.font & 3];
		if (!f || !f->ok) return;
		float const scale = stbtt_ScaleForPixelHeight(&f->info, float(st.px));
		int const lh = int(float(f->asc - f->desc)*scale);
		int const base = y + (st.line - lh)/2 + int(float(f->asc)*scale);
		if (y > c.clip_y1 || y + st.line < c.clip_y0) return;

		char const *end = s + n;
		int pen = x;
		for (char const *p = s; p < end; ) {
			char const *nxt;
			int const cp = decode_utf8(p, end, &nxt);
			p = nxt;
			Glyph_cache::Glyph const *g = gc.get(st.font, st.px, cp);
			if (!g) continue;
			if (pen > c.clip_x1) break;
			if (g->bmp) {
				int const ox = pen + g->x0, oy = base + g->y0;
				for (int j = 0; j < g->h; j++)
					for (int i = 0; i < g->w; i++)
						c.blend(ox + i, oy + j, col, g->bmp[j*g->w + i]);
			}
			pen += g->adv;
		}
	}

	static inline void draw_text(Canvas &c, Glyph_cache &gc, Style const &st, int x, int y,
	                             char const *s, Color col)
	{
		draw_text(c, gc, st, x, y, s, slen(s), col);
	}

	/**
	 * Draw the page, scrolled by 'scroll', into the area [x, y, w, h] of the canvas
	 */
	static inline void draw_page(Canvas &c, Glyph_cache &gc, Document const &doc, Layout const &lay,
	                             int ax, int ay, int aw, int ah, int scroll, i32 hover_link)
	{
		c.clip(ax, ay, ax + aw, ay + ah);
		c.fill(ax, ay, aw, ah, Theme::page);

		int const top = scroll, bottom = scroll + ah;

		for (u32 i = 0; i < lay.num_decos; i++) {
			Deco const &d = lay.decos[i];
			if (d.y + d.h < top || d.y > bottom) continue;
			int const x = ax + d.x, y = ay + d.y - scroll;
			switch (d.type) {
			case Deco::BULLET:       c.rrect(float(x), float(y), 6, 6, 3, Theme::solar); break;
			case Deco::QUOTE_BAR:    c.fill(x, y, d.w, d.h, Theme::solar); break;
			case Deco::PRE_BOX:      c.rrect(float(x), float(y), float(d.w), float(d.h), 6, Theme::pre_bg);
			                         c.rrect(float(x), float(y), float(d.w), float(d.h), 6, Theme::rule, 1); break;
			case Deco::HEAD_ROW_BOX: c.fill(x, y, d.w, d.h, Theme::row_head); break;
			case Deco::ROW_LINE:     c.fill(x, y, d.w, 1, Theme::rule); break;
			case Deco::RULE:         c.fill(x, y, d.w, 1, Theme::rule); break;
			}
		}

		for (u32 i = 0; i < lay.num_runs; i++) {
			Run const &r = lay.runs[i];
			Style const st = style_for(Kind(r.style_kind), r.style_level);
			if (r.y + st.line < top || r.y > bottom) continue;
			int const x = ax + r.x, y = ay + r.y - scroll;
			Color col = st.color;
			if (r.link >= 0) {
				bool const hover = r.link == hover_link;
				Link const &l = doc.links[r.link];
				/* a link around a whole paragraph (search results, teasers) stays readable as text */
				bool const prose = (l.t1 - l.t0) > 140 && r.style_kind != HEADING;
				col = hover ? Theme::link_hover : (prose ? st.color : Theme::link);
				int const uy = y + st.line - (st.line - st.px)/2 + 1;
				if (hover || !prose) c.fill_alpha(x, uy, r.w, 1, col, hover ? 255 : 90);
			}
			draw_text(c, gc, st, x, y, doc.text + r.off, r.len, col);
		}

		/* scroll bar */
		if (lay.height > ah) {
			int const th = max(28, ah*ah/lay.height);
			int const ty = ay + int((long long)(ah - th)*scroll/max(1, lay.height - ah));
			c.rrect(float(ax + aw - 8), float(ty + 2), 5, float(th - 4), 2.5f, { 90, 96, 108 });
		}
		c.unclip();
	}

	/**
	 * Link under the point (x, y) of the page area, or -1
	 */
	static inline i32 link_at(Layout const &lay, int x, int y, int scroll)
	{
		int const py = y + scroll;
		for (u32 i = 0; i < lay.num_runs; i++) {
			Run const &r = lay.runs[i];
			if (r.link < 0) continue;
			Style const st = style_for(Kind(r.style_kind), r.style_level);
			if (x >= r.x && x < r.x + r.w && py >= r.y && py < r.y + st.line) return r.link;
		}
		return -1;
	}


	/*************
	 ** Chrome  **
	 *************/

	/**
	 * Everything of the window that is not the page
	 */
	struct Chrome
	{
		enum { BAR_H = 54, STATUS_H = 26 };

		enum Button { NONE = -1, BACK = 0, FORWARD, RELOAD, HOME, ADDRESS };

		struct State
		{
			bool  can_back, can_forward, loading, address_focus, secure, stop;
			char const *address;      /* shown, or being edited */
			size_t      cursor;       /* while editing */
			bool        select_all;   /* typing replaces the address */
			char const *status_left;  /* hovered link, or what is going on */
			char const *status_right;
			unsigned    tick;         /* for the loading bar */
			Button      hover;
		};

		static int button_x(Button b) { return 12 + int(b)*40; }

		static Button button_at(int x, int y, int w)
		{
			if (y < 0 || y >= BAR_H) return NONE;
			for (int b = BACK; b <= HOME; b++)
				if (x >= button_x(Button(b)) && x < button_x(Button(b)) + 36 && y >= 9 && y < 45)
					return Button(b);
			int const fx = button_x(HOME) + 50;
			if (x >= fx && x < w - 16 && y >= 9 && y < 45) return ADDRESS;
			return NONE;
		}

		static void _icon(Canvas &c, Button b, int x, int y, Color col, bool stop)
		{
			float const cx = float(x) + 18, cy = float(y) + 18;
			switch (b) {
			case BACK:
				c.line(cx + 3, cy - 7, cx - 4, cy, 2.2f, col);
				c.line(cx - 4, cy, cx + 3, cy + 7, 2.2f, col);
				break;
			case FORWARD:
				c.line(cx - 3, cy - 7, cx + 4, cy, 2.2f, col);
				c.line(cx + 4, cy, cx - 3, cy + 7, 2.2f, col);
				break;
			case RELOAD:
				if (stop) {
					c.line(cx - 6, cy - 6, cx + 6, cy + 6, 2.2f, col);
					c.line(cx + 6, cy - 6, cx - 6, cy + 6, 2.2f, col);
				} else {
					float const a0 = -0.9f, r = 7.5f;
					c.arc(cx, cy, r, a0, a0 + 4.9f, 2.0f, col);
					/* arrow head at the start of the arc, pointing against the drawing direction */
					float const sx = cx + r*Scene::cosf_(a0), sy = cy + r*Scene::sinf_(a0);
					float const dx = Scene::sinf_(a0), dy = -Scene::cosf_(a0);   /* tangent */
					float const tx = sx + dx*2.5f, ty = sy + dy*2.5f;
					c.line(tx, ty, tx - dx*5 + dy*4.5f, ty - dy*5 - dx*4.5f, 2.0f, col);
					c.line(tx, ty, tx - dx*5 - dy*4.5f, ty - dy*5 + dx*4.5f, 2.0f, col);
				}
				break;
			case HOME:
				c.line(cx - 8, cy - 0.5f, cx, cy - 8, 2.0f, col);
				c.line(cx, cy - 8, cx + 8, cy - 0.5f, 2.0f, col);
				c.line(cx - 5.5f, cy - 2.5f, cx - 5.5f, cy + 7, 2.0f, col);
				c.line(cx + 5.5f, cy - 2.5f, cx + 5.5f, cy + 7, 2.0f, col);
				c.line(cx - 5.5f, cy + 7, cx + 5.5f, cy + 7, 2.0f, col);
				break;
			default: break;
			}
		}

		static void _lock(Canvas &c, int x, int y, Color col)
		{
			c.rrect(float(x), float(y + 6), 11, 8, 1.5f, col);
			c.arc(float(x) + 5.5f, float(y + 6), 3.5f, 3.1416f, 6.2832f, 1.6f, col);
		}

		static void draw(Canvas &c, Glyph_cache &gc, State const &s)
		{
			int const w = c.w, h = c.h;

			/* tool bar: carbon graphite with a fine weave */
			c.gradient(0, 0, w, BAR_H, Theme::bar_top, Theme::bar_bottom);
			for (int y = 0; y < BAR_H; y += 2)
				for (int x = (y/2) & 1; x < w; x += 4) c.blend(x, y, { 0, 0, 0 }, 18);
			c.fill(0, BAR_H - 1, w, 1, { 8, 9, 12 });

			for (int b = BACK; b <= HOME; b++) {
				Button const btn = Button(b);
				bool const enabled = (btn == BACK) ? s.can_back : (btn == FORWARD) ? s.can_forward : true;
				int const x = button_x(btn), y = 9;
				if (enabled && s.hover == btn) c.rrect(float(x), float(y), 36, 36, 8, { 46, 52, 62 });
				_icon(c, btn, x, y, enabled ? Theme::icon : Theme::icon_off, s.stop);
			}

			/* address field */
			int const fx = button_x(HOME) + 50, fw = w - fx - 16, fy = 9, fh = 36;
			c.rrect(float(fx), float(fy), float(fw), float(fh), 18, Theme::field);
			if (s.address_focus) {
				c.rrect(float(fx) - 1, float(fy) - 1, float(fw) + 2, float(fh) + 2, 19, Theme::solar, 3.0f, 50);
				c.rrect(float(fx), float(fy), float(fw), float(fh), 18, Theme::solar, 1.4f);
			} else
				c.rrect(float(fx), float(fy), float(fw), float(fh), 18, s.hover == ADDRESS ? Theme::muted : Theme::field_line, 1.0f);

			Style const st { REGULAR, 15, 36, Theme::text };
			int tx = fx + 18;
			if (s.secure && !s.address_focus) { _lock(c, tx, fy + 10, Theme::green); tx += 20; }
			c.clip(tx, fy, fx + fw - 16, fy + fh);
			size_t const n = slen(s.address);
			if (s.address_focus && s.select_all && n) {
				int const tw = text_width(gc, st, s.address, n);
				c.fill(tx - 2, fy + 8, min(tw + 4, fw - 36), fh - 16, { 120, 64, 20 });
			}
			if (!n)
				draw_text(c, gc, st, tx, fy, "Search or type a web address", Theme::muted);
			else {
				/* keep the cursor visible: scroll the text to the left if needed */
				int shift = 0;
				if (s.address_focus) {
					int const cw = text_width(gc, st, s.address, min(s.cursor, n));
					int const room = fx + fw - 28 - tx;
					if (cw > room) shift = cw - room;
				}
				draw_text(c, gc, st, tx - shift, fy, s.address, n, Theme::text);
				if (s.address_focus && (s.tick/30) % 2 == 0 && !s.select_all) {
					int const cw = text_width(gc, st, s.address, min(s.cursor, n));
					c.fill(tx - shift + cw, fy + 9, 2, fh - 18, Theme::solar);
				}
			}
			c.unclip();

			/* loading: a light that runs along the bottom of the tool bar */
			if (s.loading) {
				int const span = w/4, pos = int((s.tick*9) % unsigned(w + span)) - span;
				for (int x = max(0, pos); x < min(w, pos + span); x++) {
					unsigned const d = unsigned(x - pos)*255/unsigned(span);
					unsigned const a = d < 128 ? d*2 : (255 - d)*2;
					c.blend(x, BAR_H - 2, Theme::solar, a);
					c.blend(x, BAR_H - 1, Theme::solar, a);
				}
			}

			/* status line */
			int const sy = h - STATUS_H;
			c.fill(0, sy, w, STATUS_H, { 14, 16, 20 });
			c.fill(0, sy, w, 1, { 34, 38, 46 });
			Style const ss { REGULAR, 12, STATUS_H, Theme::muted };
			int const rw = s.status_right ? text_width(gc, ss, s.status_right, slen(s.status_right)) : 0;
			c.clip(12, sy, w - rw - 28, h);
			if (s.status_left) draw_text(c, gc, ss, 12, sy, s.status_left, Theme::muted);
			c.unclip();
			if (s.status_right) draw_text(c, gc, ss, w - rw - 12, sy, s.status_right, { 110, 118, 130 });
		}
	};
}

#endif /* _W1_BROWSER__PAGE_VIEW_H_ */
