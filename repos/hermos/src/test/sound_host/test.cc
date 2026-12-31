/* Host test of hermos_media/sound.h: a disk that is slow at first must not cut the sound.
   g++ -std=gnu++20 -Iinclude src/test/sound_host/test.cc && ./a.out */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <hermos_media/sound.h>
using namespace Hermos_media;
struct Run { unsigned holes = 0; double start = -1, heard = 0; unsigned gaps = 0; };
/* 'rate(ms)': how much sound the decoder delivers in this millisecond, 1 = as much as is played */
template <typename F> Run run(F const &rate, unsigned total_ms, bool silent_film = false)
{
	auto *c = (Control *)calloc(1, CONTROL_BYTES); auto *s = (Stream *)calloc(1, STREAM_BYTES);
	Sound k; k.control = c; k.stream = s; k.playing = true; k.volume = 1; c->serial = 1; s->magic = STREAM_MAGIC; s->serial = 1; s->status = PLAYING;
	double made = 0, all = total_ms*RATE/1000.; bool was = false; Run r; float l[RATE/100], q[RATE/100];
	if (silent_film) { s->audio_done = 1; }
	for (unsigned ms = 0; ms < total_ms + 20000; ms++) {
		double const room = AUDIO_FRAMES - 2048. - (made - c->used_audio); double add = rate(ms)*RATE/1000.; if (add > room) add = room > 0 ? room : 0;
		if (!silent_film && made < all) { u32 const from = u32(made); made += add; if (made >= all) { made = all; }
			for (u32 i = from; i < u32(made); i++) s->audio[(i % AUDIO_FRAMES)*2] = s->audio[(i % AUDIO_FRAMES)*2 + 1] = .5f;
			s->made_audio = u32(made); if (made >= all) s->audio_done = 1; }
		if (ms % 10) continue;
		k.fill(l, q, RATE/100); bool on = false; for (float v : l) on |= std::fabs(v) > .01f;
		if (on && r.start < 0) r.start = ms;
		if (was && !on && c->used_audio < u32(all)) r.holes++;
		was = on; r.heard = c->used_audio*1000./RATE;
	}
	r.gaps = k.gaps; free(c); free(s); return r;
}
int main()
{
	int bad = 0; auto ck = [&] (bool ok, char const *t, Run const &r) { bad += !ok; printf("%s %s: starts after %.0f ms, %u pauses, %.0f ms heard\n", ok ? "PASS" : "FAIL", t, r.start, r.holes, r.heard); };
	Run a = run([] (unsigned) { return 20.; }, 10000);                                          ck(!a.holes && a.start <= 60 && a.heard > 9990, "a warm file (20 times as fast)", a);
	Run b = run([] (unsigned t) { return t < 3000 ? (t % 300 < 30 ? 14. : 0.) : 20.; }, 10000);  ck(!b.holes && b.heard > 9990, "a cold disk: pieces with 270 ms between them", b);
	Run d = run([] (unsigned t) { return t < 200 ? 1.5 : t < 750 ? 0. : 20.; }, 10000);          ck(!d.holes && d.heard > 9990, "a crumb, then 550 ms nothing", d);
	Run e = run([] (unsigned t) { return t > 4000 && t < 9000 ? 0. : 5.; }, 20000);              ck(e.holes == 1 && e.heard > 19990, "the disk is gone for 5 s: one pause, nothing lost", e);
	Run f = run([] (unsigned) { return 0.8; }, 10000);                                           ck(f.holes <= 4 && f.heard > 9990, "a computer that is too slow for good", f);
	Run g = run([] (unsigned) { return 20.; }, 300);                                             ck(!g.holes && g.heard > 290, "a sound of 0.3 s plays although it never fills the store", g);
	return bad;
}
