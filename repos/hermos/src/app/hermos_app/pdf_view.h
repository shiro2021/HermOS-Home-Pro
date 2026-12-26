/*
 * PDF files in Notes: read, search, copy, mark, write on them, and save the result
 *
 * The file itself is opened by a Cell of its own (hermos_pdf). Everything that comes back from there is
 * checked before use: it may be the work of a hostile file.
 */
#ifndef _HERMOS_APP__PDF_VIEW_H_
#define _HERMOS_APP__PDF_VIEW_H_
#include "kit.h"

namespace App {

struct Pdf_view
{
	using u32 = Hermos_pdf::u32;
	enum Mode { READ, MARK, WRITE, PEN };
	enum { ID_BACK = 200, ID_PREV, ID_NEXT, ID_MINUS, ID_PLUS, ID_READ, ID_MARK, ID_WRITE, ID_PEN, ID_UNDO, ID_FIND, ID_SAVE, ID_PAGE, ID_PASS, ID_COLOR = 220 };

	Host &host; Fonts &_f; char *_clip; size_t &_clip_n; size_t _clip_cap;

	bool     open = false;
	Str<128> path; Str<96> name;
	u32      pages = 0, page = 0;
	float    _pw = 595, _ph = 842;                        /* of the page shown, in points */
	uint32_t *_px = nullptr; int _iw = 0, _ih = 0; u32 _ipage = ~0u;      /* its picture */
	Hermos_pdf::Char *_ch = nullptr; u32 _chars = 0;
	Hermos_pdf::Link *_li = nullptr; u32 _links = 0;
	Hermos_pdf::Hit  *_hi = nullptr; u32 _hits = 0, _hit = 0; bool _searched = false;
	Hermos_pdf::Mark *_mk = nullptr; u32 _marks = 0; char *_pool = nullptr; u32 _used = 0;

	float _zoom = 1, _want = 0, _x0 = 0, _y0 = 0, _sx = 0, _sy = 0; Rect _area { 0, 0, 1, 1 }; float _s = 1;
	Mode  mode = READ; int _color = 0;
	bool  _down = false, _drawing = false, _typing = false, _finding = false, _to_end = false; int _a = -1, _b = -1;
	Str<128> _query, _pass;
	u32   _id = 0, _wait = 0, _wait_op = 0; uint64_t _since = 0; float _asked = 0;
	bool  _need_pass = false, _broken = false, _changed = false;
	Str<160> say; bool say_warn = false;

	static constexpr u32 COLORS[4] = { 0xffd54a, 0xe0561c, 0x2f6fd6, 0x1c1c20 };

	Pdf_view(Host &h, Fonts &f, char *clip, size_t &clip_n, size_t cap) : host(h), _f(f), _clip(clip), _clip_n(clip_n), _clip_cap(cap) { }

	void _say(char const *t, bool w = false) { say = Str<160>(t); say_warn = w; }

	/* ---- the Cell ---- */
	bool start(char const *file, u32 at = 0)
	{
		if (!host.pdf()) { _say("PDF files cannot be opened here.", true); return false; }
		if (!_px) {
			_px = (uint32_t *)host.alloc(size_t(Hermos_pdf::MAX_PIXELS)*4);
			_ch = (Hermos_pdf::Char *)host.alloc(sizeof(*_ch)*Hermos_pdf::MAX_CHARS); _li = (Hermos_pdf::Link *)host.alloc(sizeof(*_li)*Hermos_pdf::MAX_LINKS);
			_hi = (Hermos_pdf::Hit *)host.alloc(sizeof(*_hi)*Hermos_pdf::MAX_HITS); _mk = (Hermos_pdf::Mark *)host.alloc(sizeof(*_mk)*Hermos_pdf::MAX_MARKS);
			_pool = (char *)host.alloc(Hermos_pdf::POOL_BYTES);
		}
		path = Str<128>(file); char const *n = path.s; for (char const *p = path.s; *p; p++) if (*p == '/') n = p + 1; name = Str<96>(n);
		pages = 0; page = at; _ipage = ~0u; _iw = _ih = 0; _chars = _links = _hits = _hit = _marks = _used = 0; _searched = _need_pass = _broken = _changed = false; _wait = 0; _a = _b = -1; _typing = _drawing = _finding = false; _sx = _sy = 0; _asked = 0; _pass.clear(); open = true;
		if (!host.pdf()->open(path.s)) { _broken = true; _say("This file cannot be read, or it is larger than 24 MB.", true); return true; }
		return true;
	}
	void stop() { if (host.pdf()) host.pdf()->close(); open = false; _wait = 0; }

