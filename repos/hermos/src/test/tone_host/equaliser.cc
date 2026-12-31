/* Host test of the equaliser: g++ -std=gnu++20 -O2 -I<genode with the patches>/repos/dde_bsd/src/driver/audio equaliser.cc && ./a.out */
#include <cmath>
#include <cstdio>
#include <vector>
#include <chrono>
#include <algorithm>
#include "tone.h"
static double const R = 48000; static int bad = 0; static void ck(bool ok, char const *w, double v) { printf("%s %s: %.3f\n", ok ? "PASS" : "WRONG", w, v); bad += !ok; }
static double level(double hz, double amp, Tone::Config c, bool phones, double *peak = nullptr)
{
	Tone::Chain t(R); t.config(c); t.headphones(phones); int const N = 48000*2; std::vector<float> s(2*N);
	for (int i = 0; i < N; i++) s[2*i] = s[2*i + 1] = float(amp*sin(2*M_PI*hz*i/R));
	for (int i = 0; i + 480 <= N; i += 480) t.run(&s[2*i], 480);
	double a = 0, b = 0, p = 0; for (int i = N/2; i < N; i++) { double const w = 2*M_PI*hz*i/R; a += s[2*i]*sin(w); b += s[2*i]*cos(w); p = std::max(p, double(fabs(s[2*i]))); }
	if (peak) *peak = p;
	return 20*log10(hypot(a, b)*4/N/amp);
}
int main()
{
	double const hz[] = { 31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
	Tone::Config flat; ck(fabs(level(1000, .5, flat, true)) < 1e-4, "flat: nothing changes, dB", level(1000, .5, flat, true));
	for (int b = 0; b < 10; b++) for (int db : { 6, -9 }) {
		Tone::Config c; c.eq[b] = db; double const want = db > 0 ? db*0.5 : db, got = level(hz[b], .1, c, true); char n[80]; snprintf(n, 80, "%g Hz %+d dB (room for it taken off)", hz[b], db); ck(fabs(got - want) < .15, n, got);
		if (b > 1 && b < 8) { double const far = level(hz[b < 5 ? 9 : 0], .1, c, true) + (db > 0 ? db*0.5 : 0); if (fabs(far) > .4) { snprintf(n, 80, "%g Hz changes far away too", hz[b]); ck(false, n, far); } }
	}
	Tone::Config all; for (double &d : all.eq) d = 12; double p = 0; for (double h : hz) { double q; level(h, 1, all, true, &q); p = std::max(p, q); } ck(p <= .9801, "everything at +12, full loudness: highest peak, headphones", p);
	p = 0; for (double h : hz) { double q; level(h, 1, all, false, &q); p = std::max(p, q); } ck(p <= .7651, "and speakers", p);
	/* moving a slider while a tone plays: the largest step from one sample to the next */
	{ Tone::Chain t(R); t.headphones(true); std::vector<float> s(2*480); double jump = 0, last = 0; long n = 0; for (int k = 0; k < 300; k++) { Tone::Config c; c.eq[5] = (k*7) % 25 - 12; t.config(c); for (int i = 0; i < 480; i++, n++) s[2*i] = s[2*i+1] = float(.3*sin(2*M_PI*440*n/R)); t.run(s.data(), 480); for (int i = 0; i < 480; i++) { if (n > 960) jump = std::max(jump, fabs(s[2*i] - last)); last = s[2*i]; } } ck(jump < .08, "slider moved 100 times a second: largest step", jump); }
	{ Tone::Chain t(R); t.config(all); std::vector<float> s(2*48000, .1f); auto a = std::chrono::steady_clock::now(); for (int i = 0; i < 100; i++) t.run(&s[2*480*i], 480); double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(); ck(ms < 60, "one second of sound takes, ms", ms); }
	return bad;
}
