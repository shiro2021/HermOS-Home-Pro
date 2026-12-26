/* Clock: the time, a stopwatch, and a timer */
#ifndef _HERMOS_APP__CLOCK_H_
#define _HERMOS_APP__CLOCK_H_
#include "kit.h"

namespace App {

static inline char const *month_name(int m)
{ static char const *n[12] = { "January","February","March","April","May","June","July","August","September","October","November","December" }; return n[(m < 1 || m > 12 ? 1 : m) - 1]; }
static inline char const *day_name(int d)
{ static char const *n[7] = { "Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday" }; return n[d % 7]; }
static inline bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static inline int  month_days(int y, int m) { static int const d[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 }; return m == 2 && leap(y) ? 29 : d[m - 1]; }
/* days since 1970-01-01 (Gregorian calendar) */
static inline long day_number(int y, int m, int d)
{
	y -= m <= 2; long const era = (y >= 0 ? y : y - 399)/400; unsigned const yoe = unsigned(y - era*400);
	unsigned const doy = (153*unsigned(m + (m > 2 ? -3 : 9)) + 2)/5 + unsigned(d) - 1, doe = yoe*365 + yoe/4 - yoe/100 + doy;
	return era*146097 + long(doe) - 719468;
}
static inline int weekday(int y, int m, int d) { long const n = day_number(y, m, d) + 3; return int(((n % 7) + 7) % 7); }   /* 0 = Monday */
static inline int iso_week(int y, int m, int d)
{
	long const n = day_number(y, m, d); long const thu = n - weekday(y, m, d) + 3;
	int yy = y; if (thu < day_number(y, 1, 1)) yy--; else if (thu >= day_number(y + 1, 1, 1)) yy++;
	return int((thu - day_number(yy, 1, 1))/7) + 1;
}

struct Clock : Program
{
	int _tab = 0;
	/* stopwatch */
	bool _run = false; uint64_t _start = 0, _sum = 0; enum { LAPS = 50 }; uint64_t _lap[LAPS]; int _laps = 0;
	/* timer */
	unsigned _set = 5*60; bool _trun = false, _ring = false; uint64_t _end = 0, _left = 5*60*1000;

	Clock(Host &h) : Program(h) { }
	char const *title() const override { return "Clock"; }
	uint64_t _elapsed() { return _sum + (_run ? host.ms() - _start : 0); }
	uint64_t _remain()  { if (!_trun) return _left; uint64_t const n = host.ms(); return n >= _end ? 0 : _end - n; }

	bool tick() override { if (_trun && _remain() == 0) { _trun = false; _left = 0; _ring = true; _tab = 2; } return true; }
	unsigned tick_ms() const override { return _run && _tab == 1 ? 50 : _ring ? 400 : 200; }

	static Str<24> clock_text(uint64_t ms, bool frac)
	{
		Str<24> t; uint64_t const s = ms/1000; if (s >= 3600) { t.num(long(s/3600)).chr(':'); }
		t.num(long(s/60%60), 2).chr(':').num(long(s%60), 2); if (frac) t.chr('.').num(long(ms/10%100), 2); return t;
	}

	void _face(Ui &u, float cx, float cy, float R, Time const &t)
	{
		Scene::Canvas &c = u.c; float const s = u.s, P = 3.14159265f;
		Scene::fill_circle(c, cx*s, cy*s, R*s, Rgba { 17, 18, 22, 1 });
		for (int i = 0; i < 4; i++)      /* the ring of the Clock icon: four segments */
			Scene::arc(c, cx*s, cy*s, R*0.95f*s, -P/2 + float(i)*P/2 + 0.035f, -P/2 + float(i + 1)*P/2 - 0.035f, R*0.085f*s, i % 2 ? Rgba { 150, 66, 14, 1 } : Rgba { 244, 140, 50, 1 });
		for (int i = 0; i < 60; i++) {
			float const a = float(i)*P/30 - P/2, r1 = R*0.84f, r0 = R*(i % 5 ? 0.80f : 0.73f), cs = Scene::cosf_(a), sn = Scene::sinf_(a);
			Scene::line(c, (cx + cs*r0)*s, (cy + sn*r0)*s, (cx + cs*r1)*s, (cy + sn*r1)*s, (i % 5 ? 1.2f : 3)*s, i % 5 ? Rgba { 120, 112, 104, 1 } : Col::light);
		}
		auto hand = [&] (float turn, float l, float w, Rgba col) { float const a = turn*2*P - P/2; Scene::line(c, (cx - Scene::cosf_(a)*R*0.10f)*s, (cy - Scene::sinf_(a)*R*0.10f)*s, (cx + Scene::cosf_(a)*l)*s, (cy + Scene::sinf_(a)*l)*s, w*s, col); };
		float const sec = float(t.second), min = float(t.minute) + sec/60, hr = float(t.hour % 12) + min/60;
		hand(hr/12, R*0.46f, R*0.052f, Col::text); hand(min/60, R*0.70f, R*0.036f, Col::text); hand(sec/60, R*0.76f, R*0.012f, Col::accent);
		Scene::fill_circle(c, cx*s, cy*s, R*0.055f*s, Col::accent);
	}