	void _send(u32 op)
	{
		Hermos_pdf::Request *q = host.pdf() ? host.pdf()->request() : nullptr; if (!q || _broken) return;
		q->magic = Hermos_pdf::REQUEST_MAGIC; q->id = ++_id; q->op = op; q->page = page; q->scale = _want; q->num_marks = 0; q->pool_used = 0;
		for (size_t i = 0; i < sizeof q->query; i++) q->query[i] = i < _query.n ? _query.s[i] : char(0);
		for (size_t i = 0; i < sizeof q->password; i++) q->password[i] = i < _pass.n ? _pass.s[i] : char(0);
		if (op == Hermos_pdf::OP_SAVE) {
			q->num_marks = _marks; q->pool_used = _used;
			for (u32 i = 0; i < _marks; i++) q->marks[i] = _mk[i];
			for (u32 i = 0; i < _used; i++) q->pool()[i] = _pool[i];
		}
		_wait = _id; _wait_op = op; _since = host.ms(); host.pdf()->send();
	}

	/* ask for the page when it is not the one shown, or not in this size */
	void _need() { if (open && !_wait && !_broken && !_need_pass && _want > 0 && (_ipage != page || Scene::fabsf_(_asked - _want) > 0.004f)) { _asked = _want; _send(Hermos_pdf::OP_PAGE); } }

	static bool _sane(float a, float b, float c, float d) { return a > -1e5f && b > -1e5f && c < 1e5f && d < 1e5f && a <= c && b <= d; }

	void answer(Hermos_pdf::Answer const &shared, size_t size)
	{
		using namespace Hermos_pdf;
		if (size < sizeof(Answer)) return;
		Answer const a = shared;             /* the Cell could still change it */
		if (a.magic != ANSWER_MAGIC || !_wait || a.id != _wait) return;
		_wait = 0; size_t left = size - sizeof(Answer); u8 const *d = shared.data();
		if (a.status == ST_PASSWORD) { _need_pass = true; if (_pass.n) _say("That password does not fit.", true); _pass.clear(); _asked = 0; return; }
		if (a.status == ST_NOT_PDF || a.status == ST_TOO_BIG) { _broken = true; _say("This is not a readable PDF file.", true); return; }
		if (a.pages && a.pages <= MAX_PAGES) pages = a.pages;
		if (_wait_op == OP_SAVE) {
			if (a.status != ST_OK || a.num_bytes < 100 || a.num_bytes > left) { _say("NOT SAVED: the PDF could not be written.", true); return; }
			_store((char const *)d, a.num_bytes); return;
		}
		if (_wait_op == OP_FIND) {
			_hits = _hit = 0; _searched = true;
			if (a.num_hits <= MAX_HITS && size_t(a.num_hits)*sizeof(Hit) <= left) for (u32 i = 0; i < a.num_hits; i++) { Hit h; copy(&h, d + i*sizeof(Hit), sizeof h); if (h.page < pages && _sane(h.x0, h.y0, h.x1, h.y1)) _hi[_hits++] = h; }
			for (u32 i = 0; i < _hits; i++) if (_hi[i].page >= page) { _hit = i; break; }
			if (_hits) _show_hit(); else _say("Not found.");
			return;
		}
		if (a.status != ST_OK || !a.w || !a.h || a.w > MAX_SIDE || a.h > MAX_SIDE || size_t(a.w)*a.h > size_t(MAX_PIXELS) || size_t(a.w)*a.h*4 > left || !(a.page_w > 0.5f && a.page_h > 0.5f && a.page_w < 1e5f && a.page_h < 1e5f)) { _iw = _ih = 0; _ipage = page; _chars = _links = 0; _say("This page cannot be shown.", true); return; }
		_iw = int(a.w); _ih = int(a.h); _pw = a.page_w; _ph = a.page_h; if (_ipage != a.page) { _a = _b = -1; } _ipage = a.page < pages ? a.page : page;
		size_t const pic = size_t(a.w)*a.h*4; copy(_px, d, pic); d += pic; left -= pic; _chars = _links = 0;
		if (a.num_chars <= MAX_CHARS && a.num_chars*sizeof(Char) <= left) {
			for (u32 i = 0; i < a.num_chars; i++) { Char c; copy(&c, d + i*sizeof(Char), sizeof c); if (!_sane(c.x0, c.y0, c.x1, c.y1)) c.x0 = c.x1 = c.y0 = c.y1 = 0; if (c.cp < 32 || c.cp > 0x10ffff) c.cp = ' '; _ch[_chars++] = c; }
			d += a.num_chars*sizeof(Char); left -= a.num_chars*sizeof(Char);
			if (a.num_links <= MAX_LINKS && a.num_links*sizeof(Link) <= left) for (u32 i = 0; i < a.num_links; i++) { Link l; copy(&l, d + i*sizeof(Link), sizeof l); if (_sane(l.x0, l.y0, l.x1, l.y1)) _li[_links++] = l; }
		}
	}
	static void copy(void *to, void const *from, size_t n) { __builtin_memcpy(to, from, n); }

