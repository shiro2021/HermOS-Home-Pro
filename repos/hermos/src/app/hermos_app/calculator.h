/* Calculator: an expression with the usual precedence, percent, square, and root */
#ifndef _HERMOS_APP__CALCULATOR_H_
#define _HERMOS_APP__CALCULATOR_H_
#include "kit.h"

namespace App {

/* The expression is ASCII: digits . + - * / ( ) %, 'q' = square of what is before, 'r' = root of what follows */
struct Calc_eval
{
	char const *p; char const *err = nullptr;
	int depth = 0;

	static double value(char const *e, char const *&err)
	{
		Calc_eval c { e };
		double const v = c.sum();
		if (!c.err && *c.p) c.err = "Check the brackets";
		err = c.err; return v;
	}

	double sum()
	{
		bool pct; double v = product(pct);
		while (!err && (*p == '+' || *p == '-')) {
			char const op = *p++; double r = product(pct);
			if (pct) r *= v;                          /* 200 + 10 % = 220 */
			v = op == '+' ? v + r : v - r;
		}
		return v;
	}
	double product(bool &pct)
	{
		double v = factor(pct);
		while (!err) {
			if (*p == '*' || *p == '/') {
				char const op = *p++; bool q; double const r = factor(q); pct = false;
				if (op == '/' && r == 0 && !err) { err = "Cannot divide by zero"; return 0; }
				v = op == '*' ? v * r : v / r;
			} else if (*p == '(' || *p == 'r' || (*p >= '0' && *p <= '9')) { bool q; v *= factor(q); pct = false; }   /* 2(3+4) */
			else break;
		}
		return v;
	}
	double factor(bool &pct)
	{
		pct = false;
		if (++depth > 60) { err = "Too long"; return 0; }
		double v = 0;
		if (*p == '-')      { p++; bool q; v = -factor(q); pct = q; }
		else if (*p == '+') { p++; v = factor(pct); }
		else if (*p == 'r') { p++; bool q; v = factor(q); if (v < 0) err = "No root of a negative number"; else v = __builtin_sqrt(v); }
		else {
			if (*p == '(') { p++; v = sum(); if (*p == ')') p++; else if (*p) { if (!err) err = "Check the brackets"; } }
			else if ((*p >= '0' && *p <= '9') || *p == '.') v = number();
			else { if (!err) err = "Not complete"; depth--; return 0; }
			for (;;) {
				if (*p == '%')      { p++; v /= 100; pct = true; }
				else if (*p == 'q') { p++; v *= v; pct = false; }
				else break;
			}
		}
		depth--; return v;
	}
	double number()
	{
		long double v = 0, scale = 1; bool dot = false; 
		for (; (*p >= '0' && *p <= '9') || *p == '.'; p++) {
			if (*p == '.') { if (dot) { err = "Two points in a number"; return 0; } dot = true; continue; }
			v = v*10 + (*p - '0'); if (dot) scale *= 10;
		}
		v /= scale;
		if (*p == 'e') {                              /* a very large or small result used again */
			p++; bool neg = *p == '-'; if (neg) p++;
			int e = 0; while (*p >= '0' && *p <= '9') e = e*10 + (*p++ - '0');
			for (; e > 0; e--) { if (neg) v /= 10; else v *= 10; }
		}
		return double(v);
	}
};

/* 12 significant digits, so that 0.1 + 0.2 is 0.3 */
static inline Str<40> calc_format(double d, bool group)
{
	Str<40> o;
	if (d != d) return Str<40>("not a number");
	bool const neg = d < 0; long double v = neg ? -(long double)d : (long double)d;
	if (v > 1e300L) return Str<40>("too large");
	if (v < 1e-300L) return Str<40>("0");
	int e = 0; long double m = v;
	while (m >= 10) { m /= 10; e++; } while (m < 1) { m *= 10; e--; }
	int const DIG = v < 1e15L && v == (long double)(unsigned long long)v ? 15 : 12;
	unsigned long long n = 0, lim = 1; long double x = v;
	for (int i = 0; i < DIG; i++) lim *= 10;
	int k = DIG - 1 - e; long double t = 1; for (int i = 0; i < (k < 0 ? -k : k); i++) t *= 10;
	x = k < 0 ? v/t : v*t; n = (unsigned long long)(x + 0.5L);
	if (n >= lim) { n /= 10; e++; }
	char dg[20]; for (int i = DIG - 1; i >= 0; i--) { dg[i] = char('0' + n % 10); n /= 10; }
	int last = DIG - 1; while (last > 0 && dg[last] == '0') last--;
	if (neg) o.add("\xe2\x88\x92");
	if (e >= 15 || e < -7) {
		o.chr(dg[0]); if (last > 0) { o.chr('.'); for (int i = 1; i <= last; i++) o.chr(dg[i]); }
		o.add(" \xc3\x97 10^"); o.num(e); return o;
	}
	if (e < 0) { o.add("0."); for (int i = -1; i > e; i--) o.chr('0'); for (int i = 0; i <= last; i++) o.chr(dg[i]); return o; }
	for (int i = 0; i <= e; i++) { o.chr(i < DIG ? dg[i] : '0'); if (group && i < e && (e - i) % 3 == 0) o.add("\xe2\x80\x89"); }
	if (last > e) { o.chr('.'); for (int i = e + 1; i <= last; i++) o.chr(dg[i]); }
	return o;
}

struct Calculator : Program
{
	enum { MAX = 120, HIST = 40 };
	Str<MAX>  _e;                       /* what is typed */
	bool      _done = false;            /* _e is a finished result: a digit starts a new calculation */
	char const *_err = nullptr;
	struct Past { Str<MAX> e; double v; };
	Past      _hist[HIST]; int _num = 0;
	double    _last = 0; bool _have_last = false;

