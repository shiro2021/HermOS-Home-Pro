/* Host test of the greetings: g++ -std=gnu++20 -I../../app/desktop_builder test.cc && ./a.out ../../app/desktop_builder/assets/greetings.bin */
#include "greeting.h"
#include <cstdio>
#include <vector>
#include <cstdlib>
using namespace Greeting;
int main(int, char **v)
{
	FILE *f = fopen(v[1], "rb"); std::vector<u8> d(20 << 20); d.resize(fread(d.data(), 1, d.size(), f)); int bad = 0; auto ck = [&] (bool ok, char const *w) { bad += !ok; printf("%s %s\n", ok ? "PASS" : "FAIL", w); };
	Show s; ck(s.open(d.data(), d.size()), "the pictures can be read");
	for (int w = 0; w < 3; w++) {
		bool ok = true; for (u32 c = 0; c < 10; c++) { s.who = Who(w); s.costume = c; int old = -1, seen = 0, jump = 0, last = SLIDE;
			for (u32 t = 0; t <= s.length(); t += 16) { Look l = s.at(t); ok &= l.picture >= 0 && s.picture(l.picture).png && l.alpha >= 0 && l.alpha <= 255 && l.says_alpha >= 0 && l.says_alpha <= 255 && l.shift >= 0 && l.shift <= SLIDE; seen += l.picture != old; old = l.picture; if (abs(l.shift - last) > jump) jump = abs(l.shift - last); last = l.shift; }
			ok &= seen >= 15 && jump <= 4 && s.at(0).alpha == 0 && s.at(s.length()).alpha == 0 && s.at(s.length()/2).alpha == 255 && s.at(s.length()/2).says_alpha == 255; }
		ck(ok, w == 0 ? "Monsieur: ten costumes, comes, speaks, leaves" : w == 1 ? "Madame" : "Shiro"); }
	srand(1); int crash = 0; for (int i = 0; i < 300; i++) { auto e = d; for (int k = 0; k < 20; k++) e[size_t(rand()) % (4 + 8*34 + 20*1200)] = u8(rand()); if (i % 3 == 0) e.resize(size_t(rand()) % e.size()); Show x; if (x.open(e.data(), e.size())) for (u32 t = 0; t < 6000; t += 200) { Picture p = x.picture(x.at(t).picture); if (p.png && (p.png < e.data() || p.png + p.size > e.data() + e.size())) crash++; } }
	ck(!crash, "a damaged file is refused or harmless"); return bad;
}