	void _store(char const *data, size_t n)
	{
		/* the original stays; "X (edited).pdf" is saved again under its own name */
		static char const tail[] = " (edited).pdf"; size_t const tl = sizeof(tail) - 1; Str<128> to("Documents/");
		size_t stem = name.n; if (stem >= tl && same(name.s + stem - tl, tail)) stem -= tl; else if (stem > 4 && name.s[stem - 4] == '.') stem -= 4;
		if (stem > 90) stem = 90;
		while (stem && utf8_cont(name.s[stem])) stem--;
		to.add(name.s, stem).add(tail);
		if (!same(to.s, path.s)) { Str<128> const base = Str<128>("Documents/").add(name.s, stem); size_t g; char c[1]; for (int i = 2; i < 1000 && host.read(to.s, c, 1, g); i++) to = Str<128>(base.s).add(" ").num(i).add(tail); }
		if (!host.write(to.s, data, n)) { _say("NOT SAVED: the disk refused the file.", true); return; }
		Str<128> pw = _pass; u32 const at = page; float const sx = _sx, sy = _sy;
		start(to.s, at); _pass = pw; _sx = sx; _sy = sy;
		_say((Str<160>("Saved: Home/").add(to.s)).s);
		saved = true;
	}
	bool saved = false;      /* a new file is there, for the list */

	bool tick()
	{
		if (!open || !_wait) return false;
		uint64_t const t = host.ms() - _since, limit = _wait_op == Hermos_pdf::OP_PAGE ? 25000 : 90000;
		if (t < limit) return _spin != int(t/600) && (_spin = int(t/600), t > 500);
		/* the Cell hangs or has crashed: throw it away; marks are kept, so saving can be tried again */
		_wait = 0; _broken = !host.pdf()->open(path.s) || _wait_op == Hermos_pdf::OP_PAGE; if (_broken) host.pdf()->close();
		_say(_wait_op == Hermos_pdf::OP_SAVE ? "NOT SAVED: writing this PDF took too long." : _wait_op == Hermos_pdf::OP_FIND ? "Searching took too long." : "This PDF does not work: its Cell was closed.", true);
		return true;
	}
	int _spin = 0;

	/* ---- pages ---- */
	void go(long p, bool end = false) { if (!pages) return; if (p < 0) p = 0; if (p >= long(pages)) p = long(pages) - 1; if (u32(p) == page) return; _finish_text(); page = u32(p); _sy = 0; _to_end = end; _a = _b = -1; }
	void _show_hit() { if (!_hits) return; Hermos_pdf::Hit const &h = _hi[_hit]; go(long(h.page)); _sy = h.y0*_want/_s - _area.h/3; _clamp(); Str<160> t("Found "); t.num(long(_hit) + 1).add(" of ").num(long(_hits)); _say(t.s); }
	float _shown_h() const { return _ph*_want/_s; }
	float _shown_w() const { return _pw*_want/_s; }
	void _clamp() { float const mx = _shown_w() - _area.w, my = _shown_h() - _area.h; if (_sx > mx) _sx = mx; if (_sx < 0) _sx = 0; if (_sy > my) _sy = my; if (_sy < 0) _sy = 0; }
	void scroll(float d) { float const my = _shown_h() - _area.h; if (d > 0 && _sy >= my - 0.5f && page + 1 < pages) { go(long(page) + 1); return; } if (d < 0 && _sy <= 0.5f && page) { go(long(page) - 1, true); return; } _sy += d; _clamp(); }
	void wheel(int d) { scroll(-float(d)*64); }

