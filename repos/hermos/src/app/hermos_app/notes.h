/* Notes: plain text files with automatic saving, and pages for other people as PDF */
#ifndef _HERMOS_APP__NOTES_H_
#define _HERMOS_APP__NOTES_H_
#include "kit.h"
#include "clock.h"
#include "pdf_write.h"
#include "pdf_view.h"

namespace App {

struct Notes : Program
{
	enum { CAP = 512*1024, MAX_NOTES = 400, MAX_LINES = 20000, UNDO = 256*1024, MAX_OPS = 4000 };

	Fonts &_f;
	struct Item { Name file; Str<80> title; };
	Item *_item; int _items = 0, _cur = -1, _list_top = 0;

	char *_t; size_t _n = 0;                      /* text of the open note, UTF-8 */
	size_t _pos = 0, _mark = 0;                   /* cursor and the other end of the selection */
	bool _dirty = false, _too_big = false, _failed = false; uint64_t _edited = 0;
	int _ask_delete = 0;
	Str<160> _msg; uint64_t _msg_until = 0; bool _msg_warn = false;

	struct Line { unsigned a, b; };               /* text [a, b), without the line end */
	Line *_ln; int _lines = 0; float _wrap = 0; bool _laid = false;
	float _top = 0, _goal = -1;                   /* scroll position; column to keep on up and down */
	float _body_x = 0, _body_y = 0, _body_w = 0, _body_h = 0, _s = 1;

	char *_clip; size_t _clip_n = 0;
	struct Op { unsigned pos, ins, del, at; };    /* undo: remove 'ins' bytes at pos, put back 'del' bytes stored at 'at' */
	Op *_op; int _ops = 0; char *_ub; size_t _ub_n = 0; bool _typing = false;

	Pdf_writer *_pdf = nullptr;

	/* the PDF files of the folders Documents and Downloads, and the open one */
	Pdf_view _view { host, _f, nullptr, _clip_n, CAP };
	bool     _show_pdfs = false; int _leave = 0;
	Name    *_file; int _files = 0, _files_top = 0;
	static constexpr int MAX_FILES = 300;

	Notes(Host &h, Fonts &f) : Program(h), _f(f)
	{
		_item = (Item *)h.alloc(sizeof(Item)*MAX_NOTES); _t = (char *)h.alloc(CAP); _ln = (Line *)h.alloc(sizeof(Line)*MAX_LINES);
		_clip = (char *)h.alloc(CAP); _op = (Op *)h.alloc(sizeof(Op)*MAX_OPS); _ub = (char *)h.alloc(UNDO);
		_view._clip = _clip; _file = (Name *)h.alloc(sizeof(Name)*MAX_FILES);
		Name *nm = (Name *)h.alloc(sizeof(Name)*MAX_NOTES);
		unsigned const k = h.list("Notes", nm, MAX_NOTES);
		for (unsigned i = 0; i < k; i++) {
			size_t const l = nm[i].n; if (l < 5 || !same(nm[i].s + l - 4, ".txt")) continue;
			Item it; it.file = nm[i]; int j = _items++;                      /* newest first: the names are dates */
			while (j > 0 && less(_item[j - 1].file.s, it.file.s)) { _item[j] = _item[j - 1]; j--; }
			_item[j] = it;
		}
		for (int i = 0; i < _items; i++) { size_t g = 0; if (h.read(path(_item[i].file.s).s, _t, 400, g)) { _t[g] = 0; _title(_item[i], _t, g); } }
		if (_items) _open(0); else _new();
	}
	static bool less(char const *a, char const *b) { while (*a && *a == *b) { a++; b++; } return uint8_t(*a) < uint8_t(*b); }
	static Str<128> path(char const *file) { return Str<128>("Notes/").add(file); }
	char const *title() const override { return "Notes"; }

	static void _title(Item &it, char const *t, size_t n)
	{
		it.title.clear(); size_t i = 0; while (i < n && (t[i] == ' ' || t[i] == '\n' || t[i] == '#')) i++;
		while (i < n && t[i] != '\n' && it.title.n < 70) { char const *p = t + i; Scene::utf8_next(p); size_t const l = size_t(p - t) - i; if (i + l > n) break; it.title.add(t + i, l); i += l; }
	}
	void _say(char const *m, bool warn = false) { _msg = Str<160>(m); _msg_warn = warn; _msg_until = host.ms() + 6000; }

