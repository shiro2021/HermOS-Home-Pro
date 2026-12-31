/*
 * Subtitles for Lyra: the .srt file beside a film. UTF-8, or the old Windows alphabet of Bulgarian and
 * Russian (1251) and of the West (1252): which one it is, the text itself tells.
 */
#ifndef _HERMOS_APP__SUBTITLES_H_
#define _HERMOS_APP__SUBTITLES_H_
#include "kit.h"

namespace App {

struct Subtitles
{
	enum { MAX = 4000, FILE_MAX = 600*1024, LINES = 3 };
	struct Item { long from, to; char const *text; unsigned len; };
	Item *item = nullptr; char *_buf = nullptr, *_out = nullptr; int count = 0; Str<16> lang;

	static unsigned _cp(unsigned char c, bool cyr)
	{
		if (c < 0x80) return c;
		if (cyr) {
			if (c >= 0xc0) return 0x410 + (c - 0xc0);
			if (c == 0xa8) return 0x401;
			if (c == 0xb8) return 0x451;
			if (c == 0xb2) return 0x406;
			if (c == 0xb3) return 0x456;
			if (c == 0xaf) return 0x407;
			if (c == 0xbf) return 0x457;
			if (c == 0xaa) return 0x404;
			if (c == 0xba) return 0x454;
			if (c == 0xb9) return 0x2116;
		} else if (c >= 0xa0) return c;
		switch (c) { case 0x84: return 0x201e; case 0x85: return 0x2026; case 0x91: return 0x2018; case 0x92: return 0x2019; case 0x93: return 0x201c; case 0x94: return 0x201d; case 0x96: return 0x2013; case 0x97: return 0x2014;
			case 0x80: return 0x20ac; case 0x8a: return 0x160; case 0x9a: return 0x161; case 0x8e: return 0x17d; case 0x9e: return 0x17e; case 0xab: return 0xab; case 0xbb: return 0xbb; case 0xa0: return ' '; }
		return '?';
	}
	static bool _utf8(char const *s, size_t n)
	{
		for (size_t i = 0; i < n; ) { unsigned char const c = (unsigned char)s[i]; unsigned const k = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : 9;
			if (k == 9) return false;
			for (unsigned j = 1; j <= k; j++) { if (i + j >= n) return true; if (!utf8_cont(s[i + j])) return false; }
			i += k + 1; }
		return true;
	}
	/* "00:01:02,345" */
	static bool _time(char const *&p, char const *e, long &ms)
	{
		long v[4] { }; int k = 0; while (p < e && (*p == ' ' || *p == '\t')) p++;
		for (; k < 4; k++) { if (p >= e || *p < '0' || *p > '9') return false; while (p < e && *p >= '0' && *p <= '9') { if (v[k] < 100000) v[k] = v[k]*10 + (*p - '0'); p++; }
			if (k < 3) { if (p >= e || !(k < 2 ? *p == ':' : *p == ',' || *p == '.')) return false; p++; } }
		ms = ((v[0]*60 + v[1])*60 + v[2])*1000 + v[3]; return true;
	}

	bool load(Host &h, char const *path)
	{
		if (!_buf) { _buf = (char *)h.alloc(FILE_MAX); _out = (char *)h.alloc(FILE_MAX*3); item = (Item *)h.alloc(sizeof(Item)*MAX); }
		count = 0; size_t n = 0; if (!_buf || !_out || !item || !h.read(path, _buf, FILE_MAX, n) || n < 8) return false;
		char const *s = _buf; if (n > 3 && s[0] == '\xef' && s[1] == '\xbb' && s[2] == '\xbf') { s += 3; n -= 3; }
		bool const utf = _utf8(s, n);
		/* letters of 1251 stand in rows of capitals and small letters; in 1252 an accent stands alone between plain letters */
		size_t pairs = 0, alone = 0; if (!utf) for (size_t i = 1; i + 1 < n; i++) if ((unsigned char)s[i] >= 0xc0) { if ((unsigned char)s[i - 1] >= 0xc0 || (unsigned char)s[i + 1] >= 0xc0) pairs++; else alone++; }
		size_t o = 0; bool tag = false;
		for (size_t i = 0; i < n; i++) {
			char const c = s[i]; if (c == '\r' || c == 0) continue;
			if (c == '<' && i + 1 < n && (s[i + 1] == '/' || (s[i + 1] | 32) == 'i' || (s[i + 1] | 32) == 'b' || (s[i + 1] | 32) == 'u' || (s[i + 1] | 32) == 'f')) { tag = true; continue; }
			if (c == '{' && i + 1 < n && s[i + 1] == '\\') { tag = true; continue; }
			if (tag) { if (c == '>' || c == '}' || c == '\n') tag = false; if (c != '\n') continue; }
			if (utf || (unsigned char)c < 0x80) _out[o++] = c; else o += utf8_put(_cp((unsigned char)c, pairs > alone), _out + o);
		}
		char const *p = _out, *e = _out + o;
		while (p < e && count < MAX) {
			char const *l = p; while (l < e && *l != '\n') l++;
			char const *q = p; long a, b;
			if (_time(q, l, a)) { while (q < l && (*q == ' ' || *q == '-' || *q == '>')) q++;
				if (_time(q, l, b) && b > a) { char const *t = l < e ? l + 1 : e, *z = t; while (z < e && !(*z == '\n' && (z + 1 >= e || z[1] == '\n'))) z++; if (z > t) item[count++] = { a, b, t, unsigned(z - t) }; l = z; } }
			p = l < e ? l + 1 : e;
		}
		/* players sort them: some files are not in order */
		for (int i = 1; i < count; i++) for (int j = i; j > 0 && item[j].from < item[j - 1].from; j--) { Item const t = item[j]; item[j] = item[j - 1]; item[j - 1] = t; }
		return count > 0;
	}

	Item const *at(long ms) const
	{
		int lo = 0, hi = count; while (lo < hi) { int const m = (lo + hi)/2; if (item[m].from <= ms) lo = m + 1; else hi = m; }
		for (int i = lo - 1; i >= 0 && i > lo - 6; i--) if (item[i].to > ms) return &item[i];
		return nullptr;
	}

	void draw(Ui &u, Rect r, long ms) const
	{
		Item const *t = at(ms); if (!t) return;
		Str<256> line[LINES]; int n = 0; float const px = Scene::clampf(r.h*0.045f, 15, 40);
		auto next = [&] { if (n < LINES - 1) n++; };
		for (unsigned i = 0; i < t->len; ) {      /* words, broken where the picture ends */
			if (t->text[i] == '\n') { next(); i++; continue; }
			unsigned j = i; while (j < t->len && t->text[j] != ' ' && t->text[j] != '\n') j++;
			Str<256> w = line[n]; if (w.n) w.chr(' '); w.add(t->text + i, j - i);
			if (line[n].n && u.width(u.f.semi, px, w.s) > r.w*0.88f) { next(); w.clear(); w.add(t->text + i, j - i); }
			line[n] = w; i = j; while (i < t->len && t->text[i] == ' ') i++;
		}
		int const k = line[n].n ? n + 1 : n; float y = r.y + r.h - 18 - float(k)*px*1.3f, cx = r.x + r.w/2; float const d = px*0.06f + 0.6f;
		for (int i = 0; i < k; i++, y += px*1.3f) {
			for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) if (a || b) u.textc(u.f.semi, cx + float(a)*d, y + float(b)*d, px, Rgba { 0, 0, 0, 0.85f }, line[i].s);
			u.textc(u.f.semi, cx, y, px, Rgba { 252, 250, 244, 1 }, line[i].s);
		}
	}
};

} /* namespace App */
#endif