	/* screen (units) to page (points) */
	float _px_(float x) const { return (x - _x0)*_s/_want; }
	float _py_(float y) const { return (y - _y0)*_s/_want; }

	int _char_at(float x, float y) const
	{
		float const X = _px_(x), Y = _py_(y); int best = -1; float bd = 1e9f;
		for (u32 i = 0; i < _chars; i++) { Hermos_pdf::Char const &c = _ch[i]; if (c.x1 <= c.x0) continue; float const dy = Y < c.y0 ? c.y0 - Y : Y > c.y1 ? Y - c.y1 : 0, dx = X < c.x0 ? c.x0 - X : X > c.x1 ? X - c.x1 : 0, d = dy*6 + dx; if (d < bd) { bd = d; best = int(i); } }
		return best;
	}

	/* fn(x0, y0, x1, y1) for each line of the selection */
	template <typename FN> void _sel_lines(FN const &fn) const
	{
		if (_a < 0 || _b < 0) return;
		u32 const a = u32(_a < _b ? _a : _b), b = u32(_a < _b ? _b : _a); bool any = false; float x0 = 0, y0 = 0, x1 = 0, y1 = 0; u32 line = 0;
		for (u32 i = a; i <= b && i < _chars; i++) {
			Hermos_pdf::Char const &c = _ch[i]; if (c.x1 <= c.x0) continue;
			if (any && c.line == line) { if (c.x0 < x0) x0 = c.x0; if (c.y0 < y0) y0 = c.y0; if (c.x1 > x1) x1 = c.x1; if (c.y1 > y1) y1 = c.y1; continue; }
			if (any) fn(x0, y0, x1, y1);
			any = true; line = c.line; x0 = c.x0; y0 = c.y0; x1 = c.x1; y1 = c.y1;
		}
		if (any) fn(x0, y0, x1, y1);
	}
	void copy_selection()
	{
		if (_a < 0 || _b < 0) return;
		u32 const a = u32(_a < _b ? _a : _b), b = u32(_a < _b ? _b : _a); size_t n = 0;
		for (u32 i = a; i <= b && i < _chars && n + 6 < _clip_cap; i++) { if (i > a && _ch[i].line != _ch[i - 1].line) _clip[n++] = '\n'; n += utf8_put(_ch[i].cp, _clip + n); }
		_clip_n = n; _say("Copied. You can paste it into a note.");
	}

	/* ---- marks ---- */
	Hermos_pdf::Mark *_add(u32 kind) { if (_marks == Hermos_pdf::MAX_MARKS) { _say("There are too many marks.", true); return nullptr; } Hermos_pdf::Mark &m = _mk[_marks++]; m = { }; m.kind = kind; m.page = page; m.rgb = COLORS[_color]; m.off = _used; _changed = true; return &m; }
	void _undo() { _typing = _drawing = false; if (_marks) { _marks--; _used = _mk[_marks].off; } _changed = _marks > 0; }
	void _finish_text() { if (!_typing) return; _typing = false; if (_marks && !_mk[_marks - 1].len) _undo(); }
	void _fit_text(Hermos_pdf::Mark &m)
	{
		float w = 60; int lines = 1; Str<512> l; for (u32 i = 0; i <= m.len; i++) if (i == m.len || _pool[m.off + i] == '\n') { float const t = Scene::text_width(_f.reg, m.size, l.s); if (t > w) w = t; l.clear(); if (i < m.len) lines++; } else l.chr(_pool[m.off + i]);
		m.x1 = m.x0 + w*1.12f + 12; m.y1 = m.y0 + float(lines)*m.size*1.3f + 6;
	}
	void _put(char const *t, u32 n)
	{
		Hermos_pdf::Mark &m = _mk[_marks - 1]; if (_used + n > Hermos_pdf::POOL_BYTES || m.len + n > 8000) return;
		copy(_pool + _used, t, n); _used += n; m.len += n; _fit_text(m);
	}