	/* ---- files ---- */
	bool _save()
	{
		if (!_dirty || _cur < 0 || _too_big) return true;
		if (!_n && _item[_cur].title.empty()) { _dirty = false; return true; }        /* an untouched new note leaves no file */
		_failed = !host.write(path(_item[_cur].file.s).s, _t, _n);
		if (!_failed) _dirty = false; else _edited = host.ms();
		return !_failed;
	}
	void _open(int i)
	{
		size_t g = 0; _cur = i; _too_big = false;
		if (!host.read(path(_item[i].file.s).s, _t, CAP - 1, g)) { g = 0; _too_big = true; _say("This note cannot be read. It is left as it is.", true); }
		else if (g >= CAP - 1) { g = 0; _too_big = true; _say("This note is too large for Notes. It is left as it is.", true); }
		_n = g; _t[_n] = 0; _reset();
	}
	void _reset() { _pos = _mark = 0; _top = 0; _laid = false; _dirty = false; _ops = 0; _ub_n = 0; _typing = false; _ask_delete = 0; }
	void _new()
	{
		if (!_save()) return;
		if (_items == MAX_NOTES) { _say("There are too many notes.", true); return; }
		Time const t = host.now(); Item it;
		for (int extra = 0; ; extra++) {
			it.file.clear(); it.file.num(t.year, 4).chr('-').num(t.month, 2).chr('-').num(t.day, 2).chr(' ').num(t.hour, 2).chr('-').num(t.minute, 2).chr('-').num(t.second, 2);
			if (extra) it.file.chr(' ').num(extra);
			it.file.add(".txt"); bool taken = false; for (int i = 0; i < _items; i++) if (same(_item[i].file.s, it.file.s)) taken = true;
			if (!taken) break;
		}
		for (int i = _items++; i > 0; i--) _item[i] = _item[i - 1];
		_item[0] = it; _cur = 0; _n = 0; _t[0] = 0; _too_big = false; _reset(); _list_top = 0;
	}
	void _switch(int i) { if (i == _cur || i < 0 || i >= _items) return; if (!_save()) return; _drop_empty(i); _open(i); }
	/* a new note that was never written disappears from the list */
	void _drop_empty(int &keep)
	{
		if (_cur < 0 || _n || !_item[_cur].title.empty()) return;
		size_t g; char c[1]; if (host.read(path(_item[_cur].file.s).s, c, 1, g)) return;
		for (int i = _cur; i + 1 < _items; i++) _item[i] = _item[i + 1];
		_items--; if (keep > _cur) keep--;
	}
	void _delete()
	{
		if (_cur < 0) return;
		size_t g; char c[1];
		if (host.read(path(_item[_cur].file.s).s, c, 1, g) || _n) {
			_dirty = true; if (!_too_big && !_save()) { _say("Not deleted: the disk refused it.", true); return; }
			if (!host.rename(path(_item[_cur].file.s).s, (Str<128>("Trash/").add(_item[_cur].file.s)).s)) { _say("Not deleted: the disk refused it.", true); return; }
		}
		for (int i = _cur; i + 1 < _items; i++) _item[i] = _item[i + 1];
		_items--; int const next = _cur < _items ? _cur : _items - 1; _dirty = false; _cur = -1;
		if (_items) _open(next); else _new();
		_say("Moved to Home/Trash.");
	}

	/* ---- PDF files ---- */
	void _list_pdfs()
	{
		static char const *const dirs[] = { "Documents", "Downloads" }; Name *nm = (Name *)_pdf_names; if (!nm) nm = (Name *)(_pdf_names = host.alloc(sizeof(Name)*MAX_FILES)); _files = 0;
		for (char const *d : dirs) {
			unsigned const k = host.list(d, nm, unsigned(MAX_FILES - _files));
			for (unsigned i = 0; i < k && _files < MAX_FILES; i++) {
				size_t const l = nm[i].n; if (l < 5 || nm[i].s[l - 4] != '.' || (nm[i].s[l - 3] | 32) != 'p' || (nm[i].s[l - 2] | 32) != 'd' || (nm[i].s[l - 1] | 32) != 'f') continue;
				Name p(d); p.chr('/'); if (p.n + l + 1 >= sizeof p.s) continue;
				p.add(nm[i].s); int j = _files++; while (j > 0 && less(p.s, _file[j - 1].s)) { _file[j] = _file[j - 1]; j--; } _file[j] = p;
			}
		}
	}
	void *_pdf_names = nullptr;
	void _open_pdf(char const *p) { _save(); _leave = 0; _msg.clear(); _view.say.clear(); if (_view.start(p)) { _show_pdfs = true; _view.mode = Pdf_view::READ; _view._zoom = 1; } _told(); }
	void open_file(char const *p) override
	{
		_list_pdfs();
		for (int i = 0; i < _files; i++) if (same(_file[i].s, p)) { if (!_view.open || _close_pdf()) _open_pdf(p); return; }
		_say("Notes cannot find this file.", true);
	}
	/* the view's messages appear in the same place as those of the notes */
	void _told() { if (_view.say.n) { _say(_view.say.s, _view.say_warn); _view.say.clear(); } if (_view.saved) { _view.saved = false; _list_pdfs(); } }
	bool _close_pdf() { if (_view._marks && !_leave) { _leave = 1; _say("Your marks are not saved. Press Close once more to drop them.", true); return false; } _leave = 0; _view.stop(); return true; }

