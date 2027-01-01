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
#include "player.h"
#include "files.h"
#ifdef WITH_MEDIA
#include "../hermos_media/engine.h"
#include <hermos_media/sound.h>
#endif
#ifdef WITH_PDF
#include "engine.h"
#endif
#include <unistd.h>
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
	unsigned entries(char const *d, Entry *n, unsigned m) override { unsigned k = 0; if (fs::is_directory(root + d)) for (auto &e : fs::directory_iterator(root + d)) if (k < m) { n[k] = Entry(); n[k].name = Str<256>(e.path().filename().c_str()); n[k].dir = e.is_directory(); n[k].size = e.is_directory() ? 0 : e.file_size(); k++; } return k; }
	bool exists(char const *p) override { return fs::exists(root + p); } bool make_dir(char const *p) override { std::error_code e; return !refuse && fs::create_directory(root + p, e); }
	bool remove(char const *p) override { std::error_code e; return !refuse && fs::remove(root + p, e); } bool move(char const *a, char const *b) override { std::error_code e; if (refuse || fs::exists(root + b)) return false; fs::rename(root + a, root + b, e); return !e; }
	bool read_at(char const *p, uint64_t at, char *b, size_t n, size_t &g) override { FILE *f = fopen((root + p).c_str(), "rb"); if (!f) return false; fseek(f, long(at), SEEK_SET); g = fread(b, 1, n, f); fclose(f); return true; }
	long room = 1l << 40; bool append(char const *p, char const *b, size_t n) override { if (refuse || long(n) > room) return false; room -= long(n); FILE *f = fopen((root + p).c_str(), "ab"); fwrite(b, 1, n, f); fclose(f); return true; }
	string opened; bool open_with(char const *a, char const *p) override { opened = string(a) + ":" + p; return true; }
	bool persistent() override { return pers; } void *alloc(size_t n) override { return calloc(1, n); } void log(char const *) override { }
};
#ifdef WITH_PDF
/* the engine of the PDF Cell, called directly */
struct P : Pdf_cell { H &h; std::vector<uint8_t> d; Hermos_pdf::Engine *e = nullptr; Hermos_pdf::Request *q = (Hermos_pdf::Request *)calloc(1, Hermos_pdf::REQUEST_BYTES); Hermos_pdf::Answer *a = (Hermos_pdf::Answer *)malloc(Hermos_pdf::ANSWER_BYTES); size_t n = 0; bool due = false, dead = false; P(H &x) : h(x) { }
	bool open(char const *p) override { close(); d = slurp(h.root + p); if (d.empty()) return false; e = new Hermos_pdf::Engine(d.data(), d.size()); return true; }
	void close() override { delete e; e = nullptr; due = false; } Hermos_pdf::Request *request() override { return e ? q : nullptr; }
	void send() override { if (dead) return; n = e->handle(*q, *a, Hermos_pdf::ANSWER_BYTES); due = true; } };
struct HP : H { P p { *this }; Pdf_cell *pdf() override { return &p; } };
#endif
#ifdef WITH_MEDIA
/* the media Cell's engine and the sound thread, driven by the test's clock */
struct MC : Media_cell { H &h; Hermos_media::Control *c = (Hermos_media::Control *)calloc(1, Hermos_media::CONTROL_BYTES); Hermos_media::Stream *st = (Hermos_media::Stream *)calloc(1, Hermos_media::STREAM_BYTES); Hermos_media::Engine *e = nullptr; Hermos_media::Sound snd; double loud = 0; bool dead = false; int starts = 0;
	MC(H &x) : h(x) { } bool start() override { if (!e) { memset((void *)st, 0, sizeof *st); starts++; e = new Hermos_media::Engine(*c, *st, 2); snd.control = c; snd.stream = st; } return true; } void stop() override { snd.stream = nullptr; delete e; e = nullptr; }
	Hermos_media::Control *control() override { return c; } Hermos_media::Stream const *stream() override { return e ? st : nullptr; } void notify() override { } void sound(bool p, float v) override { snd.playing = p; snd.volume = v; } long long position() override { return snd.position(); } bool loudspeaker() override { return true; }
	void pass(int ms, Program &p) { float l[480], r[480]; for (int t = 0; t < ms; t += 10) { if (c->path[0] == '/' && c->path[1] != 't') { string x = h.root; x.pop_back(); x += c->path; snprintf(c->path, sizeof c->path, "%s", x.c_str()); } for (int i = 0; e && !dead && i < 400 && e->step(); i++); snd.fill(l, r, 480); for (float x : l) loud += x*x; h.t += 10; p.tick(); } } };