	void draw(Ui &u) override
	{
		static char const *const tabs[3] = { "Clock", "Stopwatch", "Timer" };
		float const tw = 128, x0 = u.w/2 - (3*tw + 16)/2;
		for (int i = 0; i < 3; i++) u.button(1 + i, { x0 + float(i)*(tw + 8), 16, tw, 36 }, tabs[i], i == _tab ? Ui::SELECTED : Ui::PLAIN);
		float const top = 66, H = u.h - top, cx = u.w/2;

		if (_tab == 0) {
			Time const t = host.now(); float const R = Scene::minf(H*0.36f, u.w*0.3f);
			if (!t.valid) { u.textc(u.f.med, cx, u.h/2, 18, Col::warn, "This computer's clock cannot be read."); return; }
			_face(u, cx, top + 10 + R, R, t);
			Str<24> d; d.num(t.hour, 2).chr(':').num(t.minute, 2).chr(':').num(t.second, 2);
			u.textc(u.f.semi, cx, top + 22 + 2*R, H*0.095f, Col::text, d.s);
			Str<64> l; l.add(day_name(weekday(t.year, t.month, t.day))).add(", ").num(t.day).chr(' ').add(month_name(t.month)).chr(' ').num(t.year).add("  \xc2\xb7  week ").num(iso_week(t.year, t.month, t.day));
			u.textc(u.f.reg, cx, top + 30 + 2*R + H*0.125f, 16, Col::dim, l.s);
		} else if (_tab == 1) {
			u.textc(u.f.semi, cx, top + 24, Scene::minf(76, u.w*0.12f), _run ? Col::light : Col::text, clock_text(_elapsed(), true).s);
			float const y = top + 128;
			u.button(10, { cx - 158, y, 150, 46 }, _run ? "Stop" : _sum ? "Go on" : "Start", _run ? Ui::SELECTED : Ui::PRIMARY, 17);
			u.button(11, { cx + 8, y, 150, 46 }, _run ? "Lap" : "Reset", Ui::PLAIN, 17);
			float ly = y + 66;
			for (int i = _laps - 1; i >= 0 && ly + 26 < u.h - 10; i--, ly += 28) {
				uint64_t const d = _lap[i] - (i ? _lap[i - 1] : 0);
				u.text(u.f.reg, cx - 158, ly, 15, Col::dim, Str<24>("Lap ").num(i + 1).s); u.textc(u.f.med, cx, ly, 15, Col::text, clock_text(d, true).s); u.textr(u.f.reg, cx + 158, ly, 15, Col::dim, clock_text(_lap[i], true).s);
			}
		} else {
			uint64_t const r = _remain(); bool const blink = _ring && (host.ms()/400) % 2;
			u.textc(u.f.semi, cx, top + 24, Scene::minf(76, u.w*0.12f), _ring ? (blink ? Col::accent : Col::light) : _trun ? Col::light : Col::text, clock_text(_trun ? r + 999 : r, false).s);
			if (_ring) u.textc(u.f.med, cx, top + 112, 17, Col::light, "Time is up!");
			Rect const bar { cx - 158, top + 140, 316, 8 }; u.fill(bar, 4, Col::raised);
			if (_set) { float const p = float(r)/float(uint64_t(_set)*1000); if (p > 0.01f) u.fill({ bar.x, bar.y, bar.w*(p > 1 ? 1 : p), 8 }, 4, Col::accent); }
			float const y = top + 164;
			u.button(20, { cx - 158, y, 150, 46 }, _ring ? "OK" : _trun ? "Pause" : "Start", _trun ? Ui::SELECTED : Ui::PRIMARY, 17);
			u.button(21, { cx + 8, y, 150, 46 }, "Reset", Ui::PLAIN, 17);
			static char const *const pl[6] = { "1 min", "3 min", "5 min", "10 min", "25 min", "1 hour" };
			for (int i = 0; i < 6; i++) u.button(30 + i, { cx - 158 + float(i%3)*108, y + 66 + float(i/3)*46, 100, 38 }, pl[i], _set == preset(i) ? Ui::SELECTED : Ui::PLAIN);
			u.button(40, { cx - 158, y + 166, 100, 38 }, "\xe2\x88\x92 1 min"); u.button(41, { cx + 58, y + 166, 100, 38 }, "+ 1 min");
			u.textc(u.f.reg, cx, y + 216, 13, Col::dim, "The timer has no sound yet. Keep this Cell open.");
		}
	}
	static unsigned preset(int i) { static unsigned const p[6] = { 60, 180, 300, 600, 1500, 3600 }; return p[i]; }
	void _tset(unsigned s) { if (s < 60) s = 60; if (s > 99*3600) s = 99*3600; _set = s; _left = uint64_t(s)*1000; _trun = false; _ring = false; }

	void _toggle()
	{
		if (_tab == 1) { if (_run) { _sum = _elapsed(); _run = false; } else { _start = host.ms(); _run = true; } }
		if (_tab == 2) { if (_ring) _tset(_set); else if (_trun) { _left = _remain(); _trun = false; } else if (_left) { _end = host.ms() + _left; _trun = true; } }
	}
	void click(int id, float, float) override
	{
		if (id >= 1 && id <= 3) _tab = id - 1;
		if (id == 10 || id == 20) _toggle();
		if (id == 11) { if (_run) { if (_laps < LAPS) _lap[_laps++] = _elapsed(); } else { _sum = 0; _laps = 0; } }
		if (id == 21) _tset(_set);
		if (id >= 30 && id < 36) _tset(preset(id - 30));
		if (id == 40) _tset(_set > 60 ? _set - 60 : 60);
		if (id == 41) _tset(_set + 60);
	}
	void key(Key_event k) override
	{
		if (k.key == Key::TAB) _tab = (_tab + 1) % 3;
		if (k.key == Key::ENTER || (k.key == Key::CHAR && k.cp == ' ')) _toggle();
	}
};

} /* namespace App */
#endif
