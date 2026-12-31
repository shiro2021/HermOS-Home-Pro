/* Host test of the clock of the sound chip's blocks: even, uneven, late and halted chips.
   Compile with -I of dde_bsd/src/driver/audio after tools/genode/audio-steady.patch */
#include "steady.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <random>
#include <algorithm>
int main()
{
	std::mt19937 r(1); int bad = 0;
	char const *name[] = { "even", "2 ms of noise", "some late", "in pairs", "4 late every 5 s", "computer halts 80 ms, then all at once", "chip loses 40 ms", "one 60 ms late" };
	for (int kind = 0; kind < 8; kind++) for (double ppm : { 0., 80., -80., 16000., -16000. }) {
		double const P = 10000*(1 + ppm*1e-6); int const N = 60000;
		std::vector<double> c(N); for (int i = 0; i < N; i++) c[i] = 4.29e9 + i*P; auto b = c;
		for (int i = 0; i + 1 < N; i++) {
			if (kind == 1) c[i] += r() % 2000;
			if (kind == 2 && r() % 10 == 0) c[i] = b[i + 1] - 50;
			if (kind == 3) c[i] = b[std::min(N - 1, i | 1)] + (i & 1)*50;
			if (kind == 4 && i % 500 < 4 && i > 9) c[i] = b[std::min(N - 1, i - i % 500 + 4)] - 50;
			if (kind == 5 && i > 6000 && i % 3000 < 8) c[i] = b[std::min(N - 1, i - i % 3000 + 8)] - 50;
			if (kind == 6 && i > 6000) c[i] += (i/20000)*40000;
			if (kind == 7 && i > 6000 && i % 3000 == 0) c[i] = b[std::min(N - 1, i + 6)] - 50;
		}
		std::sort(c.begin(), c.end());
		Tone::Steady s(10000); unsigned prev = 0; int anew = 0; double mn = 1e9, mx = 0, old = 0, soon = 1e9; bool gap = false;
		for (int i = 0; i < N; i++) {
			unsigned const now = (unsigned)(unsigned long long)c[i]; auto const x = s.next(now);
			if (i && x.start != prev && !x.anew) gap = true;
			prev = x.end; anew += x.anew;
			if (i > 3000) { double const d = x.end - x.start; mn = std::min(mn, d); mx = std::max(mx, d); old = std::max(old, double(int(now - x.start))); soon = std::min(soon, double(int(now - x.end))); }
		}
		/* the pitch stays within 0.35 % of the chip's, the sound is still in the mixer (240 ms) and already there (Lyra is 100 ms ahead) */
		bool const ok = !gap && !anew && mn > P*0.9965 - 1 && mx < P*1.0035 + 1 && old < 240000 && soon > -60000; bad += !ok;
		printf("%s %s, quartz %+.0f ppm: block %.0f..%.0f us (chip %.0f), start at most %.0f ms ago, end at least %.1f ms ago, %d times anew\n", ok ? "PASS" : "FAIL", name[kind], ppm, mn, mx, P, old/1000, soon/1000, anew);
	}
	return bad;
}
