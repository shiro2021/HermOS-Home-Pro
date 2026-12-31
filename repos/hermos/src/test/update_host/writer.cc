/* host test of the update writer:  g++ -O2 -std=c++17 -I src/app/update_writer src/test/update_host/writer.cc */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <vector>
#include <string>
#include "slot_writer.h"
static int cut = -1, writes = 0, flip = -1, right = 0, wrong = 0;
static ssize_t wr(int fd, void const *p, size_t n, off_t o)
{
	if (cut >= 0 && writes >= cut) return -1;             /* the power is gone */
	std::vector<uint8_t> c((uint8_t const *)p, (uint8_t const *)p + n);
	if (writes == flip) c[n / 2] ^= 1;                    /* a bad disk */
	++writes;
	return pwrite(fd, c.data(), n, o);
}
static ssize_t rd(int fd, void *p, size_t n, off_t o) { return pread(fd, p, n, o); }
static void pr(void *, char const *, unsigned) { }
static void check(char const *what, bool ok) { ok ? ++right : ++wrong; if (!ok) printf("WRONG: %s\n", what); }
int main()
{
	size_t const size = 5*1024*1024 + 512; std::vector<uint8_t> img(size); srand(1); for (auto &b : img) b = uint8_t(rand() >> 7);
	int f = open("u.file", O_RDWR|O_CREAT|O_TRUNC, 0600), a = open("u.area", O_RDWR|O_CREAT|O_TRUNC, 0600);
	if (pwrite(f, img.data(), size, 0) != (ssize_t)size) return 1;
	FILE *p = popen("sha256sum u.file", "r"); char sha[65] { }; if (fread(sha, 1, 64, p) != 64) return 1; pclose(p);
	std::vector<uint8_t> buf(Update::CHUNK), old(8*1024*1024, 0xee), now(8*1024*1024);
	Update::Io io { f, a, nullptr, pr, wr, rd };
	auto reset = [&] { cut = -1; flip = -1; writes = 0; if (pwrite(a, old.data(), old.size(), 0) < 0) exit(1); };
	auto run   = [&] (char const *h, uint64_t area = 8*1024*1024) { return std::string(Update::write_system(io, size, area, h, buf.data())); };
	auto load  = [&] { if (pread(a, now.data(), now.size(), 0) < 0) exit(1); };
	reset(); check("good update", run(sha) == "ok"); load();
	check("content", !memcmp(now.data(), img.data(), size)); check("rest untouched", now[size] == 0xee);
	int const all = writes;
	std::string bad = sha; bad[5] = bad[5] == '0' ? '1' : '0';
	reset(); check("damaged download", run(bad.c_str()) == "damaged_file"); check("nothing written", writes == 0);
	reset(); check("empty checksum", run("") == "damaged_file" && writes == 0);
	reset(); check("too large", run(sha, 1024*1024) == "too_large" && writes == 0);
	for (int c = 0; c < all; ++c) {
		reset(); cut = c; std::string const r = run(sha); load();
		check("power cut is noticed", r != "ok");
		bool const whole = !memcmp(now.data(), img.data(), size), head_empty = [&] { for (int i = 0; i < Update::HEAD; ++i) if (now[i]) return false; return true; }();
		check("power cut leaves nothing that starts", c == 0 ? now[0] == 0xee : (head_empty && !whole));
	}
	for (int c = 1; c < all; ++c) { reset(); flip = c; check("bad disk", run(sha) == "verify_failed"); load(); check("bad disk: does not start", now[100] == 0 && now[1080] == 0); }
	/* small update: the new system = pieces of an old one + new bytes */
	{
		std::vector<uint8_t> was(6*1024*1024); for (auto &b : was) b = uint8_t(rand() >> 7);
		struct { size_t to, len, from; } const part[] = { { 0, 3000, 777 }, { 5000, 2*1024*1024 + 13, 1000003 }, { 3*1024*1024 + 1, 1024*1024, 4*1024*1024 }, { size - 100, 100, was.size() - 100 } };
		for (auto const &e : part) memcpy(was.data() + e.from, img.data() + e.to, e.len);
		std::vector<uint8_t> tab, data; uint32_t n = 0; size_t at = 0;
		auto piece = [&] (uint64_t from, uint32_t len) { tab.insert(tab.end(), (uint8_t *)&from, (uint8_t *)&from + 8); tab.insert(tab.end(), (uint8_t *)&len, (uint8_t *)&len + 4); ++n; };
		for (auto const &e : part) {
			if (e.to > at) { piece(Update::Change::NEW, uint32_t(e.to - at)); data.insert(data.end(), img.begin() + at, img.begin() + e.to); }
			piece(e.from, uint32_t(e.len)); at = e.to + e.len; }
		uint64_t const total = size; uint32_t const cnt[2] = { n, 0 };
		std::vector<uint8_t> file((uint8_t *)"HERMOSC1", (uint8_t *)"HERMOSC1" + 8);
		file.insert(file.end(), (uint8_t *)&total, (uint8_t *)&total + 8); file.insert(file.end(), (uint8_t *)cnt, (uint8_t *)cnt + 8);
		file.insert(file.end(), tab.begin(), tab.end()); file.insert(file.end(), data.begin(), data.end());
		int const c = open("u.change", O_RDWR|O_CREAT|O_TRUNC, 0600), o = open("u.old", O_RDWR|O_CREAT|O_TRUNC, 0600);
		static Update::Change ch; char csha[65] { };
		auto put = [&] (std::vector<uint8_t> const &d) { if (ftruncate(c, 0) || pwrite(c, d.data(), d.size(), 0) < 0) exit(1);
			Update::Sha256 h { }; h.add(d.data(), d.size()); h.hex(csha); };
		auto small = [&] (size_t len) { Update::Io i2 { c, a, nullptr, pr, wr, rd };
			return std::string(Update::write_system(i2, size, 8*1024*1024, sha, buf.data(), &ch, Update::Small { len, csha, o })); };
		if (pwrite(o, was.data(), was.size(), 0) < 0 || ftruncate(o, 8*1024*1024)) return 1;
		put(file); reset(); check("small update", small(file.size()) == "ok"); load();
		check("small: content", !memcmp(now.data(), img.data(), size) && now[size] == 0xee);
		csha[3] ^= 1; reset(); check("small: damaged download", small(file.size()) == "damaged_file" && writes == 0);
		put(file); was[1000003 + 99] ^= 1; if (pwrite(o, was.data(), was.size(), 0) < 0) return 1;
		reset(); check("small: another running system", small(file.size()) == "other_system" && writes == 0);
		was[1000003 + 99] ^= 1; if (pwrite(o, was.data(), was.size(), 0) < 0) return 1;
		for (int k = 0; k < all; ++k) { reset(); cut = k; check("small: power cut is noticed", small(file.size()) != "ok"); load();
			bool e = true; for (int i = 0; i < Update::HEAD; ++i) if (now[i]) e = false; check("small: power cut leaves nothing that starts", k == 0 ? now[0] == 0xee : e); }
		/* a hostile file with a right checksum: garbage in head and table, never a write, never outside */
		for (int k = 0; k < 4000; ++k) { auto g = file; size_t const m = 24 + tab.size();
			for (int j = 0; j <= k % 3; ++j) g[8 + size_t(rand()) % (m - 8)] = uint8_t(rand() >> 5);
			if (g == file) continue; put(g); if (k < 60) reset(); writes = 0; std::string const r = small(g.size()); check("small: hostile table", (r == "other_system" && writes == 0) || (r == "ok")); if (r == "ok") reset(); }
		for (size_t k : { size_t(0), size_t(7), size_t(24), size_t(40), file.size() - 1 }) { auto g = file; g.resize(k); put(g); reset(); check("small: cut file", small(k) != "ok" && writes == 0); }
		unlink("u.change"); unlink("u.old");
	}
	unlink("u.file"); unlink("u.area");
	printf("update writer: %d right, %d wrong (%d writes)\n", right, wrong, all); return wrong != 0;
}
