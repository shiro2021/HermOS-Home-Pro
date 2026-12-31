/*
 * \brief  The greeting when another AI answers: Monsieur, Madame or Shiro comes in, bows and leaves
 * \author HermOS
 * \date   2026-12-31
 *
 * greetings.bin holds the pictures (made by assets/design/mockups/ai-gentleman/make.py, format see there).
 * This part knows what is seen when; no Genode types, tested on the host (src/test/greeting_host).
 */
#ifndef _GREETING_H_
#define _GREETING_H_

namespace Greeting {

	using u8 = unsigned char; using u32 = unsigned;

	enum Who { MONSIEUR = 0, MADAME = 1, SHIRO = 2 };
	enum Says { AMERICAN = 30, FRANCE = 31, HELLO = 32, CHINESE = 33 };
	enum { W = 336, H = 394, COSTUMES = 10, GROUPS = 34, SLIDE = 62 };

	struct Picture { u8 const *png; u32 size, x, y, ms; };

	struct Look { int picture; int shift; int alpha, says_alpha; };     /* alpha 0..255; shift to the right in pixels */

	struct Show
	{
		u8 const *_d = nullptr; unsigned long _n = 0; u32 _frames = 0;
		Who  who = MONSIEUR; u32 costume = 0; Says says = AMERICAN;

		static u32 _u32(u8 const *p) { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }

		bool open(u8 const *d, unsigned long n)
		{
			_d = nullptr;
			if (!d || n < 4 + 8*GROUPS || d[0] != 'H' || d[1] != 'G' || d[2] != 'R' || d[3] != '1') return false;
			u32 frames = 0;
			for (u32 g = 0; g < GROUPS; g++) {
				u32 const first = _u32(d + 4 + 8*g), count = _u32(d + 8 + 8*g);
				if (first != frames || !count || count > 1000) return false;
				frames += count;
			}
			if (4 + 8*GROUPS + 20ul*frames > n) return false;
			_d = d; _n = n; _frames = frames;
			for (u32 i = 0; i < frames; i++) { Picture const p = picture(int(i)); if (!p.png) { _d = nullptr; return false; } }
			return true;
		}

		Picture picture(int i) const
		{
			if (!_d || i < 0 || u32(i) >= _frames) return { };
			u8 const *e = _d + 4 + 8*GROUPS + 20*u32(i);
			u32 const at = _u32(e), size = _u32(e + 4), x = _u32(e + 8), y = _u32(e + 12);
			if (at > _n || size > _n - at || x >= W || y >= H) return { };
			return { _d + at, size, x, y, _u32(e + 16) };
		}

		int says_picture() const { return _d ? int(_u32(_d + 4 + 8*u32(says))) : -1; }

		/* how long the moves last; they begin 0.6 s after the figure and end 0.6 s before it */
		u32 moves() const { return who == MONSIEUR ? 4600 : who == MADAME ? 3800 : 3400; }
		u32 length() const { return moves() + (who == SHIRO ? 1400 : 1200); }

		static int _smooth(int t, int from, int to)      /* 0..255, slow at both ends */
		{
			if (t <= from) return 0;
			if (t >= to)   return 255;
			long const x = 1000l*(t - from)/(to - from);
			return int(255*(3*x*x*1000 - 2*x*x*x)/1000000000l);
		}

		Look at(u32 ms) const
		{
			int const t = int(ms), all = int(length()), m = t - 600, d = int(moves());
			int const in = _smooth(t, 0, all*11/100), out = _smooth(t, all*88/100, all), seen = in - out < 0 ? 0 : in - out;
			int const a = _smooth(m, d*24/100, d*32/100), b = _smooth(m, d*92/100, d);
			Look l { -1, SLIDE*(255 - seen)/255, seen, (a - b < 0 ? 0 : a - b)*seen/255 };
			if (!_d) return l;
			u8 const *g = _d + 4 + 8*(u32(who)*COSTUMES + costume % COSTUMES);
			u32 const first = _u32(g), count = _u32(g + 4); u32 i = 0;
			while (i + 1 < count && picture(int(first + i + 1)).ms <= ms) i++;
			l.picture = int(first + i);
			return l;
		}
	};
}

#endif /* _GREETING_H_ */