	Calculator(Host &h) : Program(h) { }
	char const *title() const override { return "Calculator"; }

	static Str<3*MAX> pretty(char const *e)
	{
		Str<3*MAX> o;
		for (; *e; e++) switch (*e) {
			case '*': o.add(" \xc3\x97 "); break;
			case '/': o.add(" \xc3\xb7 "); break;
			case '+': o.add(" + "); break;
			case '-': if (o.empty() || e[-1] == '(' || e[-1] == '*' || e[-1] == '/' || e[-1] == '+' || e[-1] == 'r') o.add("\xe2\x88\x92"); else o.add(" \xe2\x88\x92 "); break;
			case 'q': o.add("\xc2\xb2"); break;
			case 'r': o.add("\xe2\x88\x9a"); break;
			default: o.chr(*e);
		}
		return o;
	}

	static bool _op(char c) { return c == '+' || c == '-' || c == '*' || c == '/'; }

	void _put(char c)
	{
		_err = nullptr;
		bool const cont = _op(c) || c == '%' || c == 'q';
		if (_done && !cont) _e.clear();
		_done = false;
		if (_e.empty() && (c == '*' || c == '/' || c == '+' || c == '%' || c == 'q')) return;
		if (_op(c) && _e.n) {
			char const l = _e.s[_e.n - 1];
			if (_op(l) && !(c == '-' && (l == '*' || l == '/'))) { while (_e.n && _op(_e.s[_e.n - 1])) _e.s[--_e.n] = 0; if (_e.empty() && c != '-') return; }
		}
		if (_e.n + 2 < MAX) _e.chr(c);
	}

	void _equals()
	{
		if (_e.empty() || _done) return;
		Str<MAX> e = _e; while (e.n && _op(e.s[e.n - 1])) e.s[--e.n] = 0;
		if (e.empty()) return;
		double const v = Calc_eval::value(e.s, _err);
		if (_err) return;
		if (_num == HIST) { for (int i = 1; i < HIST; i++) _hist[i - 1] = _hist[i]; _num--; }
		_hist[_num++] = { e, v };
		_use(v);
	}

	void _use(double v)
	{
		/* the result as typed digits, 1.5 x 10^20 as 1.5e20 */
		Str<40> t = calc_format(v, false); _e.clear();
		for (char const *p = t.s; *p; p++) {
			if (p[0] == '\xe2') { _e.chr('-'); p += 2; continue; }
			if (*p == ' ') { while (*p != '^') p++; _e.chr('e'); continue; }
			_e.chr(*p);
		}
		_last = v; _have_last = true; _done = true; _err = nullptr;
	}

	void _back()  { if (_done) { _e.clear(); _done = false; } else if (_e.n) _e.s[--_e.n] = 0; _err = nullptr; }
	void _clear() { _e.clear(); _done = false; _err = nullptr; }
	void _sign()
	{
		if (_e.empty()) { _put('-'); return; }
		size_t i = _e.n; while (i && ((_e.s[i-1] >= '0' && _e.s[i-1] <= '9') || _e.s[i-1] == '.')) i--;
		Str<MAX> n; _done = false;
		if (i && _e.s[i-1] == '-' && (i == 1 || _op(_e.s[i-2]) || _e.s[i-2] == '(')) { n.add(_e.s, i - 1); n.add(_e.s + i); }
		else { n.add(_e.s, i); n.chr('-'); n.add(_e.s + i); }
		_e = n;
	}

	struct Btn { char const *label; char act; };
	static Btn const *keys()
	{
		static Btn const k[24] = { {"C",'C'},{"(",'('},{")",')'},{"\xe2\x86\x90",'B'}, {"\xe2\x88\x9a",'r'},{"x\xc2\xb2",'q'},{"%",'%'},{"\xc3\xb7",'/'},
			{"7",'7'},{"8",'8'},{"9",'9'},{"\xc3\x97",'*'}, {"4",'4'},{"5",'5'},{"6",'6'},{"\xe2\x88\x92",'-'}, {"1",'1'},{"2",'2'},{"3",'3'},{"+",'+'}, {"\xc2\xb1",'S'},{"0",'0'},{".",'.'},{"=",'='} };
		return k;
	}
	void _act(char a) { switch (a) { case 'C': _clear(); break; case 'B': _back(); break; case 'S': _sign(); break; case '=': _equals(); break; default: _put(a); } }