	/* ---- editing ---- */
	size_t _sa() const { return _pos < _mark ? _pos : _mark; }
	size_t _sb() const { return _pos < _mark ? _mark : _pos; }
	void _changed() { _dirty = true; _laid = false; _edited = host.ms(); _goal = -1; _ask_delete = 0; if (_cur >= 0) _title(_item[_cur], _t, _n); }

	void _replace(size_t a, size_t b, char const *ins, size_t l, bool undo = true)
	{
		if (_too_big) return;
		if (_n - (b - a) + l + 1 >= CAP) { _say("The note is full.", true); return; }
		if (undo) {
			bool const join = _typing && _ops && b == a && l && _op[_ops - 1].del == 0 && _op[_ops - 1].pos + _op[_ops - 1].ins == a && ins[0] != ' ' && ins[0] != '\n';
			if (join) _op[_ops - 1].ins += unsigned(l);
			else {
				if (_ops == MAX_OPS || _ub_n + (b - a) > UNDO) { _ops = 0; _ub_n = 0; }
				if (b - a <= UNDO) { _op[_ops++] = { unsigned(a), unsigned(l), unsigned(b - a), unsigned(_ub_n) }; for (size_t i = a; i < b; i++) _ub[_ub_n++] = _t[i]; }
			}
			_typing = l && b == a;
		}
		size_t const rest = _n - b;
		if (l > b - a) { size_t const d = l - (b - a); for (size_t i = rest; i-- > 0; ) _t[b + d + i] = _t[b + i]; }
		else           { size_t const d = (b - a) - l; if (d) for (size_t i = 0; i < rest; i++) _t[b - d + i] = _t[b + i]; }
		for (size_t i = 0; i < l; i++) _t[a + i] = ins[i];
		_n = _n - (b - a) + l; _t[_n] = 0; _pos = _mark = a + l; _changed();
	}
	void _undo()
	{
		_typing = false; if (!_ops) { _say("Nothing to undo."); return; }
		Op const o = _op[--_ops]; _replace(o.pos, o.pos + o.ins, _ub + o.at, o.del, false); _ub_n = o.at;
	}
	size_t _prev(size_t p) const { if (p) do p--; while (p && utf8_cont(_t[p])); return p; }
	size_t _next(size_t p) const { if (p < _n) do p++; while (p < _n && utf8_cont(_t[p])); return p; }
	size_t _word(size_t p, int dir) const
	{
		auto sp = [&] (size_t i) { return _t[i] == ' ' || _t[i] == '\n' || _t[i] == '\t'; };
		if (dir < 0) { while (p && sp(p - 1)) p--; while (p && !sp(p - 1)) p--; }
		else { while (p < _n && !sp(p)) p++; while (p < _n && sp(p)) p++; }
		return p;
	}

	/* ---- layout, for the screen and for the page ---- */
	static float size_of(int line_kind, bool page) { return line_kind == 1 ? (page ? 22.0f : 25.0f) : line_kind == 2 ? (page ? 15.0f : 18.5f) : (page ? 11.0f : 16.0f); }
	/* first line = title, '# ' = heading, '- ' = list */
	int _kind(size_t a) const { if (a == 0) return 1; return _t[a] == '#' && _t[a + 1] == ' ' ? 2 : _t[a] == '-' && _t[a + 1] == ' ' ? 3 : 0; }
	size_t _para(size_t p) const { while (p && _t[p - 1] != '\n') p--; return p; }

	/* advance of a letter; Latin and Cyrillic from a table, as the whole note is measured after each key */
	mutable float _aw[2][0x530] { };
	float _adv(Scene::Font &fo, int cp, float px) const
	{
		auto em = [&] { int a, l; stbtt_GetCodepointHMetrics(&fo.info, cp, &a, &l); return float(a)*stbtt_ScaleForMappingEmToPixels(&fo.info, 1); };
		if (cp >= 0x530) return em()*px;
		float &v = _aw[&fo == &_f.semi][cp]; if (v == 0) v = em() + 1e-6f; return v*px;
	}

