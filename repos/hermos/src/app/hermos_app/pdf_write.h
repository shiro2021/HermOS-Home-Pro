/*
 * \brief  PDF writer
 *
 * Pages of text with embedded TrueType fonts (only the glyphs in use), so that every reader shows
 * exactly these letters, and searches and copies them (ToUnicode).
 */
#ifndef _HERMOS_APP__PDF_WRITE_H_
#define _HERMOS_APP__PDF_WRITE_H_
#include "kit.h"

namespace App {

struct Pdf_writer
{
	uint8_t *b; size_t cap, n = 0; bool full = false;
	enum { MAX_OBJ = 1200, MAX_PAGES = 500, GLYPHS = 65536/8 };
	size_t *off; int objs = 0;                  /* offset of object i + 1 */
	int page_obj[MAX_PAGES]; int pages = 0;

	struct Font { stbtt_fontinfo const *info; uint8_t const *data; uint8_t used[GLYPHS]; int obj; };
	Font *font[2]; float w, h;
	size_t stream_len_at = 0, stream_start = 0;

	template <typename H> Pdf_writer(H &host, Fonts &f, size_t capacity, float width, float height)
	: b((uint8_t *)host.alloc(capacity)), cap(capacity), off((size_t *)host.alloc(sizeof(size_t)*MAX_OBJ)), w(width), h(height)
	{
		for (int i = 0; i < 2; i++) font[i] = (Font *)host.alloc(sizeof(Font));
		reset(f);
	}
	void reset(Fonts &f)
	{
		n = 0; full = false; objs = 0; pages = 0;
		for (int i = 0; i < 2; i++) {
			font[i]->info = i ? &f.semi.info : &f.reg.info; font[i]->data = (uint8_t const *)(i ? f.semi_data : f.reg_data);
			for (int j = 0; j < GLYPHS; j++) font[i]->used[j] = 0;
			font[i]->used[0] = 1; font[i]->obj = 3 + i*5;
		}
		put("%PDF-1.7\n%\xe2\xe3\xcf\xd3\n");
		objs = 12;   /* 1 catalog, 2 page tree, 3..7 and 8..12 fonts */
	}

	void byte(uint8_t c) { if (n < cap) b[n++] = c; else full = true; }
	void put(char const *s) { while (*s) byte(uint8_t(*s++)); }
	void num(long v) { Str<24> s; s.num(v); put(s.s); }
	void real(float v) { if (v < 0) { byte('-'); v = -v; } long const k = long(v*100 + 0.5f); num(k/100); if (k % 100) { byte('.'); byte(uint8_t('0' + k/10%10)); if (k % 10) byte(uint8_t('0' + k%10)); } }
	void hex4(unsigned v) { static char const d[] = "0123456789ABCDEF"; for (int i = 12; i >= 0; i -= 4) byte(uint8_t(d[v >> i & 15])); }
	void begin(int obj) { if (obj < MAX_OBJ) off[obj - 1] = n; num(obj); put(" 0 obj\n"); }
	void end() { put("\nendobj\n"); }
	/* stream with its length filled in afterwards */
	void stream_begin(char const *extra) { put("<< "); put(extra); put("/Length "); stream_len_at = n; put("0000000000 >>\nstream\n"); stream_start = n; }
	void stream_end() { size_t l = n - stream_start; for (int i = 9; i >= 0; i--) { if (stream_len_at + size_t(i) < cap) b[stream_len_at + size_t(i)] = uint8_t('0' + l % 10); l /= 10; } put("\nendstream"); }

	bool page_begin()
	{
		if (pages >= MAX_PAGES || objs + 2 >= MAX_OBJ) { full = true; return false; }
		int const page = ++objs, content = ++objs; page_obj[pages++] = page;
		begin(page); put("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 "); real(w); byte(' '); real(h);
		put("] /Resources << /Font << /F0 3 0 R /F1 8 0 R >> >> /Contents "); num(content); put(" 0 R >>"); end();
		begin(content); stream_begin(""); return true;
	}
	void page_end() { stream_end(); end(); }

