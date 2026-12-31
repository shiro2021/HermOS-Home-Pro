/* Host test of the speaker protection: g++ -std=gnu++20 -O2 -I<genode>/repos/dde_bsd/src/driver/audio test.cc && ./a.out */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "tone.h"
static int bad = 0; static void ck(bool ok, char const *w, double v) { printf("%s %s: %.3f\n", ok ? "PASS" : "WRONG", w, v); bad += !ok; }
static double const R = 44100;
struct Out { double level, dirt, peak; };
/* a tone through the chain in blocks of 512; its level in dB, what is not the tone in dB, the highest peak */
static Out tone(double hz, double amp, Tone::Config c, bool phones = false)
{
	Tone::Chain t(R); t.config(c); t.headphones(phones); int const N = 44100*3; std::vector<float> s(2*N);
	for (int i = 0; i < N; i++) s[2*i] = s[2*i + 1] = float(amp*sin(2*M_PI*hz*i/R));
	for (int i = 0; i + 512 <= N; i += 512) t.run(&s[2*i], 512);
	double a = 0, b = 0, p = 0; int const from = N - 44100 - 512, n = 44100; for (int i = from; i < from + n; i++) { double const w = 2*M_PI*hz*i/R; a += s[2*i]*sin(w); b += s[2*i]*cos(w); p = std::max(p, double(fabs(s[2*i]))); }
	a *= 2.0/n; b *= 2.0/n; double e = 0; for (int i = from; i < from + n; i++) { double const w = 2*M_PI*hz*i/R, d = s[2*i] - a*sin(w) - b*cos(w); e += d*d; }
	return { 20*log10(hypot(a, b)/amp), 10*log10(e/n/(a*a + b*b)*2 + 1e-20), p };
}
int main()
{
	Tone::Config c; Out o; o = tone(1000, .5, c); ck(fabs(o.level + 6.74) < .05, "speakers stay as loud as before, dB", o.level); o = tone(1000, 1., c, true); ck(o.peak > .999, "headphones get everything, peak", o.peak); c.level = 1;
	o = tone(40,  .5, c); ck(o.level < -45, "40 Hz is taken out, dB", o.level);
	o = tone(80,  .5, c); ck(o.level < -23, "80 Hz is much weaker, dB", o.level);
	o = tone(170, .5, c); ck(fabs(o.level + 3) < .2, "170 Hz is the edge, dB", o.level);
	o = tone(300, .5, c); ck(o.level > -.3, "300 Hz stays, dB", o.level);
	for (double f : { 1000., 5000., 12000., 18000. }) { o = tone(f, .5, c); ck(fabs(o.level) < .05 && o.dirt < -100, "voices and music are untouched, dB", o.level); ck(o.dirt < -100, "  dirt, dB", o.dirt); }
	o = tone(1000, 1., c);  ck(o.peak <= .7001 && o.dirt < -60, "loud tone: limited without dirt, peak", o.peak); ck(o.dirt < -60, "  dirt, dB", o.dirt);
	o = tone(40, 1., c, true); ck(o.level == 0 || fabs(o.level) < 1e-6, "headphones get the whole bass, dB", o.level);
	c.speaker = false; o = tone(40, 1., c); ck(fabs(o.level) < 1e-6, "switched off, dB", o.level); c.speaker = true;
	{ Tone::Chain t(R); std::vector<float> s(2*44100); srand(1); double p = 0; for (auto &v : s) v = float(rand())/float(RAND_MAX)*4 - 2; for (int i = 0; i + 512 <= 44100; i += 512) t.run(&s[2*i], 512); for (int i = 0; i < 2*44032; i++) p = std::max(p, double(fabs(s[size_t(i)]))); ck(p <= .7001, "wild noise never above the maximum", p); }
	{ /* a sudden bang after silence: no jump, no overshoot */ Tone::Chain t(R); std::vector<float> s(2*8192); for (int i = 4000; i < 8192; i++) s[2*i] = s[2*i + 1] = float(1.0*sin(2*M_PI*700*(i - 4000)/R)); for (int i = 0; i < 8192; i += 512) t.run(&s[2*i], 512); double p = 0, j = 0; for (int i = 1; i < 8192; i++) { p = std::max(p, double(fabs(s[2*i]))); j = std::max(j, double(fabs(s[2*i] - s[2*i - 2]))); } ck(p <= .7001, "a bang, peak", p); ck(j < .11, "  largest step", j); }
	{ Tone::Config x; x.bass_hz = 0; x.max = 99; Tone::Chain t(R); t.config(x); ck(t._config.bass_hz == 170 && t._config.max == .7, "nonsense in the settings is refused", t._config.max); }
	printf("%s\n", bad ? "tone: FAILED" : "tone: all right"); return bad != 0;
}