	/* break [a, end of paragraph) into lines of at most 'w', calling fn(from, to) */
	template <typename FN> void _break(size_t a, float w, bool page, FN const &fn) const
	{
		int const k = _kind(a); Scene::Font &fo = k == 1 || k == 2 ? _f.semi : _f.reg; float const px = size_of(k, page);
		size_t start = a, space = 0, p = a; float x = 0, x_space = 0; bool have = false;
		while (p < _n && _t[p] != '\n') {
			char const *q = _t + p; int const cp = Scene::utf8_next(q); float const adv = cp == '\t' ? px*2 : _adv(fo, cp, px);
			if (x + adv > w && p > start && cp != ' ') {
				if (have) { fn(start, space); start = space; x -= x_space; } else { fn(start, p); start = p; x = 0; }
				have = false;
			}
			x += adv; p = size_t(q - _t);
			if (cp == ' ') { space = p; x_space = x; have = true; }
		}
		fn(start, p);
	}
	void _lay()
	{
		if (_laid) return;
		_lines = 0; size_t a = 0;
		for (;;) {
			_break(a, _wrap, false, [&] (size_t f, size_t t) { if (_lines < MAX_LINES) _ln[_lines++] = { unsigned(f), unsigned(t) }; });
			size_t e = a; while (e < _n && _t[e] != '\n') e++;
			if (e >= _n) break;
			a = e + 1;
		}
		_laid = true;
	}
	float _lh(int i) const { int const k = _kind(_para(_ln[i].a)); return size_of(k, false)*1.5f; }
	float _y(int i) const { float y = 0; for (int j = 0; j < i; j++) y += _lh(j); return y; }
	int _line_of(size_t p) const { int r = 0; for (int i = 0; i < _lines; i++) if (_ln[i].a <= p) r = i; else break; return r; }
	float _x(int i, size_t p) const
	{
		int const k = _kind(_para(_ln[i].a)); Scene::Font &fo = k == 1 || k == 2 ? _f.semi : _f.reg; float const px = size_of(k, false);
		float x = 0; char const *q = _t + _ln[i].a; size_t const e = p < _ln[i].b ? p : _ln[i].b;
		while (size_t(q - _t) < e) { int const cp = Scene::utf8_next(q); x += cp == '\t' ? px*2 : _adv(fo, cp, px); }
		return x;
	}
	size_t _at(int i, float gx) const
	{
		int const k = _kind(_para(_ln[i].a)); Scene::Font &fo = k == 1 || k == 2 ? _f.semi : _f.reg; float const px = size_of(k, false);
		float x = 0; size_t p = _ln[i].a;
		while (p < _ln[i].b) { char const *q = _t + p; int const cp = Scene::utf8_next(q); float const a = cp == '\t' ? px*2 : _adv(fo, cp, px); if (x + a/2 > gx) break; x += a; p = size_t(q - _t); }
		if (p == _ln[i].b && p > _ln[i].a && i + 1 < _lines && _ln[i + 1].a == p) p = _prev(p);      /* a wrapped line ends before its last space */
		return p;
	}
	size_t _point(float x, float y) { _lay(); y = y - _body_y + _top; float t = 0; int i = 0; for (; i + 1 < _lines; i++) { float const h = _lh(i); if (y < t + h) break; t += h; } return _at(i, x - _body_x); }
	void _reveal()
	{
		_lay(); int const i = _line_of(_pos); float const y = _y(i), h = _lh(i);
		if (y < _top) _top = y; if (y + h > _top + _body_h) _top = y + h - _body_h;
	}