	/* text with its baseline at (x, y), y from the top of the page */
	void text(int fo, float px, float x, float y, Rgba col, char const *t, size_t l)
	{
		put("BT "); real(col.r/255); byte(' '); real(col.g/255); byte(' '); real(col.b/255); put(" rg /F"); num(fo); byte(' '); real(px);
		put(" Tf "); real(x); byte(' '); real(h - y); put(" Td [<");
		int prev = 0; char const *e = t + l; float const em = 1000.0f*stbtt_ScaleForMappingEmToPixels(font[fo]->info, 1);
		while (t < e) {
			int const cp = Scene::utf8_next(t); int const g = stbtt_FindGlyphIndex(font[fo]->info, cp);
			if (prev) { int const k = stbtt_GetGlyphKernAdvance(font[fo]->info, prev, g); if (k) { put("> "); real(-float(k)*em); put(" <"); } }
			font[fo]->used[g >> 3] = uint8_t(font[fo]->used[g >> 3] | 1 << (g & 7)); hex4(unsigned(g)); prev = g;
		}
		put(">] TJ ET\n");
	}

	/* ---- fonts ---- */
	static unsigned u16(uint8_t const *p) { return unsigned(p[0] << 8 | p[1]); }
	static unsigned u32(uint8_t const *p) { return unsigned(p[0]) << 24 | unsigned(p[1]) << 16 | unsigned(p[2]) << 8 | p[3]; }
	static bool tag(uint8_t const *p, char const *t) { return p[0] == uint8_t(t[0]) && p[1] == uint8_t(t[1]) && p[2] == uint8_t(t[2]) && p[3] == uint8_t(t[3]); }
	static uint8_t const *table(uint8_t const *d, char const *t, unsigned &l)
	{ for (unsigned i = 0; i < u16(d + 4); i++) { uint8_t const *r = d + 12 + 16*i; if (tag(r, t)) { l = u32(r + 12); return d + u32(r + 8); } } l = 0; return nullptr; }
	bool is_used(Font const &f, unsigned g) const { return g < 65536 && (f.used[g >> 3] >> (g & 7) & 1); }
	void w16(size_t at, unsigned v) { if (at + 1 < cap) { b[at] = uint8_t(v >> 8); b[at + 1] = uint8_t(v); } }
	void w32(size_t at, unsigned v) { w16(at, v >> 16); w16(at + 2, v & 0xffff); }