struct HM : H { MC m { *this }; Media_cell *media() override { return &m; } };
#endif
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
	/* files */
	{ H h; h.root = W + "/fm/"; string R = h.root + "Home/"; for (char const *d : { "Documents", "Downloads", "Pictures", "Videos", "Music", "Notes", "Calendar", "Trash", "Updates", "lost+found" }) fs::create_directories(R + d);
	  auto put = [&] (string p, size_t n, char c = 'x') { fs::create_directories(fs::path(R + p).parent_path()); FILE *f = fopen((R + p).c_str(), "wb"); for (size_t i = 0; i < n; i++) fputc(c == 'x' ? int(i*7 + i/251) : c, f); fclose(f); };
	  auto at = [&] (Files &f, string n) { for (int i = 0; i < f._n; i++) if (string(f._e[i].name.s) == n) return i; return -1; }; auto run = [&] (Files &f) { for (int i = 0; f._work && i < 100000; i++) { f.tick(); h.t += 5; } };
	  auto pick = [&] (Files &f, string n) { shot(f, "", 1200, 760, 1.2f); int i = at(f, n); ck(i >= 0, "files: there is " + n); if (i >= 0) press(f, Files::ID_ENTRY + i); h.t += 2000; };
	  auto right = [&] (Files &f, string n, string item) { shot(f, "", 1200, 760, 1.2f); f.menu(n.empty() ? int(Files::ID_AREA) : Files::ID_ENTRY + at(f, n), 300, 300); shot(f, "", 1200, 760, 1.2f); for (int i = 0; i < f._items; i++) if (item == f._menu[i].label) { bool on = f._menu[i].on; press(f, Files::ID_MENU + i); h.t += 2000; return on; } f._menu_open = false; ck(false, "files: menu has " + item); return false; };
	  Files f(h, F); ck(f._n == 8, "files: home shows 8 folders, not lost+found and Updates: " + std::to_string(f._n)); put("todo.txt", 0); f._load(); shot(f, W + "/files-home.ppm", 1200, 760, 1.2f, 400, 160);
	  /* right click, new folder */
	  ck(right(f, "", "New folder"), "new folder is offered"); shot(f, W + "/files-new.ppm", 1200, 760, 1.2f); type(f, "Projekte 2027\n"); ck(fs::is_directory(R + "Projekte 2027"), "new folder"); ck(f._cur == at(f, "Projekte 2027"), "the new folder is selected");
	  right(f, "", "New folder"); type(f, "Projekte 2027\n"); ck(f._field == Files::F_NEW_DIR && f._warn, "the same name twice is refused"); k(f, Key::ESC); right(f, "", "New folder"); type(f, "\n"); ck(fs::is_directory(R + "New folder"), "the suggested name"); right(f, "", "New folder"); type(f, "\n"); ck(fs::is_directory(R + "New folder (2)"), "the next suggested name");
	  /* into it: the button, a text, writing, closing */
	  int i = at(f, "Projekte 2027"); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_ENTRY + i); h.t += 100; press(f, Files::ID_ENTRY + i); ck(string(f._dir.s) == "Home/Projekte 2027", "double click opens a folder"); shot(f, W + "/files-empty.ppm", 1200, 760, 1.2f);
	  press(f, Files::ID_NEW_FILE); type(f, "Ideen\n"); ck(fs::exists(R + "Projekte 2027/Ideen.txt"), "new text keeps its ending"); k(f, Key::ENTER); ck(f._edit, "Enter opens it"); shot(f, "", 1200, 760, 1.2f); type(f, "Hallo Welt\n\tEinkauf: \xc3\xa4pfel, \xd1\x85\xd0\xbb\xd1\x8f\xd0\xb1\nZeile 3"); k(f, Key::UP); k(f, Key::HOME); k(f, Key::DEL); k(f, Key::END); type(f, "!"); shot(f, W + "/files-text.ppm", 1200, 760, 1.2f); h.t += 1500; f.tick(); { auto v = slurp(R + "Projekte 2027/Ideen.txt"); ck(string(v.begin(), v.end()) == "Hallo Welt\nEinkauf: \xc3\xa4pfel, \xd1\x85\xd0\xbb\xd1\x8f\xd0\xb1!\nZeile 3", "the text is saved: " + string(v.begin(), v.end())); } press(f, Files::ID_CLOSE); ck(!f._edit, "closed");
	  /* rename: the ending stays */
	  ck(right(f, "Ideen.txt", "Rename"), "rename is offered"); type(f, "Plan\n"); ck(fs::exists(R + "Projekte 2027/Plan.txt") && !fs::exists(R + "Projekte 2027/Ideen.txt"), "renamed");
	  /* copy a folder with folders in it, piece by piece */
	  put("Projekte 2027/a/b/c/film.mkv", 1300000); put("Projekte 2027/a/zwei.bin", 524288); put("Projekte 2027/a/leer.txt", 0); fs::create_directories(R + "Projekte 2027/a/nichts"); k(f, Key::BACKSPACE); ck(string(f._dir.s) == "Home" && f._cur == at(f, "Projekte 2027"), "back up, the folder is selected");
	  right(f, "Projekte 2027", "Copy"); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_PLACE + 1); right(f, "", "Paste"); ck(f._work, "copying has started"); f._step(); f._step(); f._step(); f._step(); shot(f, W + "/files-copy.ppm", 1200, 760, 1.2f); run(f); ck(slurp(R + "Documents/Projekte 2027/a/b/c/film.mkv") == slurp(R + "Projekte 2027/a/b/c/film.mkv") && slurp(R + "Documents/Projekte 2027/a/zwei.bin") == slurp(R + "Projekte 2027/a/zwei.bin"), "the copy is the same"); ck(fs::is_directory(R + "Documents/Projekte 2027/a/nichts") && fs::exists(R + "Documents/Projekte 2027/a/leer.txt"), "empty ones too");
	  right(f, "", "Paste"); run(f); ck(fs::exists(R + "Documents/Projekte 2027 (2)/a/zwei.bin"), "a second copy gets another name"); k(f, Key::ESC); pick(f, "Projekte 2027"); k(f, Key::CHAR, true, false, 'c'); k(f, Key::ENTER); k(f, Key::CHAR, true, false, 'v'); ck(!f._work && f._warn, "not into itself"); k(f, Key::BACKSPACE);
	  /* the disk is full: no half file */
	  pick(f, "Projekte 2027"); k(f, Key::CHAR, true, false, 'c'); h.room = 700000; k(f, Key::CHAR, true, false, 'v'); run(f); ck(f._warn && !fs::exists(R + "Documents/Projekte 2027 (3)/a/b/c/film.mkv"), "disk full: " + string(f._msg.s)); h.room = 1l << 40;
	  /* move */
	  k(f, Key::ESC); k(f, Key::ESC); pick(f, "Projekte 2027 (2)"); k(f, Key::CHAR, true, false, 'x'); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_PLACE + 5); k(f, Key::CHAR, true, false, 'v'); ck(fs::exists(R + "Downloads/Projekte 2027 (2)/a/zwei.bin") && !fs::exists(R + "Documents/Projekte 2027 (2)"), "moved");
	  /* trash and back */
	  k(f, Key::DEL); ck(fs::exists(R + "Trash/Projekte 2027 (2)/a/zwei.bin"), "in the trash"); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_PLACE + 7); ck(f._n == 1, "the trash shows it"); ck(right(f, "Projekte 2027 (2)", "Put back"), "put back is offered"); ck(fs::exists(R + "Downloads/Projekte 2027 (2)/a/zwei.bin"), "back at its old place");
	  /* protected */
	  shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_PLACE); pick(f, "Music"); k(f, Key::DEL); ck(fs::exists(R + "Music") && f._warn, "Music stays"); ck(!right(f, "Music", "Rename"), "Music cannot be renamed"); ck(!right(f, "Music", "Move to trash"), "nor thrown away"); ck(fs::exists(R + "Music"), "it is still there");
	  k(f, Key::CHAR, true, false, 'a'); k(f, Key::DEL); ck(fs::exists(R + "Music") && fs::exists(R + "Trash/New folder") && !fs::exists(R + "New folder") && fs::exists(R + "Trash"), "select all and delete keeps the folders of HermOS");
	  /* empty the trash */
	  shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_PLACE + 7); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_EMPTY_TRASH); shot(f, W + "/files-ask.ppm", 1200, 760, 1.2f); press(f, Files::ID_NO); ck(!fs::is_empty(R + "Trash"), "Keep keeps"); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_EMPTY_TRASH); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_YES); run(f); ck(fs::is_empty(R + "Trash"), "the trash is empty"); ck(fs::exists(R + "Documents/Projekte 2027/Plan.txt"), "nothing else is gone");
	  /* many kinds of files, order, menu, list */
	  for (char const *n : { "Urlaub 2.mp4", "Urlaub 10.mp4", "Rechnung Dezember.pdf", "Lied.mp3", "Foto vom See.jpg", "backup.zip", "notizen.txt", "daten.bin", "Ein sehr langer Name der nicht in zwei Zeilen passt und deshalb gek\xc3\xbcrzt wird.txt" }) put(string("Downloads/") + n, 3500); fs::create_directories(R + "Downloads/Serien"); shot(f, "", 1200, 760, 1.2f); press(f, Files::ID_PLACE + 5); ck(at(f, "Urlaub 2.mp4") < at(f, "Urlaub 10.mp4") && f._e[0].dir, "numbers are sorted as numbers, folders first"); f.menu(Files::ID_ENTRY + at(f, "Lied.mp3"), 520, 200); shot(f, W + "/files-menu.ppm", 1200, 760, 1.2f, 560, 250); f._menu_open = false; f._do(Files::SHOW); shot(f, W + "/files-list.ppm", 1200, 760, 1.2f, 500, 200); pick(f, "Urlaub 10.mp4"); k(f, Key::ENTER); ck(h.opened == "lyra:Home/Downloads/Urlaub 10.mp4", "a film is given to Lira: " + h.opened); pick(f, "daten.bin"); k(f, Key::ENTER); ck(!f._edit && f._msg.n, "no garbage in the text editor");
	  h.refuse = true; right(f, "", "New folder"); type(f, "x\n"); ck(f._warn, "a refusal of the disk is shown"); k(f, Key::ESC); h.refuse = false; shot(f, "", 340, 260, 0.75f); shot(f, "", 2400, 1500, 2.2f); }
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
#ifdef WITH_PDF
	{ HP h; h.root = W + "/pdfhome/"; fs::create_directories(h.root + "Documents"); for (int i = 3; a[i]; i++) fs::copy_file(a[i], h.root + "Documents/" + fs::path(a[i]).filename().string());
	  fs::copy_file(W + "/home/Documents/HermOS ideas.pdf", h.root + "Documents/HermOS ideas.pdf"); { FILE *f = fopen((h.root + "Documents/broken.pdf").c_str(), "wb"); fputs("%PDF-1.4 nonsense", f); fclose(f); }
	  Notes n(h, F); auto pump = [&] (string f = "", float mx = -1, float my = -1) { for (int i = 0; i < 4; i++) { shot(n, i == 3 ? f : "", 1200, 760, 1.2f, mx, my); if (h.p.due) { h.p.due = false; n.pdf_answer(*h.p.a, h.p.n); } } };
	  auto pick = [&] (string f) { press(n, 7); shot(n, "", 1200, 760, 1.2f); for (int i = 0; i < n._files; i++) if (string(n._file[i].s) == "Documents/" + f) { press(n, 2000 + i); return; } ck(false, "file missing " + f); };
	  type(n, "Note"); shot(n, "", 1200, 760, 1.2f); pick("HermOS ideas.pdf"); pump(W + "/pdf1.ppm"); Pdf_view &v = n._view; ck(v.open && v.pages == 1 && v._chars > 200 && v._iw > 300, "pdf page shown");
	  auto at = [&] (int c, bool right) { return std::pair<float, float>(v._x0 + (right ? v._ch[c].x1 : v._ch[c].x0)*v._want/v._s, v._y0 + (v._ch[c].y0 + v._ch[c].y1)/2*v._want/v._s); };
	  auto [x0, y0] = at(0, false); auto [x1, y1] = at(11, true); n.click(200 + 12, x0, y0); n.drag(x1, y1); n.release(); k(n, Key::CHAR, true, false, 'c'); ck(string(n._clip, n._clip_n) == "HermOS ideas", "copied: " + string(n._clip, n._clip_n));
	  press(n, Pdf_view::ID_MARK); n.click(200 + 12, x0, y0); n.drag(x1, y1); n.release(); ck(v._marks == 1 && v._mk[0].kind == Hermos_pdf::HIGHLIGHT, "highlighted");
	  press(n, Pdf_view::ID_WRITE); shot(n, "", 1200, 760, 1.2f); press(n, Pdf_view::ID_COLOR + 1); n.click(212, v._area.x + 200, v._area.y + 370); type(n, "Grüße, Здравей!\nzweite Zeile"); ck(v._marks == 2 && v._typing, "written");
	  press(n, Pdf_view::ID_PEN); n.click(212, v._area.x + 420, v._area.y + 420); for (int i = 0; i < 60; i++) n.drag(v._area.x + 420 + float(i)*3, v._area.y + 420 + float(i % 12)*3); n.release(); ck(v._marks == 3, "drawn"); pump(W + "/pdf2.ppm");
	  press(n, Pdf_view::ID_BACK); ck(v.open, "unsaved marks: asks first"); press(n, Pdf_view::ID_SAVE); pump(); pump(W + "/pdf3.ppm"); ck(fs::exists(h.root + "Documents/HermOS ideas (edited).pdf") && string(v.path.s) == "Documents/HermOS ideas (edited).pdf" && v._marks == 0, string("saved: ") + n._msg.s + v.path.s); ck(slurp(h.root + "Documents/HermOS ideas.pdf") == slurp(W + "/home/Documents/HermOS ideas.pdf"), "the original is untouched");
	  press(n, Pdf_view::ID_FIND); type(n, "hermos\n"); pump(); ck(v._hits == 2 || v._hits == 1, "found " + std::to_string(v._hits)); press(n, Pdf_view::ID_BACK); ck(!v.open, "closed");
	  pick("broken.pdf"); pump(W + "/pdf4.ppm"); ck(v._broken, "broken file is said to be broken");
	  if (a[3]) { string f = fs::path(a[3]).filename().string(); pick(f); pump(); ck(v.pages > 3, "long pdf " + std::to_string(v.pages)); for (int i = 0; i < 5; i++) { k(n, Key::PGDN); pump(); } ck(v._ipage == 5, "page 6"); press(n, Pdf_view::ID_PLUS); press(n, Pdf_view::ID_PLUS); pump(W + "/pdf5.ppm");
	    for (int i = 0; i < 300; i++) { int const q = rand() % 12; if (q < 4) n.wheel(q < 2 ? -1 : 1); else if (q < 6) k(n, q == 4 ? Key::PGDN : Key::PGUP); else if (nh) { Ui::Hit c = hits[rand() % nh]; if (c.id != Pdf_view::ID_BACK && c.id < 1000 && c.id != 1 && c.id != 6 && c.id != Pdf_view::ID_SAVE) { n.click(c.id, c.r.x + float(rand() % 100)/100*c.r.w, c.r.y + float(rand() % 100)/100*c.r.h); if (rand() % 2) n.drag(float(rand() % 1000), float(rand() % 600)); n.release(); } } if (rand() % 3 == 0) type(n, "aж"); if (i % 6 == 0) pump(); }
	    h.p.dead = true; k(n, Key::ESC); k(n, Key::ESC); k(n, Key::HOME); for (int i = 0; i < 3; i++) { k(n, Key::PGDN); shot(n, "", 1200, 760, 1.2f); } h.t += 200000; n.tick(); ck(v._broken || !v._wait, "a dead Cell is noticed"); }
	}