	void draw(Ui &u) override
	{
		bool const wide = u.w > 620;
		float const m = 18, hw = wide ? 250 : 0, W = u.w - 2*m - (wide ? hw + 14 : 0);
		Rect const d { m, m, W, 118 };
		u.grad(d, 12, Rgba { 28, 25, 23, 1 }, Rgba { 17, 17, 20, 1 }); u.stroke(d, 12, 1.2f, Rgba { 128, 84, 44, 1 });

		Str<3*MAX> const e = pretty(_e.s);
		float px = 38; while (px > 15 && u.width(u.f.med, px, e.s) > W - 36) px -= 1.5f;
		if (_done && _num) u.textr(u.f.reg, d.x + W - 18, d.y + 14, 15, Col::dim, (pretty(_hist[_num - 1].e.s).add(" =")).s);
		if (_done) { Str<40> const r = calc_format(_last, true); px = 42; while (px > 15 && u.width(u.f.semi, px, r.s) > W - 36) px -= 1.5f; u.textr(u.f.semi, d.x + W - 18, d.y + 48, px, Col::light, r.s); }
		else {
			u.textr(u.f.med, d.x + W - 18, d.y + 22, px, Col::text, _e.empty() ? "0" : e.s);
			char const *err = nullptr;
			if (_err) u.textr(u.f.reg, d.x + W - 18, d.y + 84, 15, Col::warn, _err);
			else if (_e.n > 1) { Str<MAX> t = _e; while (t.n && _op(t.s[t.n-1])) t.s[--t.n] = 0; double const v = t.n ? Calc_eval::value(t.s, err) : 0; if (!err && t.n) u.textr(u.f.reg, d.x + W - 18, d.y + 82, 18, Col::dim, (Str<48>("= ").add(calc_format(v, true).s)).s); }
		}

		float const g = 9, top = d.y + d.h + 14, kw = (W - 3*g)/4, kh = (u.h - top - m - 5*g)/6;
		for (int i = 0; i < 24; i++) {
			Btn const &b = keys()[i]; Rect const r { m + float(i%4)*(kw + g), top + float(i/4)*(kh + g), kw, kh };
			bool const digit = (b.act >= '0' && b.act <= '9') || b.act == '.';
			u.button(100 + i, r, b.label, b.act == '=' ? Ui::PRIMARY : digit ? Ui::PLAIN : Ui::SELECTED, kh > 44 ? 21 : 17);
		}

		if (wide) {
			Rect const p { u.w - m - hw, m, hw, u.h - 2*m }; u.fill(p, 12, Col::panel); u.stroke(p, 12, 1, Col::line);
			u.text(u.f.semi, p.x + 16, p.y + 12, 15, Col::light, "Earlier");
			if (!_num) u.text(u.f.reg, p.x + 16, p.y + 44, 13.5f, Col::dim, "Your results appear here.");
			float y = p.y + 42; 
			for (int i = _num - 1; i >= 0 && y + 48 < p.y + p.h; i--, y += 52) {
				Rect const r { p.x + 8, y, hw - 16, 48 }; if (r.in(u.mx, u.my)) u.fill(r, 8, Col::raised);
				u.textcut(u.f.reg, r.x + 9, r.y + 6, 12.5f, Col::dim, pretty(_hist[i].e.s).s, hw - 36);
				u.textr(u.f.med, r.x + r.w - 9, r.y + 22, 16.5f, Col::text, calc_format(_hist[i].v, true).s); u.hit(200 + i, r);
			}
		}
	}

	void click(int id, float, float) override
	{
		if (id >= 100 && id < 124) _act(keys()[id - 100].act);
		if (id >= 200 && id < 200 + _num) _use(_hist[id - 200].v);
	}

	void key(Key_event k) override
	{
		switch (k.key) {
		case Key::ENTER: _equals(); break; case Key::BACKSPACE: _back(); break; case Key::ESC: case Key::DEL: _clear(); break;
		case Key::CHAR: { unsigned c = k.cp; if (c == ',') c = '.'; if (c == 'x' || c == 0xd7) c = '*'; if (c == ':' || c == 0xf7) c = '/';
			if ((c >= '0' && c <= '9') || c == '.' || c == '(' || c == ')' || c == '%' || _op(char(c < 128 ? c : 0))) _put(char(c)); else if (c == '=') _equals(); break; }
		default: break;
		}
	}
};

} /* namespace App */
#endif