	/* ---- input ---- */
	void click(int id, float x, float y)
	{
		if (id != ID_PAGE) _finish_text();
		if (id != ID_FIND) _finding = false;
		switch (id) {
		case ID_PREV: go(long(page) - 1); return;
		case ID_NEXT: go(long(page) + 1); return;
		case ID_MINUS: _zoom = _zoom > 0.45f ? _zoom/1.2f : _zoom; return;
		case ID_PLUS:  _zoom = _zoom < 3.5f ? _zoom*1.2f : _zoom; return;
		case ID_READ: mode = READ; return;
		case ID_MARK: mode = MARK; _color = 0; return;
		case ID_WRITE: mode = WRITE; _color = 3; return;
		case ID_PEN: mode = PEN; _color = 2; return;
		case ID_UNDO: _undo(); return;
		case ID_FIND: _finding = true; return;
		case ID_SAVE: save(); return;
		case ID_COLOR: case ID_COLOR + 1: case ID_COLOR + 2: case ID_COLOR + 3: _color = id - ID_COLOR; return;
		case ID_PAGE: break;
		default: return;
		}
		if (_ipage != page || !_iw) return;
		float const X = _px_(x), Y = _py_(y); bool const was = _typing; _finish_text();
		if (mode == READ) for (u32 i = 0; i < _links; i++) if (X >= _li[i].x0 && X < _li[i].x1 && Y >= _li[i].y0 && Y < _li[i].y1) { if (_li[i].page < pages) go(long(_li[i].page)); else _say("This link leads to the internet. Notes has no network."); return; }
		if (mode == READ || mode == MARK) { _a = _char_at(x, y); _b = -1; _down = true; return; }
		if (X < 0 || Y < 0 || X > _pw || Y > _ph) return;
		if (mode == WRITE && !was) { if (Hermos_pdf::Mark *m = _add(Hermos_pdf::TEXT)) { m->size = 13; m->x0 = X; m->y0 = Y - 9; if (m->y0 < 0) m->y0 = 0; _fit_text(*m); _typing = true; } return; }
		if (mode == PEN) { _used = (_used + 3) & ~3u; if (Hermos_pdf::Mark *m = _add(Hermos_pdf::INK)) { m->size = 2; _drawing = true; _stroke(X, Y); } }
	}
	void _stroke(float X, float Y)
	{
		Hermos_pdf::Mark &m = _mk[_marks - 1]; if (_used + 8 > Hermos_pdf::POOL_BYTES) return;
		float p[2] = { X, Y }; if (m.len) { float o[2]; copy(o, _pool + _used - 8, 8); float const dx = o[0] - X, dy = o[1] - Y; if (dx*dx + dy*dy < 1) return; }
		copy(_pool + _used, p, 8); _used += 8; m.len += 8;
	}
	void drag(float x, float y)
	{
		if (_drawing) { _stroke(_px_(x), _py_(y)); return; }
		if (_down) { int const c = _char_at(x, y); if (c >= 0) _b = c; }
	}
	void release()
	{
		if (_drawing) { _drawing = false; if (_marks && _mk[_marks - 1].len < 16) _undo(); }
		if (_down && mode == MARK && _b >= 0) { _sel_lines([&] (float x0, float y0, float x1, float y1) { if (Hermos_pdf::Mark *m = _add(Hermos_pdf::HIGHLIGHT)) { m->x0 = x0; m->y0 = y0; m->x1 = x1; m->y1 = y1; } }); _a = _b = -1; }
		_down = false;
	}
	void save()
	{
		_finish_text();
		if (!_marks) { _say("Nothing to save yet: mark something, write, or draw first."); return; }
		if (_wait) { _say("One moment, please."); return; }
		_say("Saving..."); _send(Hermos_pdf::OP_SAVE);
	}

	static void _edit(Str<128> &s, Key_event k) { if (k.key == Key::BACKSPACE) { while (s.n && utf8_cont(s.s[s.n - 1])) s.n--; if (s.n) s.n--; s.s[s.n] = 0; } if (k.key == Key::CHAR && !k.ctrl && k.cp >= 32 && s.n < 118) { char b[4]; s.add(b, utf8_put(k.cp, b)); } }

