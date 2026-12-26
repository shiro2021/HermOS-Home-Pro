/* Calendar: a month and the entries of its days, kept in the text file Calendar/entries.txt */
#ifndef _HERMOS_APP__CALENDAR_H_
#define _HERMOS_APP__CALENDAR_H_
#include "kit.h"
#include "clock.h"

namespace App {

struct Calendar : Program
{
	enum { MAX = 800 };
	struct Entry { long day; Str<160> text; bool used = false; };
	Entry *_en; int _y, _m; long _sel; Str<160> _in; bool _saved = true, _read_failed = false; long _today = 0;

	Calendar(Host &h) : Program(h), _en((Entry *)h.alloc(sizeof(Entry)*MAX))
	{
		for (int i = 0; i < MAX; i++) { _en[i].used = false; _en[i].day = 0; _en[i].text = Str<160>(); }
		Time const t = h.now(); _y = t.year; _m = t.month; _sel = _today = day_number(t.year, t.month, t.day);
		_load();
	}
	char const *title() const override { return "Calendar"; }
	static constexpr char const *FILE = "Calendar/entries.txt";
	enum { CAP = 192*1024 };

	static void from_number(long z, int &y, int &m, int &d)
	{
		z += 719468; long const era = (z >= 0 ? z : z - 146096)/146097; unsigned const doe = unsigned(z - era*146097);
		unsigned const yoe = (doe - doe/1460 + doe/36524 - doe/146096)/365, doy = doe - (365*yoe + yoe/4 - yoe/100), mp = (5*doy + 2)/153;
		d = int(doy - (153*mp + 2)/5 + 1); m = int(mp < 10 ? mp + 3 : mp - 9); y = int(long(yoe) + era*400) + (m <= 2);
	}

	char *_buf = nullptr;
	void _load()
	{
		_buf = (char *)host.alloc(CAP); size_t n = 0;
		if (!host.read(FILE, _buf, CAP - 1, n)) return;
		if (n >= CAP - 1) { _read_failed = true; return; }     /* never overwrite what was not read completely */
		_buf[n] = 0; int k = 0;
		for (char const *p = _buf; *p; ) {
			char const *e = p; while (*e && *e != '\n') e++;
			auto dig = [&] (int i, int c) { int v = 0; for (int j = 0; j < c; j++) { char const ch = p[i + j]; if (ch < '0' || ch > '9') return -1; v = v*10 + ch - '0'; } return v; };
			if (e - p > 11 && p[4] == '-' && p[7] == '-' && p[10] == ' ') {
				int const y = dig(0, 4), m = dig(5, 2), d = dig(8, 2);
				if (y > 0 && m >= 1 && m <= 12 && d >= 1 && d <= month_days(y, m)) {
					if (k == MAX) { _read_failed = true; return; }
					_en[k].used = true; _en[k].day = day_number(y, m, d); _en[k].text = Str<160>(); _en[k].text.add(p + 11, size_t(e - p - 11)); k++;
				}
			}
			p = *e ? e + 1 : e;
		}
	}
	void _save()
	{
		if (_read_failed) { _saved = false; return; }
		Str<CAP> *o = (Str<CAP> *)_buf_out(); o->clear();
		for (int i = 0; i < MAX; i++) if (_en[i].used) {
			int y, m, d; from_number(_en[i].day, y, m, d);
			o->num(y, 4).chr('-').num(m, 2).chr('-').num(d, 2).chr(' ').add(_en[i].text.s).chr('\n');
		}
		_saved = host.write(FILE, o->s, o->n);
	}
	void *_out = nullptr; void *_buf_out() { if (!_out) _out = host.alloc(sizeof(Str<CAP>)); return _out; }

	void _month(int d) { _m += d; while (_m < 1) { _m += 12; _y--; } while (_m > 12) { _m -= 12; _y++; } if (_y < 1) _y = 1; if (_y > 9999) _y = 9999; }
	void _select(long n) { _sel = n; int d; from_number(n, _y, _m, d); }

