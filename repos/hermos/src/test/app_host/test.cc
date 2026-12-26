/* Host test of the HermOS apps: test <fonts dir> <work dir> */
#define HERMOS_HOST 1
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include "calculator.h"
#include "calendar.h"
#include "clock.h"
#include "notes.h"
namespace fs = std::filesystem; using namespace App; using std::string;
static int bad = 0; static void ck(bool ok, string const &w) { if (!ok) { bad++; printf("WRONG %s\n", w.c_str()); } }
static std::vector<uint8_t> slurp(string p) { FILE *f = fopen(p.c_str(), "rb"); std::vector<uint8_t> v; if (!f) return v; int c; while ((c = fgetc(f)) != EOF) v.push_back(uint8_t(c)); fclose(f); return v; }
struct H : Host {
	string root; uint64_t t = 1000; Time tm { 2026, 12, 26, 10, 9, 36, true }; bool refuse = false, pers = true;
	Time now() override { return tm; } uint64_t ms() override { return t; }
	bool read(char const *p, char *b, size_t c, size_t &g) override { if (!fs::exists(root + p)) return false; auto v = slurp(root + p); g = std::min(c, v.size()); memcpy(b, v.data(), g); return true; }
	bool write(char const *p, char const *b, size_t n) override { if (refuse) return false; fs::create_directories(fs::path(root + p).parent_path()); FILE *f = fopen((root + p).c_str(), "wb"); fwrite(b, 1, n, f); fclose(f); return true; }
	bool rename(char const *a, char const *b) override { if (refuse) return false; fs::create_directories(fs::path(root + b).parent_path()); std::error_code e; fs::rename(root + a, root + b, e); return !e; }
	unsigned list(char const *d, Name *n, unsigned m) override { unsigned k = 0; if (fs::exists(root + d)) for (auto &e : fs::directory_iterator(root + d)) if (k < m) n[k++] = Name(e.path().filename().c_str()); return k; }
	bool persistent() override { return pers; } void *alloc(size_t n) override { return calloc(1, n); } void log(char const *) override { }
};
static Fonts F;
static Ui::Hit hits[Ui::MAX_HITS]; static int nh;
static void shot(Program &p, string file, int W, int H_, float s, float mx = -1, float my = -1) { std::vector<uint32_t> px(size_t(W)*size_t(H_), 0x0d0f13); Canvas c { px.data(), W, H_ }; nh = 0; Ui u { c, F, s, float(W)/s, float(H_)/s, mx, my, hits, nh }; p.draw(u); if (file.empty()) return; FILE *f = fopen(file.c_str(), "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H_); for (uint32_t v : px) { fputc(v >> 16 & 255, f); fputc(v >> 8 & 255, f); fputc(v & 255, f); } fclose(f); }
static void press(Program &p, int id) { for (int i = nh; i-- > 0; ) if (hits[i].id == id) { p.click(id, hits[i].r.x + 5, hits[i].r.y + 5); return; } ck(false, "button " + std::to_string(id) + " missing"); }
static void type(Program &p, string t) { char const *q = t.c_str(); while (*q) { if (*q == '\n') { p.key({ Key::ENTER, 0, false, false }); q++; continue; } unsigned cp = unsigned(Scene::utf8_next(q)); p.key({ Key::CHAR, cp, false, false }); } }
static void k(Program &p, Key key, bool ctrl = false, bool shift = false, unsigned cp = 0) { p.key({ key, cp, ctrl, shift }); }
static string calc(char const *e) { char const *err = nullptr; double v = Calc_eval::value(e, err); return err ? string("!") + err : string(calc_format(v, false).s); }
int main(int, char **a)
{
	string A = a[1], W = a[2]; static auto r = slurp(A + "/Inter-Regular.ttf"), m = slurp(A + "/Inter-Medium.ttf"), s = slurp(A + "/Inter-SemiBold.ttf");
	F.reg.load(r.data()); F.med.load(m.data()); F.semi.load(s.data()); F.reg_data = r.data(); F.semi_data = s.data();
	fs::remove_all(W); fs::create_directories(W); H h; h.root = W + "/home/"; 
	/* calculator */
	struct { char const *e, *w; } const T[] = { {"1+2*3","7"},{"0.1+0.2","0.3"},{"(1+2)*3","9"},{"200+10%","220"},{"200-10%","180"},{"50%","0.5"},{"200*10%","20"},{"2(3+4)","14"},{"r9","3"},{"r2","1.41421356237"},{"5q","25"},{"r(9+16)","5"},{"-3+5","2"},{"2*-3","\xe2\x88\x92" "6"},{"1/3","0.333333333333"},{"1/3*3","1"},{"999999*999999","999998000001"},{"123456789012345","123456789012345"},{"1.5e20*2","3 \xc3\x97 10^20"},{"2e-9","2 \xc3\x97 10^\x2d" "9"},{"1/0","!Cannot divide by zero"},{"1+","!Not complete"},{"(1+2","3"},{"1+2)","!Check the brackets"},{"1.2.3","!Two points in a number"},{"r-4","!No root of a negative number"},{"8/2/2","2"},{"10-3-2","5"},{"0.000001","0.000001"},{"1000000*0.07","70000"},{"19.99*3","59.97"},{"4.35*100","435"},{"1.005*1000","1005"} };
	for (auto &t : T) ck(calc(t.e) == t.w, string("calc ") + t.e + " = " + calc(t.e) + ", expected " + t.w);
	{ Calculator c(h); shot(c, "", 900, 600, 1); type(c, "12+7,5*2\n"); ck(string(c._e.s) == "27", string("12+7.5*2 -> ") + c._e.s); type(c, "/2\n"); ck(string(c._e.s) == "13.5", "go on with the result"); type(c, "7"); ck(string(c._e.s) == "7", "a digit starts anew"); k(c, Key::ESC); type(c, "9"); press(c, 120); ck(string(c._e.s) == "-9", string("sign ") + c._e.s); press(c, 120); ck(string(c._e.s) == "9", "sign twice"); k(c, Key::ESC); type(c, "3000000000*3000000000\n*2\n"); ck(calc_format(c._last, false).s == string("1.8 \xc3\x97 10^19"), string("large result used again: ") + calc_format(c._last, false).s); k(c, Key::ESC); type(c, "5++*3\n"); ck(c._last == 15, "last operator counts"); type(c, "1250*19%\n"); k(c, Key::ESC); type(c, "(48+72)*r16"); shot(c, W + "/calculator.ppm", 1100, 720, 1.2f, 60, 300); type(c, "\n"); shot(c, W + "/calculator2.ppm", 520, 640, 1); }
	/* dates */
	ck(weekday(2026, 12, 26) == 5, "26 Dec 2026 is a Saturday"); ck(weekday(2000, 2, 29) == 1, "29 Feb 2000 is a Tuesday"); ck(iso_week(2026, 12, 26) == 52, "week 52"); ck(iso_week(2027, 1, 1) == 53, "1 Jan 2027 is week 53"); ck(iso_week(2024, 12, 30) == 1, "30 Dec 2024 is week 1"); ck(day_number(1970, 1, 1) == 0, "epoch");
	for (long n = -200000; n < 200000; n += 37) { int y, mo, d; Calendar::from_number(n, y, mo, d); ck(day_number(y, mo, d) == n, "date " + std::to_string(n)); }
	/* clock */
	{ Clock c(h); shot(c, W + "/clock.ppm", 1100, 720, 1.2f); press(c, 2); shot(c, "", 900, 600, 1); press(c, 10); h.t += 61230; ck(string(Clock::clock_text(c._elapsed(), true).s) == "01:01.23", "stopwatch"); shot(c, "", 900, 600, 1); press(c, 11); h.t += 5000; press(c, 11); shot(c, W + "/stopwatch.ppm", 900, 600, 1); press(c, 10); h.t += 9000; ck(c._elapsed() == 66230, "stopwatch stands still"); press(c, 3); shot(c, "", 900, 600, 1); press(c, 30); press(c, 20); h.t += 59000; c.tick(); ck(!c._ring, "timer still runs"); h.t += 1100; c.tick(); ck(c._ring, "timer rings"); shot(c, W + "/timer.ppm", 900, 600, 1); }
	/* calendar */
	{ Calendar c(h); type(c, "Test HermOS V11.05\nCoffee with a friend\n"); k(c, Key::RIGHT); type(c, "Обяд със семейството\n"); k(c, Key::DOWN); type(c, "Silvester\n"); k(c, Key::UP); shot(c, W + "/calendar.ppm", 1200, 760, 1.2f); Calendar d(h); int n = 0; for (int i = 0; i < Calendar::MAX; i++) n += d._en[i].used; ck(n == 4, "calendar entries after a restart: " + std::to_string(n)); auto f = slurp(h.root + "Calendar/entries.txt"); ck(string(f.begin(), f.end()).find("2026-12-27 Обяд") != string::npos, "calendar file"); h.refuse = true; type(d, "x\n"); ck(!d._saved, "refused write is shown"); h.refuse = false; }
	/* notes */
	{ Notes n(h, F); shot(n, "", 1200, 760, 1.2f); type(n, "HermOS ideas\nA computer that feels like a friend: Größe, déjà vu, Здравей, Привет.\n# Next steps\n- Icons with a working Cell\n"); type(n, "Notes with PDF\n\nThis is a longer paragraph that has to be broken into several lines, because no screen and no page is endless, and words must stay whole.");
	  string t(n._t, n._n); ck(t.find("\n- Notes with PDF\n") != string::npos, "list goes on");
	  shot(n, W + "/notes.ppm", 1200, 760, 1.2f); h.t += 2000; n.tick(); ck(!n._dirty, "saved by itself"); string const file = h.root + Notes::path(n._item[0].file.s).s; auto f = slurp(file); ck(string(f.begin(), f.end()) == t, "note file");
	  k(n, Key::CHAR, true, false, 'a'); k(n, Key::BACKSPACE); ck(n._n == 0, "delete all"); k(n, Key::CHAR, true, false, 'z'); ck(string(n._t, n._n) == t, "undo delete all"); 
	  for (int i = 0; i < 4000; i++) { switch (rand() % 9) { case 0: type(n, "ж"); break; case 1: type(n, " wort"); break; case 2: k(n, Key::BACKSPACE, rand()%2); break; case 3: k(n, Key::LEFT, rand()%2, rand()%2); break; case 4: k(n, Key::UP, false, rand()%2); break; case 5: k(n, Key::DOWN); break; case 6: k(n, Key::ENTER); break; case 7: k(n, Key::DEL); break; case 8: k(n, Key::END); break; } if (n._pos > n._n || n._mark > n._n || (n._pos < n._n && utf8_cont(n._t[n._pos]))) { ck(false, "cursor inside a letter"); break; } }
	  while (n._ops) k(n, Key::CHAR, true, false, 'z'); ck(string(n._t, n._n) == t || n._n == 0, "undo everything: " + std::to_string(n._n));
	  k(n, Key::CHAR, true, false, 'a'); type(n, t); k(n, Key::CHAR, true, false, 'p'); ck(fs::exists(h.root + "Documents/HermOS ideas.pdf"), string("pdf: ") + n._msg.s); k(n, Key::CHAR, true, false, 'p'); ck(fs::exists(h.root + "Documents/HermOS ideas (2).pdf"), "second pdf keeps the first");
	  h.t += 3000; h.tm.second++; press(n, 1); type(n, "Second/note: long\n"); for (int i = 0; i < 400; i++) type(n, "Paragraph number " + std::to_string(i) + " with enough words to fill a line of the page and a bit more.\n"); k(n, Key::CHAR, true, false, 'p'); ck(fs::exists(h.root + "Documents/Second-note- long.pdf"), string("long pdf: ") + n._msg.s);
	  shot(n, W + "/notes2.ppm", 1200, 760, 1.2f); press(n, 3); shot(n, "", 1200, 760, 1.2f); press(n, 3); ck(n._items == 1, "deleted"); ck(!fs::is_empty(h.root + "Trash"), "in the trash");
	  press(n, 1); type(n, "Shop\n- milk\n- bread\n\nend"); ck(string(n._t, n._n) == "Shop\n- milk\n- bread\nend", string("list typed with dashes: ") + n._t); k(n, Key::CHAR, true, false, 'a'); k(n, Key::BACKSPACE); press(n, 3); shot(n, "", 1200, 760, 1.2f); press(n, 3);
	  h.refuse = true; type(n, "x"); h.t += 2000; n.tick(); ck(n._dirty && n._failed, "refused save stays unsaved"); h.refuse = false; h.t += 2000; n.tick(); ck(!n._dirty, "saved later"); Notes q(h, F); ck(q._items == 1 && string(q._t, q._n) == string(n._t, n._n), "note after a restart"); h.pers = false; shot(q, W + "/notes3.ppm", 560, 520, 1); }
	printf(bad ? "%d wrong\n" : "apps: all right\n", bad); return bad != 0;
}