#endif
#ifdef WITH_MEDIA
	{ HM h; h.root = W + "/media/"; fs::remove_all(h.root); fs::create_directories(h.root + "Videos"); fs::create_directories(h.root + "Music"); fs::current_path("/");
	  for (int i = 3; a[i]; i++) { string f = fs::path(a[i]).filename().string(); fs::copy_file(a[i], h.root + (Player::_kind(f.c_str()) == 1 ? "Videos/" : "Music/") + f); } { FILE *f = fopen((h.root + "Videos/aaa broken.mp4").c_str(), "wb"); fputs("nonsense nonsense", f); fclose(f); }
	  Player p(h); auto sh = [&] (string f = "", int w = 1200, int hh = 760, float mx = -1, float my = -1) { shot(p, f, w, hh, 1.2f, mx, my); };
	  auto go = [&] (int i) { p.click(Player::ID_FILE + i, 0, 0); }; int film = -1, song = -1; for (int i = 0; i < p._files; i++) { string n = p._file[i].path.s; if (n.find("Welcome") != string::npos) film = i; if (n.find("a.mp3") != string::npos) song = i; }
	  sh(W + "/ly0.ppm"); ck(film >= 0 && song >= 0, "files listed"); go(film); h.m.pass(5500, p); sh(W + "/ly1.ppm"); ck(p._shown != ~0u && p._length > 8000, "film runs"); long long const at = p._m->position(); ck(at > 5200 && at <= 5510, "clock " + std::to_string(at)); { auto *s = p._stream(); long long d = at - s->picture[p._shown % 4].pts_ms; ck(d >= -10 && d < 45, "picture and sound together, " + std::to_string(d) + " ms"); }
	  p.click(Player::ID_PLAY, 0, 0); h.m.pass(300, p); long long const q = p._m->position(); h.m.pass(1000, p); ck(p._m->position() == q, "pause holds"); k(p, Key::CHAR, false, false, ' '); h.m.pass(300, p); ck(p._m->position() > q, "goes on");
	  p.drag(0, 0); p.click(Player::ID_SEEK, p._bar.x + p._bar.w*0.25f, p._bar.y); p.release(); h.m.pass(400, p); long long const j = p._m->position(); ck(j > 2100 && j < 2800, "jump by the bar " + std::to_string(j));
	  ck(!p._lib, "a film takes the whole window"); sh("", 1600, 900); h.m.pass(800, p); h.m.pass(3200, p); sh(W + "/ly2.ppm", 1600, 900); ck(!p._controls, "the controls go away"); k(p, Key::ESC); ck(p._lib && p._playing, "Esc: the library, the film goes on"); sh(W + "/ly5.ppm"); k(p, Key::ESC); ck(!p._lib, "and back"); h.m.pass(12000, p); ck(p._ended, "the film ends"); sh();
	  p._stop(); p.open_file(p._file[song].path.s + 1); ck(p._now == song && p._playing && p._tab == 1, "Files gives a song to Lira"); p.open_file("Videos/../secret"); ck(p._now == song && p._warn, "Lira opens nothing it does not see"); go(song); h.m.loud = 0; h.m.pass(3000, p); ck(h.m.loud > 10, "sound is heard"); sh(W + "/ly3.ppm"); p.click(Player::ID_MUTE, 0, 0); h.m.pass(300, p); h.m.loud = 0; h.m.pass(500, p); ck(h.m.loud < 0.01, "mute");
	  for (int i = 0; i < p._files; i++) if (string(p._file[i].path.s).find("broken") != string::npos) { go(i); break; }
	  h.m.pass(200, p); sh(W + "/ly4.ppm"); ck(!p._open && p._say.n, string("broken: ") + p._say.s);
	  go(film); h.m.dead = true; h.m.pass(16000, p); ck(!p._open && !h.m.e, "a dead Cell is noticed"); h.m.dead = false;
	  srand(3); for (int i = 0; i < 400; i++) { if (nh) { Ui::Hit c = hits[rand() % nh]; p.click(c.id, c.r.x + float(rand() % 100)/100*c.r.w, c.r.y); if (rand() % 2) p.drag(float(rand() % 900), 10); p.release(); } h.m.pass(60, p); sh("", 700 + rand() % 900, 500 + rand() % 500); } }
	/* the own list, shuffle and repeat, going on where a film was stopped, subtitles */
	{ HM h; h.root = W + "/lyra2/"; fs::remove_all(h.root); fs::create_directories(h.root + "Videos"); fs::create_directories(h.root + "Music"); fs::current_path("/"); string filmf, songf;
	  for (int i = 3; a[i]; i++) { string f = a[i]; if (f.find("long") != string::npos) filmf = f; if (f.find(".mp3") != string::npos) songf = f; }
	  auto put = [&] (string n, string const &b) { FILE *f = fopen((h.root + n).c_str(), "wb"); fwrite(b.data(), 1, b.size(), f); fclose(f); };
	  fs::copy_file(filmf, h.root + "Videos/Film.mp4"); for (char const *n : { "1.mp3", "2.mp3", "3.mp3" }) fs::copy_file(songf, h.root + "Music/" + n);
	  put("Videos/Film.bg.srt", "1\r\n00:00:05,000 --> 00:00:09,500\r\n<i>\xc4\xee\xe1\xfa\xf0 \xe4\xe5\xed,</i>\r\n\xcc\xee\xed \xc0\xec\xe8!\r\n\r\n2\r\n00:04:00,000 --> 00:04:20,000\r\n\xca\xf0\xe0\xe9\r\n");
	  auto id = [&] (Player &p, char const *n) { for (int i = 0; i < p._files; i++) if (string(p._file[i].path.s).find(n) != string::npos) return i; return -1; };
	  { Player p(h); auto sh = [&] (string f = "", int w = 1300, int hh = 760) { shot(p, f, w, hh, 1.2f, -1, -1); }; int const f = id(p, "Film"), s1 = id(p, "1.mp3"), s3 = id(p, "3.mp3");
	    p.click(Player::ID_FILE + f, 0, 0); ck(p._subs.count == 2, "subtitles found " + std::to_string(p._subs.count)); ck(p._subs.at(6000) && string(p._subs.at(6000)->text, p._subs.at(6000)->len) == "Добър ден,\nМон Ами!", "Bulgarian letters of old files"); ck(!p._subs.at(4000) && !p._subs.at(9600), "only in their time");
	    h.m.pass(6000, p); sh(W + "/ls1.ppm"); p._jump(200000); h.m.pass(1500, p); p.close();
	    p.click(Player::ID_LIST + s3, 0, 0); p.click(Player::ID_LIST + s1, 0, 0); p.click(Player::ID_LIST + f, 0, 0); p.click(Player::ID_TAB + 2, 0, 0); sh(W + "/ls2.ppm"); ck(p._listed == 3, "own list"); }
	  { Player p(h); int const f = id(p, "Film"), s1 = id(p, "1.mp3"), s2 = id(p, "2.mp3"), s3 = id(p, "3.mp3"); ck(p._listed == 3 && p._file[s3].mine == 1 && p._file[s1].mine == 2 && p._file[f].mine == 3, "the list is there after a restart, in its order"); ck(p._file[f].seen > 199000 && p._file[f].seen < 203000, "the film knows its place " + std::to_string(p._file[f].seen));
	    p.click(Player::ID_FILE + f, 0, 0); h.m.pass(1500, p); ck(p._m->position() > 199000, "it goes on there " + std::to_string(p._m->position())); shot(p, W + "/ls3.ppm", 1300, 760, 1.2f, -1, -1); k(p, Key::HOME); h.m.pass(500, p); ck(p._m->position() < 2000, "or from the beginning");
	    p.click(Player::ID_TAB + 2, 0, 0); p.click(Player::ID_FILE + s3, 0, 0); h.m.pass(200, p); p._skip(1, true); ck(p._now == s1, "own list: next"); p._skip(1, true); ck(p._now == f, "and next"); p._skip(1, true); ck(p._now == f, "stops at its end"); p.click(Player::ID_REPEAT, 0, 0); p._skip(1, true); ck(p._now == s3, "repeat: begins again"); p.click(Player::ID_REPEAT, 0, 0); p._skip(1, true); ck(p._now == s3, "repeat this one"); p.click(Player::ID_REPEAT, 0, 0);
	    p.click(Player::ID_TAB + 1, 0, 0); p.click(Player::ID_FILE + s2, 0, 0); p.click(Player::ID_SHUFFLE, 0, 0); bool one = false, three = false, two = false; for (int i = 0; i < 60; i++) { int const w = p._now; h.t += 7; p._skip(1, true); one |= p._now == s1; three |= p._now == s3; two |= p._now == w || p._file[p._now].film; } ck(one && three && !two, "shuffle: all of them, never the same twice, no films"); p.click(Player::ID_LIST + s1, 0, 0); ck(p._listed == 2 && p._file[f].mine == 2, "out of the list"); p._stop(); }
	  { for (char const *n : { "Under the lake.mp4", "Winter in the Rhodope.mkv", "Old Plovdiv.mp4", "Летен ден.mp4", "Harbour at night.webm", "The clockmaker.mp4", "Snow on the pass.mp4" }) put(string("Videos/") + n, "x"); for (char const *n : { "Morning train.mp3", "Две очи.flac", "Blue hour.ogg", "Nestinari.mp3" }) put(string("Music/") + n, "x");
	    Player p(h); auto sh = [&] (string f, float mx = -1, float my = -1) { shot(p, f, 1500, 960, 1.6f, mx, my); }; sh(W + "/n1.ppm", 420, 400); p.click(Player::ID_TAB + 1, 0, 0); p.click(Player::ID_FILE + id(p, "2.mp3"), 0, 0); h.m.pass(1200, p); sh(W + "/n2.ppm", 300, 300); k(p, Key::ESC); h.m.pass(300, p); sh(W + "/n3.ppm");
	    p.click(Player::ID_TAB, 0, 0); p.click(Player::ID_FILE + id(p, "Film"), 0, 0); h.m.pass(900, p); k(p, Key::HOME); h.m.pass(6000, p); sh(W + "/n4.ppm", 500, 498); p._stop(); }
	  srand(5); { std::vector<char> b(200000); for (int i = 0; i < 300; i++) { size_t n = size_t(rand() % 3000); for (size_t j = 0; j < n; j++) b[j] = "0123456789:,.-> \n<i{\\\xc3\xe0" "Abc"[rand() % 27]; put("Videos/x.srt", string(b.data(), n)); Subtitles q; q.load(h, "Videos/x.srt"); for (int m = 0; m < 5; m++) q.at(rand()); } }
	}
	/* against the real services, with the helpers of lyra_online running: ONLINE=<folder they work in> */
	if (char const *dir = getenv("ONLINE")) { HM h; h.root = string(dir) + "/"; fs::current_path("/"); Player p(h);
	  auto sh = [&] (string f = "", float mx = -1, float my = -1) { shot(p, f, 1500, 960, 1.6f, mx, my); }; auto real = [&] (int ms) { for (int t = 0; t < ms; t += 20) { h.m.pass(20, p); usleep(20000); } };
	  auto until = [&] (int ms, auto const &f) { for (int t = 0; t < ms && !f(); t += 100) real(100); return f(); }; auto type = [&] (char const *t) { for (; *t; t++) k(p, Key::CHAR, false, false, unsigned(*t)); };
	  sh(W + "/o0.ppm"); p.click(Player::ID_TAB + 3, 0, 0); sh(W + "/o1.ppm"); p.click(Player::ID_SEARCH, 0, 0); type("big buck bunny"); sh(W + "/o2.ppm"); k(p, Key::ENTER); sh(W + "/o3.ppm"); ck(p._wfind == 1 && p._tab == 3, "Enter searches online");
	  ck(until(30000, [&] { return p._hits > 0; }), string("a list comes: ") + p._wsay.s); ck(until(30000, [&] { return !p._wfind; }), "the pictures come"); int pics = 0; for (int i = 0; i < p._hits; i++) pics += p._hit[i].there; printf("online: %d hits, %d pictures\n", p._hits, pics); ck(pics > p._hits/2, "most have a picture"); sh(W + "/o4.ppm", 500, 300);
	  int c = 0; while (c < p._hits && p._hit[c].sec < 100) c++; p.click(Player::ID_HIT + c, 0, 0); real(300); sh(W + "/o5.ppm"); uint64_t const t0 = h.t; ck(until(40000, [&] { return p._now == Player::WEB && p._shown != ~0u; }), string("it plays: ") + p._wsay.s); printf("online: first picture after %.1f s, %lld of %lld bytes\n", double(h.t - t0)/1000, p._whave, p._wsize); real(3000); ck(p._m->position() > 2000, "and goes on"); p._moved = h.t; p._controls = true; sh(W + "/o6.ppm");
	  p._jump(p._length/2); real(2500); printf("online: at %lld of %lld ms\n", (long long)p._m->position(), p._length); ck(p._m->position() > 2000 && p._shown != ~0u, "jump");
	  p.click(Player::ID_KEEP, 0, 0); ck(until(60000, [&] { return p._wkept; }), "kept"); int own = 0; for (int i = 0; i < p._files; i++) own += p._file[i].film; printf("online: kept as %s\n", p._file[Player::WEB].path.s); ck(own == 1, "it is in the own films now"); real(1000); ck(p._open && p._playing, "and plays on"); k(p, Key::ESC); sh(W + "/o7.ppm");
	  p.click(Player::ID_WMUSIC, 0, 0); k(p, Key::CHAR, false, false, '/'); k(p, Key::BACKSPACE, true); type("jazz"); k(p, Key::ENTER); ck(until(30000, [&] { return p._hits > 0 && !p._wfind; }), "music list"); sh(W + "/o8.ppm");
	  c = 0; while (c < p._hits && strcmp(p._hit[c].where.s, "Internet Archive")) c++; p.click(Player::ID_HIT + c, 0, 0); ck(until(40000, [&] { return p._now == Player::WEB && p._m->position() > 1500; }), string("music plays: ") + p._wsay.s); p._lib = false; sh(W + "/o9.ppm"); p._lib = true; p.click(Player::ID_MORE, 0, 0); ck(until(30000, [&] { return p._hits > 24; }), "more"); printf("online: %d hits with the second page\n", p._hits); p._q.clear(); p.click(Player::ID_TAB, 0, 0); k(p, Key::CHAR, false, false, '/'); type("bunny"); sh(W + "/oa.ppm"); p._stop(); }
#endif
	printf(bad ? "%d wrong\n" : "apps: all right\n", bad); return bad != 0;
}
