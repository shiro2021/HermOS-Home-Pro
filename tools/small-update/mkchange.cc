// mkchange OLD NEW OUT : the change file of a small update (format: src/app/update_writer/change.h)
//   g++ -O2 -std=c++17 -I repos/hermos/src/app/update_writer tools/small-update/mkchange.cc -o mkchange
// Every 64-byte block of OLD is put into a table; NEW is searched byte by byte with a rolling hash.
// Ends with an error when the result does not give NEW again, or is not worth it (over half of NEW).
#include "change.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
using namespace std; typedef uint64_t u64; typedef uint8_t u8;
static const size_t B = 64; static size_t WORTH = 1024; static const u64 M = 0x9E3779B97F4A7C15ull | 1;
struct Map { u8 const *p; size_t n; int fd; Map(char const *f) { fd = open(f, O_RDONLY); struct stat s; if (fd < 0 || fstat(fd, &s)) { perror(f); exit(1); } n = s.st_size; p = (u8 const *)mmap(0, n, PROT_READ, MAP_SHARED, fd, 0); if (p == MAP_FAILED) { perror(f); exit(1); } } };
struct Piece { u64 from; u64 len, at; };
int main(int c, char **v)
{
	if (c != 4) return 2;
	Map o(v[1]), n(v[2]);
	u64 top = 1; for (size_t i = 1; i < B; ++i) top *= M;
	auto hash = [&] (u8 const *p) { u64 h = 0; for (size_t i = 0; i < B; ++i) h = h * M + p[i] + 1; return h; };
	size_t bits = 20; while ((size_t(1) << bits) < o.n / B * 2) ++bits;
	vector<uint32_t> t(size_t(1) << bits, 0); size_t const mask = t.size() - 1;
	auto slot = [&] (u64 h) { h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ull; return size_t(h >> 20) & mask; };
	for (size_t b = 0; (b + 1) * B <= o.n; ++b) {
		size_t s = slot(hash(o.p + b * B)); int k = 0;
		for (; t[s] && k < 8; ++k, s = (s + 1) & mask) if (!memcmp(o.p + size_t(t[s] - 1) * B, o.p + b * B, B)) break;
		if (!t[s]) t[s] = uint32_t(b + 1);
	}
	u64 h; vector<Piece> r; size_t lit, i;
again:
	r.clear(); lit = i = 0; h = n.n >= B ? hash(n.p) : 0;
	auto put = [&] (u64 from, size_t at, size_t len) { while (len) { size_t m = min<size_t>(len, 1u << 30); r.push_back({ from, m, at }); at += m; len -= m; if (from != Update::Change::NEW) from += m; } };
	while (i + B <= n.n) {
		size_t best = 0, from = 0, back = 0;
		// after a new part the old one often goes on at the same distance
		if (r.size()) { auto const &l = r.back(); if (l.from != Update::Change::NEW) { size_t q = l.from + (i - l.at); if (q + B <= o.n && !memcmp(o.p + q, n.p + i, B)) { from = q; best = B; } } }
		size_t s = slot(h);
		for (int k = 0; !best && t[s] && k < 8; ++k, s = (s + 1) & mask) { size_t q = size_t(t[s] - 1) * B; if (!memcmp(o.p + q, n.p + i, B)) { from = q; best = B; } }
		if (best) {
			while (i + best < n.n && from + best < o.n && n.p[i + best] == o.p[from + best]) ++best;
			while (i - back > lit && from - back > 0 && n.p[i - back - 1] == o.p[from - back - 1]) ++back;
			if (best + back >= WORTH) {
				if (i - back > lit) put(Update::Change::NEW, lit, i - back - lit);
				put(from - back, i - back, best + back);
				i += best; lit = i; if (i + B <= n.n) h = hash(n.p + i);
				continue;
			}
		}
		if (i + B < n.n) h = (h - top * (n.p[i] + 1)) * M + n.p[i + B] + 1;
		++i;
	}
	if (lit < n.n) put(Update::Change::NEW, lit, n.n - lit);
	if (r.size() > Update::Change::MAX_PIECES && WORTH < 65536) { WORTH *= 2; goto again; }
	if (r.size() > Update::Change::MAX_PIECES) { fprintf(stderr, "too many pieces: %zu\n", r.size()); return 1; }
	FILE *f = fopen(v[3], "wb"); if (!f) { perror(v[3]); return 1; }
	u64 size = n.n; uint32_t cnt[2] = { uint32_t(r.size()), 0 }; u64 total = 24 + 12 * r.size(), fresh = 0;
	fwrite("HERMOSC1", 1, 8, f); fwrite(&size, 8, 1, f); fwrite(cnt, 4, 2, f);
	for (auto &e : r) { uint32_t l = uint32_t(e.len); fwrite(&e.from, 8, 1, f); fwrite(&l, 4, 1, f); }
	for (auto &e : r) if (e.from == Update::Change::NEW) { fwrite(n.p + e.at, 1, e.len, f); fresh += e.len; }
	total += fresh; if (fclose(f)) { perror(v[3]); return 1; }
	// put together with the code of HermOS
	static Update::Change ch; static u8 buf[1 << 20]; int fd = open(v[3], O_RDONLY);
	if (!ch.open(fd, total, o.fd, o.n, size, pread)) { fprintf(stderr, "the change file is not readable\n"); return 1; }
	for (u64 a = 0; a < size; ) { size_t m = min<u64>(sizeof buf, size - a); if (!ch.read(buf, m, a) || memcmp(buf, n.p + a, m)) { fprintf(stderr, "wrong at %llu\n", (unsigned long long)a); return 1; } a += m; }
	printf("%zu pieces, %.1f MB instead of %.1f MB, checked\n", r.size(), total / 1e6, size / 1e6);
	if (total > size / 2) { fprintf(stderr, "not worth it\n"); return 1; }
}