	bool key(Key_event k)          /* false: not used */
	{
		if (_need_pass) { if (k.key == Key::ENTER) { _need_pass = false; return true; } if (k.key == Key::ESC) return false; _edit(_pass, k); return true; }
		if (k.ctrl && k.key == Key::CHAR) switch (k.cp | 32) {
			case 'f': _finding = true; return true;
			case 'c': copy_selection(); return true;
			case 'z': _undo(); return true;
			case 's': save(); return true;
			case 'a': if (_chars) { _a = 0; _b = int(_chars) - 1; } return true;
			default: return true;
		}
		if (_typing) {
			Hermos_pdf::Mark &m = _mk[_marks - 1];
			if (k.key == Key::ESC) { _finish_text(); return true; }
			if (k.key == Key::ENTER) { _put("\n", 1); return true; }
			if (k.key == Key::BACKSPACE) { while (m.len && utf8_cont(_pool[m.off + m.len - 1])) m.len--; if (m.len) m.len--; _used = m.off + m.len; _fit_text(m); return true; }
			if (k.key == Key::CHAR && k.cp >= 32) { char b[4]; unsigned const n = utf8_put(k.cp, b); _put(b, n); return true; }
			return true;
		}
		if (_finding) {
			if (k.key == Key::ESC) { _finding = false; _hits = 0; return true; }
			if (k.key == Key::ENTER) { if (_searched && _hits) { _hit = k.shift ? (_hit + _hits - 1) % _hits : (_hit + 1) % _hits; _show_hit(); } else if (_query.n && !_wait) { _say("Searching..."); _send(Hermos_pdf::OP_FIND); } return true; }
			if (k.key == Key::CHAR || k.key == Key::BACKSPACE) { _edit(_query, k); _searched = false; _hits = 0; return true; }
		}
		switch (k.key) {
		case Key::PGDN: case Key::RIGHT: go(long(page) + 1); return true;
		case Key::PGUP: case Key::LEFT:  go(long(page) - 1); return true;
		case Key::DOWN: scroll(48); return true;
		case Key::UP:   scroll(-48); return true;
		case Key::HOME: go(0); _sy = 0; return true;
		case Key::END:  go(long(pages) - 1); return true;
		case Key::CHAR: if (k.cp == ' ') scroll(_area.h*0.85f); if (k.cp == '+') click(ID_PLUS, 0, 0); if (k.cp == '-') click(ID_MINUS, 0, 0); return true;
		case Key::ESC:  return false;
		default: return true;
		}
	}

	/* ---- screen ---- */
	void draw_page(Ui &u, Rect area)
	{
		_area = area; _s = u.s; u.fill(area, 0, Rgba { 28, 30, 35, 1 });
		float const fit = (area.w - 28)*u.s/_pw; _want = fit*_zoom; float const most = float(Hermos_pdf::MAX_SIDE)/Scene::maxf(_pw, _ph); if (_want > most) _want = most;
		while (_pw*_want*_ph*_want > float(Hermos_pdf::MAX_PIXELS)*0.98f) _want *= 0.98f;
		if (_ipage == page && _to_end) { _sy = 1e9f; _to_end = false; }
		_clamp(); _need();
		float const w = _shown_w(), h = _shown_h(); _x0 = w < area.w ? area.x + (area.w - w)/2 : area.x - _sx; _y0 = area.y + (h < area.h ? 12 : 0) - _sy; if (h >= area.h) _y0 = area.y - _sy;
		if (_broken || _need_pass) return;
		Rect const paper { _x0, _y0, w, h }; _box(u, paper, Rgba { 255, 255, 255, 1 });
		if (_ipage != page || !_iw) { u.textc(u.f.med, area.x + area.w/2, area.y + area.h/2, 15, Rgba { 120, 116, 110, 1 }, _iw || _wait ? "One moment..." : "This page cannot be shown."); return; }
		_blit(u, paper);
		if (_hits) for (u32 i = 0; i < _hits; i++) if (_hi[i].page == page) _tint(u, _hi[i].x0, _hi[i].y0, _hi[i].x1, _hi[i].y1, i == _hit ? 0xff8c28 : 0xffe08a);
		for (u32 i = 0; i < _marks; i++) if (_mk[i].page == page) _draw_mark(u, _mk[i], _typing && i + 1 == _marks);
		_sel_lines([&] (float a, float b, float c, float d) { _tint(u, a, b, c, d, mode == MARK ? COLORS[_color] : 0x9cc4ff); });
	}
	void _box(Ui &u, Rect r, Rgba col) const { float const x0 = Scene::maxf(r.x, _area.x), y0 = Scene::maxf(r.y, _area.y), x1 = Scene::minf(r.x + r.w, _area.x + _area.w), y1 = Scene::minf(r.y + r.h, _area.y + _area.h); if (x1 > x0 && y1 > y0) u.fill({ x0, y0, x1 - x0, y1 - y0 }, 0, col); }

