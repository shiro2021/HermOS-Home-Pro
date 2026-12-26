/* Host test of Lyra's decoder: test <file> <out.ppm|-> [damaged copies] */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <chrono>
#include <string>
#include <vector>
#include <unistd.h>
#include "engine.h"
using namespace Hermos_media;
static int bad = 0; static void ck(bool ok, char const *w) { if (!ok) { bad++; printf("WRONG %s\n", w); } }
static Control *C = (Control *)calloc(1, CONTROL_BYTES); static Stream *S = (Stream *)calloc(1, STREAM_BYTES);
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Sum { u32 pics = 0, audio = 0; s64 first = -1, last = -1, mono = 0; double loud = 0, sec = 0; };
static Sum run(Engine &e, char const *path, s64 start, long max_steps, char const *ppm = nullptr, s64 ppm_at = 0)
{
	Sum r; snprintf(C->path, sizeof C->path, "%s", path); C->magic = CONTROL_MAGIC; C->start_ms = start; C->max_w = 1280; C->max_h = 720; C->used_pictures = C->used_audio = 0; C->serial++; double const t = now(); long idle = 0;
	C->clock_ms = 0; for (long i = 0; i < max_steps; i++) {
		bool const w = e.step(); if (S->serial != C->serial) continue;
		while (C->used_pictures != S->made_pictures) { Picture const &p = S->picture[C->used_pictures % SLOTS]; if (r.first < 0) r.first = p.pts_ms; if (p.pts_ms < r.last) r.mono++; r.last = p.pts_ms; ck(p.w <= 1280 && p.h <= 720, "picture size");
			if (ppm && p.pts_ms >= ppm_at) { FILE *f = fopen(ppm, "wb"); fprintf(f, "P6\n%u %u\n255\n", p.w, p.h); u32 const *x = (u32 const *)S->pixels(C->used_pictures); for (u32 k = 0; k < p.w*p.h; k++) { fputc(x[k] >> 16 & 255, f); fputc(x[k] >> 8 & 255, f); fputc(x[k] & 255, f); } fclose(f); ppm = nullptr; }
			r.pics++; C->used_pictures = C->used_pictures + 1; }
		while (C->used_audio != S->made_audio) { float const v = S->audio[(C->used_audio % AUDIO_FRAMES)*2]; r.loud += v*v; r.audio++; C->used_audio = C->used_audio + 1; }
		if (S->status > PLAYING) break;
		if (!w && ++idle > 3) { ck(false, "stuck"); break; }
		if (w) idle = 0;
	}
	r.sec = now() - t; return r;
}
int main(int argc, char **a)
{
	{ Engine e(*C, *S, 3); Sum const r = run(e, a[1], 0, 100000000, a[2][0] == '-' ? nullptr : a[2], 1500);
	  printf("status %u, %s, %ux%u, %lld ms, title '%s'\n%u pictures %lld..%lld ms (%lld out of order), sound %.2f s, level %.3f, decoded in %.2f s\n", S->status, S->codec, S->video_w, S->video_h, S->duration_ms, S->title, r.pics, r.first, r.last, r.mono, r.audio/double(RATE), sqrt(r.loud/(r.audio ? r.audio : 1)), r.sec);
	  ck(S->status == ENDED, "plays to the end");
	  if (S->duration_ms > 4000) { Sum const j = run(e, a[1], S->duration_ms/2, 100000000); printf("jump: %u pictures from %lld ms, sound %.2f s from %lld ms\n", j.pics, j.first, j.audio/double(RATE), S->audio_start_ms); if (S->has_video == 1) ck(llabs(j.first - S->duration_ms/2) < 600, "jump lands"); ck(S->status == ENDED, "end after the jump"); }
	  Sum const n = run(e, "/nonexistent.mp4", 0, 1000); (void)n; ck(S->status == NO_FILE, "missing file"); }
	int const rounds = argc > 3 ? atoi(a[3]) : 0; if (rounds) { std::vector<u8> d; if (FILE *f = fopen(a[1], "rb")) { int c; while ((c = fgetc(f)) != EOF) d.push_back(u8(c)); fclose(f); } srand(1); int played = 0; std::string const tmp = "/tmp/vid/damaged.bin";
	  for (int i = 0; i < rounds; i++) { std::vector<u8> x = d; for (int k = 1 + rand() % 200; k--; ) x[size_t(rand()) % (rand() % 3 ? x.size() : std::min<size_t>(x.size(), 4000))] = u8(rand()); if (i % 6 == 0) x.resize(1 + size_t(rand()) % x.size()); FILE *f = fopen(tmp.c_str(), "wb"); fwrite(x.data(), 1, x.size(), f); fclose(f); Engine e(*C, *S, 2); Sum const r = run(e, tmp.c_str(), i % 4 == 1 ? 2000 : 0, 4000); if (r.pics || r.audio) played++; } printf("%d damaged files, %d still play in part\n", rounds, played); }
	puts(bad ? "media: FAILED" : "media: all right"); return bad;
}