	void draw(Ui &u) override
	{
		float const m = 18, side = u.w > 640 ? 270 : 0, W = u.w - 2*m - (side ? side + 14 : 0);
		Str<40> t; t.add(month_name(_m)).chr(' ').num(_y);
		u.text(u.f.semi, m + 4, m + 2, 25, Col::text, t.s);
		u.button(1, { m + W - 200, m, 44, 36 }, "\xe2\x80\xb9", Ui::PLAIN, 21); u.button(2, { m + W - 150, m, 100, 36 }, "Today"); u.button(3, { m + W - 44, m, 44, 36 }, "\xe2\x80\xba", Ui::PLAIN, 21);
		float const wk = 34, cw = (W - wk)/7, top = m + 52;
		static char const *const dn[7] = { "Mon","Tue","Wed","Thu","Fri","Sat","Sun" };
		for (int i = 0; i < 7; i++) u.textc(u.f.med, m + wk + (float(i) + 0.5f)*cw, top, 13, i > 4 ? Col::light : Col::dim, dn[i]);
		long const first = day_number(_y, _m, 1), start = first - weekday(_y, _m, 1);
		int const rows = int((first + month_days(_y, _m) - start + 6)/7);
		float const gt = top + 24, ch = (u.h - gt - m - (side ? 0 : 120))/float(rows);
		for (int r = 0; r < rows; r++) {
			int y, mo, d; from_number(start + r*7, y, mo, d);
			u.textc(u.f.reg, m + 14, gt + float(r)*ch + ch/2 - 8, 12, Rgba { 116, 112, 108, 1 }, Str<8>().num(iso_week(y, mo, d)).s);
			for (int q = 0; q < 7; q++) {
				long const n = start + r*7 + q; from_number(n, y, mo, d); bool const in = mo == _m;
				Rect const c { m + wk + float(q)*cw + 2, gt + float(r)*ch + 2, cw - 4, ch - 4 };
				bool const over = c.in(u.mx, u.my);
				u.fill(c, 8, n == _sel ? Rgba { 60, 36, 20, 1 } : over ? Col::raised : in ? Col::panel : Rgba { 17, 19, 23, 1 });
				if (n == _sel) u.stroke(c, 8, 1.4f, Col::accent);
				if (n == _today) { Scene::fill_circle(u.c, (c.x + 17)*u.s, (c.y + 16)*u.s, 13*u.s, Col::accent); }
				u.textc(n == _today ? u.f.semi : u.f.med, c.x + 17, c.y + 7, 14.5f, n == _today ? Rgba { 24, 14, 6, 1 } : in ? (q > 4 ? Col::light : Col::text) : Rgba { 96, 96, 98, 1 }, Str<8>().num(d).s);
				float ey = c.y + 32; int more = 0;
				for (int i = 0; i < MAX; i++) if (_en[i].used && _en[i].day == n) {
					if (ey + 15 <= c.y + c.h - 1) { u.fill({ c.x + 7, ey + 2, 3, 11 }, 1.5f, Col::accent); if (cw > 70) u.textcut(u.f.reg, c.x + 14, ey, 11.5f, Rgba { 224, 208, 190, 1 }, _en[i].text.s, c.w - 20); ey += 16; }
					else more++;
				}
				if (more) u.textr(u.f.med, c.x + c.w - 7, c.y + 9, 11, Col::light, Str<8>("+").num(more).s);
				u.hit(10000 + int(n - start), c);
			}
		}
		_start = start;

		Rect const p = side ? Rect { u.w - m - side, m, side, u.h - 2*m } : Rect { m, u.h - m - 112, W, 112 };
		u.fill(p, 12, Col::panel); u.stroke(p, 12, 1, Col::line);
		int y, mo, d; from_number(_sel, y, mo, d);
		u.text(u.f.semi, p.x + 16, p.y + 12, 17, Col::light, day_name(weekday(y, mo, d)));
		if (side) u.text(u.f.reg, p.x + 16, p.y + 34, 14, Col::dim, (Str<40>().num(d).chr(' ').add(month_name(mo)).chr(' ').num(y)).s);
		Rect const in { p.x + 12, side ? p.y + 62 : p.y + 40, p.w - 24, 36 };
		u.fill(in, 8, Rgba { 13, 14, 17, 1 }); u.stroke(in, 8, 1.2f, Col::accent);
		if (_in.empty()) u.text(u.f.reg, in.x + 10, in.y + 9, 14, Rgba { 120, 118, 116, 1 }, "New entry, then Enter");
		else {
			char const *s = _in.s; while (u.width(u.f.reg, 14, s) > in.w - 24) { s++; while (utf8_cont(*s)) s++; }
			u.text(u.f.reg, in.x + 10, in.y + 9, 14, Col::text, s); float const cx = in.x + 11 + u.width(u.f.reg, 14, s); u.line(cx, in.y + 8, cx, in.y + 28, 1.4f, Col::accent);
		}
		float ey = in.y + 48; bool any = false;
		for (int i = 0; i < MAX; i++) if (_en[i].used && _en[i].day == _sel && ey + 34 < p.y + p.h - (side ? 40 : 4)) {
			any = true; u.fill({ p.x + 12, ey, p.w - 24, 32 }, 8, Col::raised); u.textcut(u.f.reg, p.x + 22, ey + 8, 14, Col::text, _en[i].text.s, p.w - 78);
			u.button(500 + i, { p.x + p.w - 44, ey + 2, 28, 28 }, "\xc3\x97", Ui::QUIET, 17); ey += 38;
		}
		if (!any && side) u.text(u.f.reg, p.x + 16, ey + 2, 13.5f, Col::dim, "Nothing on this day.");
		if (side) {
			char const *const n = _read_failed ? "Entries could not be read. Nothing is saved." : !_saved ? "NOT SAVED: the disk refused the file."
			                    : host.persistent() ? "Saved on this computer." : "Live system: lost when you switch off.";
			u.text(u.f.reg, p.x + 16, p.y + p.h - 28, 12, !_saved || _read_failed || !host.persistent() ? Col::warn : Col::dim, n);
		}
	}
	long _start = 0;