	/* like a felt pen: the paper takes the colour, the letters stay dark */
	void _tint(Ui &u, float X0, float Y0, float X1, float Y1, u32 rgb) const
	{
		Scene::Canvas &c = u.c; auto cl = [] (float v, int lo, int hi) { return v < float(lo) ? lo : v > float(hi) ? hi : int(v); };
		int const ax0 = int(_area.x*_s) < 0 ? 0 : int(_area.x*_s), ay0 = int(_area.y*_s) < 0 ? 0 : int(_area.y*_s), ax1 = int((_area.x + _area.w)*_s) > c.w ? c.w : int((_area.x + _area.w)*_s), ay1 = int((_area.y + _area.h)*_s) > c.h ? c.h : int((_area.y + _area.h)*_s);
		int const x0 = cl(_x0*_s + X0*_want, ax0, ax1), x1 = cl(_x0*_s + X1*_want + 1, ax0, ax1), y0 = cl(_y0*_s + Y0*_want, ay0, ay1), y1 = cl(_y0*_s + Y1*_want + 1, ay0, ay1);
		for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { uint32_t &p = c.px[y*c.w + x]; uint32_t const r = (p >> 16 & 255)*(rgb >> 16 & 255)/255, g = (p >> 8 & 255)*(rgb >> 8 & 255)/255, b = (p & 255)*(rgb & 255)/255; p = r << 16 | g << 8 | b; }
	}
	void _blit(Ui &u, Rect r) const
	{
		Scene::Canvas &c = u.c; int const dx = int(r.x*_s + 0.5f), dy = int(r.y*_s + 0.5f), dw = int(r.w*_s + 0.5f), dh = int(r.h*_s + 0.5f); if (dw <= 0 || dh <= 0) return;
		int const x0 = int(_area.x*_s), y0 = int(_area.y*_s), x1 = int((_area.x + _area.w)*_s), y1 = int((_area.y + _area.h)*_s);
		bool const same = dw - _iw <= 1 && _iw - dw <= 1 && dh - _ih <= 1 && _ih - dh <= 1;       /* the right size: pixel by pixel */
		for (int y = dy < y0 ? y0 : dy; y < dy + dh && y < y1 && y < c.h; y++) {
			if (y < 0) continue; int const sy = same ? y - dy : int((long long)(y - dy)*_ih/dh); if (sy < 0 || sy >= _ih) continue; uint32_t const *row = _px + size_t(sy)*size_t(_iw);
			for (int x = dx < x0 ? x0 : dx; x < dx + dw && x < x1 && x < c.w; x++) { if (x < 0) continue; int const sx = same ? x - dx : int((long long)(x - dx)*_iw/dw); if (sx >= 0 && sx < _iw) c.px[y*c.w + x] = row[sx] & 0xffffff; }
		}
	}
	void _draw_mark(Ui &u, Hermos_pdf::Mark const &m, bool cursor) const
	{
		float const k = _want/_s; Rgba const col { float(m.rgb >> 16 & 255), float(m.rgb >> 8 & 255), float(m.rgb & 255), 1 };
		if (m.kind == Hermos_pdf::HIGHLIGHT) { _tint(u, m.x0, m.y0, m.x1, m.y1, m.rgb); return; }
		if (m.kind == Hermos_pdf::INK) {
			float a[2], b[2]; for (u32 i = 8; i + 8 <= m.len; i += 8) { copy(a, _pool + m.off + i - 8, 8); copy(b, _pool + m.off + i, 8); float const ya = _y0 + a[1]*k, yb = _y0 + b[1]*k; if (Scene::minf(ya, yb) < _area.y - 4 || Scene::maxf(ya, yb) > _area.y + _area.h + 4) continue; u.line(_x0 + a[0]*k, ya, _x0 + b[0]*k, yb, m.size*k, col); }
			return;
		}
		float const x = _x0 + m.x0*k, y = _y0 + m.y0*k, px = m.size*k; if (y > _area.y + _area.h || y + (m.y1 - m.y0)*k < _area.y) return;
		if (cursor) u.stroke({ x - 3, y - 1, (m.x1 - m.x0)*k + 6, (m.y1 - m.y0)*k + 2 }, 3, 1, Rgba { 255, 140, 40, 0.8f });
		Str<512> l; float ly = y + 1; for (u32 i = 0; i <= m.len; i++) if (i == m.len || _pool[m.off + i] == '\n') { u.text(u.f.reg, x + 2, ly, px, col, l.s); if (i == m.len && cursor) { float const cx = x + 2 + u.width(u.f.reg, px, l.s); u.line(cx, ly, cx, ly + px*1.2f, 1.6f, Col::accent); } ly += px*1.3f; l.clear(); } else l.chr(_pool[m.off + i]);
	}

