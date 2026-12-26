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
	unlink("u.file"); unlink("u.area");
	printf("update writer: %d right, %d wrong (%d writes)\n", right, wrong, all); return wrong != 0;
}