	/* ---- PDF ---- */
	Str<128> _pdf_name() const
	{
		Str<128> o("Documents/"); char const *t = _item[_cur].title.s; size_t const st = o.n;
		while (*t && o.n < 90) { char const *q = t; Scene::utf8_next(q); char const c = *t; bool const bad = uint8_t(c) < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|'; if (bad) o.chr('-'); else o.add(t, size_t(q - t)); t = q; }
		while (o.n > st && (o.s[o.n - 1] == ' ' || o.s[o.n - 1] == '.')) o.s[--o.n] = 0;
		if (o.n == st || o.s[st] == '.') { o.s[o.n = st] = 0; o.add("Note"); }
		return o;
	}
	bool make_pdf(uint8_t const *&data, size_t &size)
	{
		float const W = 595.28f, H = 841.89f, M = 62;
		if (!_pdf) { void *m = host.alloc(sizeof(Pdf_writer)); _pdf = new (At { m }) Pdf_writer(host, _f, 6*1024*1024, W, H); } else _pdf->reset(_f);
		Pdf_writer &d = *_pdf; Rgba const ink { 24, 24, 28, 1 }, accent { 190, 84, 14, 1 }, grey { 130, 130, 134, 1 };
		float y = 1e9f; bool ok = true;
		auto foot = [&] { Str<16> s; s.num(d.pages); float const w = Scene::text_width(_f.reg, 9, s.s); d.text(0, 9, W/2 - w/2, H - 32, grey, s.s, s.n); };
		for (size_t a = 0; ; ) {
			int const k = _kind(a); float const px = size_of(k, true), lh = px*1.45f; int const fo = k == 1 || k == 2 ? 1 : 0;
			if (k == 2) y += 6;
			float const ind = k == 3 ? 14 : 0; size_t const skip = k == 2 || k == 3 ? 2 : 0; bool first = true;
			_break(a, W - 2*M - ind, true, [&] (size_t f, size_t t) {
				if (y + lh > H - M) { if (d.pages) { foot(); d.page_end(); } ok = ok && d.page_begin(); y = M; }
				if (!ok) return;
				if (first) { if (k == 3) d.text(0, px, M + 2, y + px, accent, "\xe2\x80\xa2", 3); f += skip; first = false; }
				while (t > f && _t[t - 1] == ' ') t--;
				if (t > f) d.text(fo, px, M + ind, y + px, k == 2 ? accent : ink, _t + f, t - f);
				y += lh;
			});
			if (k == 1) y += 8;
			while (a < _n && _t[a] != '\n') a++;
			if (a >= _n) break;
			a++;
		}
		if (d.pages) { foot(); d.page_end(); }
		ok = ok && d.finish(_item[_cur].title.s, host.now()); data = d.b; size = d.n; return ok;
	}
	void _export()
	{
		if (_cur < 0 || !_n) { _say("Write something first."); return; }
		uint8_t const *b; size_t l;
		if (!make_pdf(b, l)) { _say("The PDF could not be made: the note is too long.", true); return; }
		Str<128> const base = _pdf_name(); Str<128> n;
		for (int i = 1; i < 1000; i++) { n = base; if (i > 1) n.add(" (").num(i).chr(')'); n.add(".pdf"); size_t g; char c[1]; if (!host.read(n.s, c, 1, g)) break; }      /* never over an older one */
		if (host.write(n.s, (char const *)b, l)) { Str<160> m("Saved: Home/"); m.add(n.s); _say(m.s); _list_pdfs(); } else _say("The PDF could not be saved.", true);
	}

	/* ---- screen ---- */
	void draw(Ui &u) override
	{
		float const m = 16, lw = u.w > 660 ? 226 : 0; _s = u.s;
		if (_view.open) {
			float const x = m + (lw ? lw + 14 : 0), W = u.w - x - m;
			Rect const area { x, m + 88, W, u.h - 2*m - 88 - 26 }; _view.draw_page(u, area); u.hit(Pdf_view::ID_PAGE, area);
			u.fill({ 0, 0, u.w, area.y }, 0, Col::bg); u.fill({ 0, area.y + area.h, u.w, u.h - area.y - area.h }, 0, Col::bg); u.fill({ 0, 0, x, u.h }, 0, Col::bg); u.fill({ x + W, 0, m, u.h }, 0, Col::bg);
			u.stroke(area, 2, 1, Col::line); _view.draw_bar(u, { x, m, W, 76 }); _view.draw_notice(u); _told();
		}
		if (lw) {
			Rect const p { m, m, lw, u.h - 2*m }; u.fill(p, 12, Col::panel); u.stroke(p, 12, 1, Col::line);
			u.button(1, { p.x + 10, p.y + 10, lw - 20, 38 }, "+ New note", Ui::PRIMARY);
			u.button(6, { p.x + 10, p.y + 56, (lw - 26)/2, 32 }, "Notes", _show_pdfs ? Ui::PLAIN : Ui::SELECTED, 14); u.button(7, { p.x + 16 + (lw - 26)/2, p.y + 56, (lw - 26)/2, 32 }, "PDF files", _show_pdfs ? Ui::SELECTED : Ui::PLAIN, 14);
			float y = p.y + 98; int const vis = int((p.h - 106)/50);
			if (_show_pdfs) {
				if (_files_top > _files - vis) _files_top = _files - vis;
				if (_files_top < 0) _files_top = 0;
				if (!_files) { u.text(u.f.reg, p.x + 16, y + 4, 13, Col::dim, "No PDF files in"); u.text(u.f.reg, p.x + 16, y + 22, 13, Col::dim, "Documents or Downloads."); }
				for (int i = _files_top; i < _files && i < _files_top + vis; i++, y += 50) {
					Rect const r { p.x + 8, y, lw - 16, 46 }; char const *n = _file[i].s; while (*n && *n != '/') n++;
					if (_view.open && same(_file[i].s, _view.path.s)) { u.fill(r, 8, Rgba { 60, 36, 20, 1 }); u.stroke(r, 8, 1.2f, Col::accent); } else if (r.in(u.mx, u.my)) u.fill(r, 8, Col::raised);
					u.textcut(u.f.med, r.x + 10, r.y + 6, 14, Col::text, *n ? n + 1 : n, r.w - 20); u.text(u.f.reg, r.x + 10, r.y + 26, 11.5f, Col::dim, Name().add(_file[i].s, size_t(n - _file[i].s)).s); u.hit(2000 + i, r);
				}
			}
			 if (_list_top > _items - vis) _list_top = _items - vis; if (_list_top < 0) _list_top = 0;
			for (int i = _list_top; !_show_pdfs && i < _items && i < _list_top + vis; i++, y += 50) {
				Rect const r { p.x + 8, y, lw - 16, 46 };
				if (i == _cur) { u.fill(r, 8, Rgba { 60, 36, 20, 1 }); u.stroke(r, 8, 1.2f, Col::accent); } else if (r.in(u.mx, u.my)) u.fill(r, 8, Col::raised);
				u.textcut(u.f.med, r.x + 10, r.y + 6, 14, Col::text, _item[i].title.empty() ? "New note" : _item[i].title.s, r.w - 20);
				Str<24> d; d.add(_item[i].file.s, 10); d.add("  "); if (_item[i].file.n > 16) { d.add(_item[i].file.s + 11, 2); d.chr(':'); d.add(_item[i].file.s + 14, 2); } u.text(u.f.reg, r.x + 10, r.y + 26, 11.5f, Col::dim, d.s);
				u.hit(1000 + i, r);
			}
		}
		float const x = m + (lw ? lw + 14 : 0), W = u.w - x - m, bar = 38;
		if (_view.open) { if (_msg.n && host.ms() < _msg_until) u.text(u.f.med, x + 4, u.h - m - 18, 13, _msg_warn ? Col::warn : Col::light, _msg.s); else u.textcut(u.f.reg, x + 4, u.h - m - 18, 13, Col::dim, _view.name.s, W - 8); return; }
		if (!lw) u.button(1, { x, m, 60, bar }, "New"); 
		u.button(2, { x + W - 128, m, 128, bar }, "Save as PDF", Ui::PRIMARY, 14.5f);
		u.button(3, { x + W - 128 - 148, m, 140, bar }, _ask_delete ? "Really delete?" : "Delete", _ask_delete ? Ui::SELECTED : Ui::PLAIN, 14.5f);
		u.button(4, { x + W - 128 - 148 - 76, m, 68, bar }, "Undo", Ui::PLAIN, 14.5f);

		Rect const e { x, m + bar + 12, W, u.h - 2*m - bar - 12 - 26 }; u.fill(e, 12, Rgba { 18, 20, 24, 1 }); u.stroke(e, 12, 1, Col::line);
		_body_x = e.x + 24; _body_y = e.y + 18; _body_h = e.h - 36; float const bw = e.w - 48; if (bw != _body_w || _wrap != bw) { _body_w = _wrap = bw; _laid = false; }
		_lay(); float total = _y(_lines); if (_top > total - _body_h) _top = total - _body_h; if (_top < 0) _top = 0;
		if (!_n) u.text(u.f.reg, _body_x + 4, _body_y + 6, 16, Rgba { 116, 114, 112, 1 }, "The first line is the title. Just write.");

		float y = _body_y - _top; size_t const sa = _sa(), sb = _sb(); int const cl = _line_of(_pos);
		for (int i = 0; i < _lines; i++) {
			float const h = _lh(i); if (y >= _body_y + _body_h) break;
			if (y + h > _body_y - 1 && y >= _body_y - h*0.4f) {
				int const k = _kind(_para(_ln[i].a)); Scene::Font &fo = k == 1 || k == 2 ? u.f.semi : u.f.reg; float const px = size_of(k, false);
				if (sb > sa && sb > _ln[i].a && sa <= _ln[i].b) {
					float const x0 = _x(i, sa > _ln[i].a ? sa : _ln[i].a), x1 = _x(i, sb) + (sb > _ln[i].b ? 6 : 0); if (x1 > x0) u.fill({ _body_x + x0, y, x1 - x0, h }, 3, Rgba { 110, 58, 20, 1 });
				}
				/* one letter after the other: the cursor sits exactly between them */
				float gx = _body_x; char const *q = _t + _ln[i].a; Rgba const col = k == 1 ? Col::text : k == 2 ? Col::light : Rgba { 228, 224, 218, 1 };
				while (size_t(q - _t) < _ln[i].b) { char const *st = q; int const cp = Scene::utf8_next(q); Str<8> g; g.add(st, size_t(q - st)); bool const mark = (k == 2 || (k == 3 && cp == '-')) && size_t(st - _t) == _para(_ln[i].a); if (cp != ' ' && cp != '\t') u.text(fo, gx, y + h*0.12f, px, mark ? Col::accent : col, g.s); gx += cp == '\t' ? px*2 : _adv(fo, cp, px); }
				if (i == cl) { float const cx = _body_x + _x(i, _pos); u.line(cx, y + h*0.12f, cx, y + h*0.9f, 1.8f, Col::accent); }
			}
			y += h;
		}
		if (total > _body_h) { float const th = Scene::maxf(24, e.h*_body_h/total), ty = e.y + 4 + (e.h - 8 - th)*_top/(total - _body_h); u.fill({ e.x + e.w - 9, ty, 5, th }, 2.5f, Rgba { 130, 92, 58, 1 }); }
		u.hit(5, e);

		float const sy = u.h - m - 18; bool const show = _msg.n && host.ms() < _msg_until;
		if (show) u.text(u.f.med, x + 4, sy, 13, _msg_warn ? Col::warn : Col::light, _msg.s);
		else u.text(u.f.reg, x + 4, sy, 13, _failed || !host.persistent() ? Col::warn : Col::dim, _failed ? "NOT SAVED: the disk refused the note." : !host.persistent() ? "Live system: notes are lost when you switch off." : _dirty ? "Saving..." : "Saved on this computer.");
		int words = 0; bool in = false; for (size_t i = 0; i < _n; i++) { bool const sp = _t[i] == ' ' || _t[i] == '\n' || _t[i] == '\t'; if (!sp && !in) words++; in = !sp; }
		u.textr(u.f.reg, x + W - 4, sy, 13, Col::dim, (Str<24>().num(words).add(words == 1 ? " word" : " words")).s);
	}

	void click(int id, float x, float y) override
	{
		_typing = false;
		if (_view.open) {
			if (id == Pdf_view::ID_BACK) { _close_pdf(); return; }
			if (id >= 200 && id < 300) { _leave = 0; _view.click(id, x, y); _told(); return; }
		}
		if (id == 7) { _list_pdfs(); _show_pdfs = true; return; }
		if (id >= 2000) { if (id - 2000 < _files && (!_view.open || _close_pdf())) { Name const p = _file[id - 2000]; _open_pdf(p.s); } return; }
		if (_view.open && (id == 6 || id == 1 || id >= 1000) && !_close_pdf()) return;
		if (id == 6) { _show_pdfs = false; return; }
		if (id == 1 || id >= 1000) _show_pdfs = false;
		if (id != 3) _ask_delete = 0;
		if (id == 1) _new();
		if (id == 2) _export();
		if (id == 3) { if (_ask_delete) { _ask_delete = 0; _delete(); } else _ask_delete = 1; }
		if (id == 4) _undo();
		if (id == 5) { _pos = _mark = _point(x, y); _goal = -1; }
		if (id >= 1000) _switch(id - 1000);
		_text_drag = id == 5;
	}
	bool _text_drag = false;
	void release() override { _text_drag = false; if (_view.open) { _view.release(); _told(); } }
	void pdf_answer(Hermos_pdf::Answer const &a, size_t n) override { if (_view.open) { _view.answer(a, n); _told(); } }
	void drag(float x, float y) override { if (_view.open) { _view.drag(x, y); return; } if (_text_drag) { _pos = _point(x, y); _reveal(); } }
	void wheel(int d) override { if (_view.open) { _view.wheel(d); return; } _top -= float(d)*60; if (_top < 0) _top = 0; }

	void key(Key_event k) override
	{
		if (_view.open) { if (!_view.key(k) && k.key == Key::ESC) _close_pdf(); _told(); return; }
		auto move = [&] (size_t p) { _pos = p; if (!k.shift) _mark = p; _typing = false; _reveal(); };
		bool const sel = _sa() != _sb(); if (k.key != Key::UP && k.key != Key::DOWN && k.key != Key::PGUP && k.key != Key::PGDN) _goal = -1;
		if (k.ctrl && k.key == Key::CHAR) switch (k.cp | 32) {
			case 'a': _mark = 0; _pos = _n; return;
			case 'c': case 'x': if (sel) { _clip_n = _sb() - _sa(); for (size_t i = 0; i < _clip_n; i++) _clip[i] = _t[_sa() + i]; if ((k.cp | 32) == 'x') { _typing = false; _replace(_sa(), _sb(), "", 0); _reveal(); } } return;
			case 'v': _typing = false; _replace(_sa(), _sb(), _clip, _clip_n); _typing = false; _reveal(); return;
			case 'z': _undo(); _reveal(); return;
			case 'n': _new(); return;
			case 's': _dirty = true; if (_save()) _say("Saved."); return;
			case 'p': _export(); return;
			default: return;
		}
		switch (k.key) {
		case Key::CHAR:
			/* the list has written "- " already and the user types it too */
			if (k.cp == ' ' && !sel && _pos >= 3 && _para(_pos) == _pos - 3 && _t[_pos - 3] == '-' && _t[_pos - 2] == ' ' && _t[_pos - 1] == '-') { _typing = false; _replace(_pos - 1, _pos, "", 0); return; }
			if (k.cp >= 32 && k.cp != 127) { char b[4]; unsigned const l = utf8_put(k.cp, b); _replace(_sa(), _sb(), b, l); _reveal(); } return;
		case Key::TAB:  _replace(_sa(), _sb(), "\t", 1); _reveal(); return;
		case Key::ENTER: {
			/* a list goes on; Enter on an empty point ends it */
			size_t const a = _para(_sa()); if (a && _kind(a) == 3 && !sel) {
				if (_sa() == a + 2 && (_sa() == _n || _t[_sa()] == '\n')) { _typing = false; _replace(a, a + 2, "", 0); } else if (_sa() >= a + 2) _replace(_sa(), _sb(), "\n- ", 3); else _replace(_sa(), _sb(), "\n", 1);
			} else _replace(_sa(), _sb(), "\n", 1);
			_reveal(); return; }
		case Key::BACKSPACE: _typing = false; if (sel) _replace(_sa(), _sb(), "", 0); else if (_pos) _replace(k.ctrl ? _word(_pos, -1) : _prev(_pos), _pos, "", 0); _reveal(); return;
		case Key::DEL:       _typing = false; if (sel) _replace(_sa(), _sb(), "", 0); else if (_pos < _n) { size_t const p = _pos; _replace(p, k.ctrl ? _word(p, 1) : _next(p), "", 0); } _reveal(); return;
		case Key::LEFT:  move(sel && !k.shift ? _sa() : k.ctrl ? _word(_pos, -1) : _prev(_pos)); return;
		case Key::RIGHT: move(sel && !k.shift ? _sb() : k.ctrl ? _word(_pos, 1) : _next(_pos)); return;
		case Key::HOME:  _lay(); move(k.ctrl ? 0 : _ln[_line_of(_pos)].a); return;
		case Key::END:   { _lay(); int const i = _line_of(_pos); move(k.ctrl ? _n : _at(i, 1e9f)); return; }
		case Key::UP: case Key::DOWN: case Key::PGUP: case Key::PGDN: {
			_lay(); int i = _line_of(_pos); if (_goal < 0) _goal = _x(i, _pos); float const g = _goal;
			int const step = k.key == Key::UP ? -1 : k.key == Key::DOWN ? 1 : k.key == Key::PGUP ? -int(_body_h/26) : int(_body_h/26);
			i += step; if (i < 0) { move(0); } else if (i >= _lines) { move(_n); } else move(_at(i, g));
			_goal = g; return; }
		case Key::ESC: _mark = _pos; _ask_delete = 0; return;
		}
	}
	bool tick() override
	{
		bool r = false; uint64_t const n = host.ms();
		if (_view.tick()) { _told(); r = true; }
		if (_dirty && n - _edited > 900) { _save(); r = true; }
		if (_msg.n && n >= _msg_until) { _msg.clear(); r = true; }
		return r;
	}
	unsigned tick_ms() const override { return 300; }
	void close() override { _save(); }
};

} /* namespace App */
#endif