	/* two rows of controls, 'b' is where they may be */
	void draw_bar(Ui &u, Rect b)
	{
		float x = b.x; float const h = 34; auto put = [&] (int id, float w, char const *t, Ui::Look l = Ui::PLAIN) { u.button(id, { x, b.y, w, h }, t, l, 13.5f); x += w + 6; };
		put(ID_BACK, 64, "Close"); put(ID_PREV, 34, "\xe2\x80\xb9"); Str<32> p; if (pages) p.num(long(page) + 1).add(" / ").num(long(pages)); u.textc(u.f.med, x + 34, b.y + 9, 13.5f, Col::text, p.s); x += 74; put(ID_NEXT, 34, "\xe2\x80\xba");
		x += 6; put(ID_MINUS, 34, "\xe2\x88\x92"); put(ID_PLUS, 34, "+"); x += 6;
		float const sw = b.x + b.w - x - 92; if (sw > 70) { Rect const f { x, b.y, sw > 260 ? 260 : sw, h }; u.fill(f, 9, Rgba { 18, 20, 24, 1 }); u.stroke(f, 9, 1.2f, _finding ? Col::accent : Col::line); if (_query.n) u.textcut(u.f.reg, f.x + 10, f.y + 8, 14, Col::text, _query.s, f.w - 20); else u.text(u.f.reg, f.x + 10, f.y + 8, 14, Col::dim, "Search"); if (_finding) { float const cx = f.x + 11 + Scene::minf(u.width(u.f.reg, 14, _query.s), f.w - 20); u.line(cx, f.y + 7, cx, f.y + 27, 1.6f, Col::accent); } u.hit(ID_FIND, f); }
		u.button(ID_SAVE, { b.x + b.w - 84, b.y, 84, h }, "Save", _marks ? Ui::PRIMARY : Ui::PLAIN, 14);
		x = b.x; float const y = b.y + h + 8; auto tool = [&] (int id, float w, char const *t, bool on) { u.button(id, { x, y, w, h }, t, on ? Ui::SELECTED : Ui::PLAIN, 13.5f); x += w + 6; };
		tool(ID_READ, 64, "Read", mode == READ); tool(ID_MARK, 84, "Highlight", mode == MARK); tool(ID_WRITE, 64, "Write", mode == WRITE); tool(ID_PEN, 56, "Pen", mode == PEN); tool(ID_UNDO, 62, "Undo", false); x += 8;
		if (mode != READ) for (int i = 0; i < 4; i++) { Rect const r { x, y + 5, 24, 24 }; u.fill(r, 12, Rgba { float(COLORS[i] >> 16 & 255), float(COLORS[i] >> 8 & 255), float(COLORS[i] & 255), 1 }); u.stroke(r, 12, i == _color ? 2.4f : 1, i == _color ? Col::accent : Rgba { 120, 116, 110, 1 }); u.hit(ID_COLOR + i, r); x += 32; }
	}
	void draw_notice(Ui &u) const
	{
		float const cx = _area.x + _area.w/2, cy = _area.y + _area.h/2;
		if (_broken) { u.textc(u.f.med, cx, cy - 10, 16, Col::warn, say.n ? say.s : "This file cannot be opened."); return; }
		if (!_need_pass) return;
		u.textc(u.f.med, cx, cy - 60, 16, Col::text, "This PDF is protected. Type its password and press Enter.");
		Rect const f { cx - 140, cy - 22, 280, 38 }; u.fill(f, 9, Rgba { 18, 20, 24, 1 }); u.stroke(f, 9, 1.3f, Col::accent); Str<160> dots; for (size_t i = 0; i < _pass.n; i++) if (!utf8_cont(_pass.s[i]) && dots.n < 90) dots.add("\xe2\x80\xa2"); u.text(u.f.reg, f.x + 12, f.y + 9, 16, Col::text, dots.s);
	}
};

} /* namespace App */
#endif