	void click(int id, float, float) override
	{
		if (id == 1) _month(-1);
		if (id == 3) _month(1);
		if (id == 2) _select(_today);
		if (id >= 10000) _select(_start + id - 10000);
		if (id >= 500 && id < 500 + MAX) { _en[id - 500].used = false; _save(); }
	}
	void key(Key_event k) override
	{
		switch (k.key) {
		case Key::ENTER: {
			size_t i = 0; while (_in.s[i] == ' ') i++;
			if (!_in.s[i] || _read_failed) return;
			for (int j = 0; j < MAX; j++) if (!_en[j].used) { _en[j].used = true; _en[j].day = _sel; _en[j].text = _in; _in.clear(); _save(); return; }
			return; }
		case Key::BACKSPACE: if (_in.n) { do _in.n--; while (_in.n && utf8_cont(_in.s[_in.n])); _in.s[_in.n] = 0; } return;
		case Key::ESC: _in.clear(); return;
		case Key::LEFT: if (_in.empty()) _select(_sel - 1); return;
		case Key::RIGHT: if (_in.empty()) _select(_sel + 1); return;
		case Key::UP: _select(_sel - 7); return;
		case Key::DOWN: _select(_sel + 7); return;
		case Key::PGUP: _month(-1); return;
		case Key::PGDN: _month(1); return;
		case Key::CHAR: if (k.cp >= 32 && k.cp != 127 && !k.ctrl && _in.n + 5 < sizeof(_in.s)) { char b[4]; _in.add(b, utf8_put(k.cp, b)); } return;
		default: return;
		}
	}
	bool tick() override { Time const t = host.now(); long const n = day_number(t.year, t.month, t.day); if (n == _today) return false; _today = n; return true; }
	unsigned tick_ms() const override { return 5000; }
};

} /* namespace App */
#endif