	/* TrueType file that contains the outlines of the used glyphs only (glyph numbers unchanged) */
	void subset(Font &f)
	{
		uint8_t const *d = f.data; unsigned hl, ml, ll, gl;
		uint8_t const *head = table(d, "head", hl), *maxp = table(d, "maxp", ml), *loca = table(d, "loca", ll), *glyf = table(d, "glyf", gl);
		if (!head || !maxp || !loca || !glyf) { full = true; return; }
		unsigned const N = u16(maxp + 4); bool const lng = u16(head + 50) != 0;
		auto at = [&] (unsigned g) { return lng ? u32(loca + 4*g) : 2*u16(loca + 2*g); };
		/* parts of composite glyphs */
		for (bool more = true; more; ) {
			more = false;
			for (unsigned g = 0; g < N; g++) {
				if (!is_used(f, g) || at(g + 1) <= at(g)) continue;
				uint8_t const *p = glyf + at(g); if (!(p[0] & 0x80)) continue;
				p += 10;
				for (;;) {
					unsigned const fl = u16(p), part = u16(p + 2); p += 4;
					if (!is_used(f, part)) { f.used[part >> 3] = uint8_t(f.used[part >> 3] | 1 << (part & 7)); more = true; }
					p += fl & 1 ? 4 : 2; if (fl & 8) p += 2; else if (fl & 0x40) p += 4; else if (fl & 0x80) p += 8;
					if (!(fl & 0x20)) break;
				}
			}
		}
		static char const *const names[] = { "cvt ", "fpgm", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep" };
		struct T { char const *n; uint8_t const *p; unsigned l; } t[9]; int k = 0;
		for (char const *nm : names) { unsigned l; uint8_t const *p = table(d, nm, l); if (p) t[k++] = { nm, p, l }; }
		size_t const base = n; for (int i = 0; i < 12 + 16*k; i++) byte(0);
		w32(base, 0x00010000); w16(base + 4, unsigned(k)); int e = 0; while ((2 << e) <= k) e++; w16(base + 6, unsigned(16 << e)); w16(base + 8, unsigned(e)); w16(base + 10, unsigned(16*k - (16 << e)));
		for (int i = 0; i < k; i++) {
			while ((n - base) & 3) byte(0);
			size_t const st = n;
			if (same(t[i].n, "glyf")) { for (unsigned g = 0; g < N; g++) if (is_used(f, g)) { for (unsigned q = at(g); q < at(g + 1); q++) byte(glyf[q]); while ((n - st) & 3) byte(0); } }
			else if (same(t[i].n, "loca")) {
				unsigned o = 0;
				for (unsigned g = 0; g <= N; g++) { byte(uint8_t(o >> 24)); byte(uint8_t(o >> 16)); byte(uint8_t(o >> 8)); byte(uint8_t(o)); if (g < N && is_used(f, g)) o += (at(g + 1) - at(g) + 3) & ~3u; }
			}
			else for (unsigned q = 0; q < t[i].l; q++) byte(t[i].p[q]);
			if (same(t[i].n, "head")) { w16(st + 50, 1); w32(st + 8, 0); }     /* long offsets */
			unsigned const l = unsigned(n - st); while ((n - base) & 3) byte(0);
			unsigned sum = 0; for (size_t q = st; q + 3 < n && !full; q += 4) sum += u32(b + q);
			size_t const r = base + 12 + size_t(16*i); for (int q = 0; q < 4; q++) if (r + size_t(q) < cap) b[r + size_t(q)] = uint8_t(t[i].n[q]);
			w32(r + 4, sum); w32(r + 8, unsigned(st - base)); w32(r + 12, l);
		}
	}

	void fonts()
	{
		static char const *const names[2] = { "HRMOSA+Inter-Regular", "HRMOSB+Inter-SemiBold" };
		for (int i = 0; i < 2; i++) {
			Font &f = *font[i]; int const o = f.obj; unsigned l; uint8_t const *head = table(f.data, "head", l), *maxp = table(f.data, "maxp", l);
			unsigned const upm = u16(head + 18), N = u16(maxp + 4); auto fu = [&] (int v) { return long(v)*1000/long(upm); };
			auto s16 = [&] (uint8_t const *p) { return int(int16_t(u16(p))); };
			int asc, desc, gap; stbtt_GetFontVMetrics(f.info, &asc, &desc, &gap);
			begin(o + 3); size_t const l1 = n + 12; stream_begin("/Length1 0000000000 "); subset(f);
			{ size_t v = n - stream_start; for (int q = 9; q >= 0; q--) { if (l1 + size_t(q) < cap) b[l1 + size_t(q)] = uint8_t('0' + v % 10); v /= 10; } }
			stream_end(); end();
			begin(o); put("<< /Type /Font /Subtype /Type0 /BaseFont /"); put(names[i]); put(" /Encoding /Identity-H /DescendantFonts ["); num(o + 1); put(" 0 R] /ToUnicode "); num(o + 4); put(" 0 R >>"); end();
			begin(o + 1); put("<< /Type /Font /Subtype /CIDFontType2 /BaseFont /"); put(names[i]); put(" /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /CIDToGIDMap /Identity /FontDescriptor "); num(o + 2); put(" 0 R /DW 0 /W [");
			for (unsigned g = 0; g < N; g++) if (is_used(f, g)) { int a, b_; stbtt_GetGlyphHMetrics(f.info, int(g), &a, &b_); num(long(g)); put(" ["); num(fu(a)); put("] "); }
			put("] >>"); end();
			begin(o + 2); put("<< /Type /FontDescriptor /FontName /"); put(names[i]); put(" /Flags 32 /FontBBox [");
			for (int q = 0; q < 4; q++) { num(fu(s16(head + 36 + 2*q))); byte(' '); }
			put("] /ItalicAngle 0 /Ascent "); num(fu(asc)); put(" /Descent "); num(fu(desc)); put(" /CapHeight 727 /StemV "); num(i ? 120 : 80); put(" /FontFile2 "); num(o + 3); put(" 0 R >>"); end();
			/* which letter each glyph is */
			begin(o + 4); stream_begin(""); put("/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapName /HermOS def /CMapType 2 def\n1 begincodespacerange <0000> <FFFF> endcodespacerange\n");
			int open = 0; size_t count_at = 0;
			auto close = [&] { if (open) { if (count_at + 2 < cap) { b[count_at] = uint8_t('0' + open/100); b[count_at + 1] = uint8_t('0' + open/10%10); b[count_at + 2] = uint8_t('0' + open%10); } put("endbfchar\n"); open = 0; } };
			for (unsigned g = 1; g < N; g++) mapped(g, false);
			for (int cp = 32; cp < 0x10000; cp++) {
				if (cp >= 0xd800 && cp < 0xe000) continue;
				unsigned const g = unsigned(stbtt_FindGlyphIndex(f.info, cp)); if (!g || !is_used(f, g) || mapped(g, true)) continue;
				if (!open) { count_at = n; put("000 beginbfchar\n"); }
				byte('<'); hex4(g); put("> <"); hex4(unsigned(cp)); put(">\n"); if (++open == 100) close();
			}
			close(); put("endcmap CMapName currentdict /CMap defineresource pop end end"); stream_end(); end();
		}
	}
	uint8_t _map[GLYPHS] { };
	bool mapped(unsigned g, bool set) { bool const m = _map[g >> 3] >> (g & 7) & 1; if (set) _map[g >> 3] = uint8_t(_map[g >> 3] | 1 << (g & 7)); else _map[g >> 3] = uint8_t(_map[g >> 3] & ~(1 << (g & 7))); return m; }

	/* text string as UTF-16 */
	void utf16(char const *t) { put("<FEFF"); while (*t) { int const c = Scene::utf8_next(t); if (c < 0x10000) hex4(unsigned(c)); else { hex4(0xd800 + (unsigned(c - 0x10000) >> 10)); hex4(0xdc00 + (unsigned(c - 0x10000) & 1023)); } } byte('>'); }

	bool finish(char const *title, Time const &t)
	{
		fonts();
		begin(1); put("<< /Type /Catalog /Pages 2 0 R >>"); end();
		begin(2); put("<< /Type /Pages /Count "); num(pages); put(" /Kids ["); for (int i = 0; i < pages; i++) { num(page_obj[i]); put(" 0 R "); } put("] >>"); end();
		int const info = ++objs; begin(info); put("<< /Producer (HermOS Notes) /Title "); utf16(title);
		if (t.valid) { Str<32> d("(D:"); d.num(t.year, 4).num(t.month, 2).num(t.day, 2).num(t.hour, 2).num(t.minute, 2).num(t.second, 2).chr(')'); put(" /CreationDate "); put(d.s); }
		put(" >>"); end();
		size_t const x = n; put("xref\n0 "); num(objs + 1); put("\n0000000000 65535 f \n");
		for (int i = 0; i < objs; i++) { size_t v = off[i]; char d[11]; for (int k = 9; k >= 0; k--) { d[k] = char('0' + v % 10); v /= 10; } d[10] = 0; put(d); put(" 00000 n \n"); }
		put("trailer\n<< /Size "); num(objs + 1); put(" /Root 1 0 R /Info "); num(info); put(" 0 R >>\nstartxref\n"); num(long(x)); put("\n%%EOF\n");
		return !full;
	}
};

} /* namespace App */
#endif
