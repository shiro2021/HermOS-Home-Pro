/*
 * Host preview of the HermOS desktop scene.
 *
 *   g++ -O2 -std=c++17 -DHERMOS_HOST -I<desktop_builder> -I<desktop_builder>/vendor/stb \
 *       scene_preview.cc -o scene_preview
 *   ./scene_preview <assets-dir> <fonts-dir> <out.ppm> [width height]
 *
 * Runs the very same Scene::render() that desktop_builder runs on Genode and
 * writes the frame as a PPM, so the layout can be diffed against the design
 * reference without booting an image.
 */
#ifndef HERMOS_HOST
#define HERMOS_HOST
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stb_image.h>
#include "scene.h"
#include <time.h>
#include <hermos_hw/inventory.h>   /* -I repos/hermos/include, for HERMOS_PREVIEW_HARDWARE */

static unsigned char *slurp(char const *path, size_t *n)
{
	FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
	fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
	unsigned char *b = (unsigned char *)malloc(*n); if (fread(b, 1, *n, f) != *n) exit(1); fclose(f); return b;
}
static Scene::Image load_img(char const *dir, char const *name)
{
	char p[512]; snprintf(p, sizeof p, "%s/%s", dir, name);
	size_t n; unsigned char *b = slurp(p, &n); int w, h, c;
	unsigned char *px = stbi_load_from_memory(b, (int)n, &w, &h, &c, 4);
	if (!px) { fprintf(stderr, "decode %s failed\n", p); exit(1); }
	return { px, w, h };
}

int main(int argc, char **argv)
{
	if (argc < 4) { fprintf(stderr, "usage: %s assets fonts out.ppm [w h] [left=1] [bottom=0]\n", argv[0]); return 2; }
	int const W = argc > 5 ? atoi(argv[4]) : 1536, H = argc > 5 ? atoi(argv[5]) : 1024;
	static Scene::Fonts fonts; static Scene::Assets assets; static Scene::State st; static Scene::Hits hits;
	char p[512]; size_t n;
	snprintf(p, sizeof p, "%s/Inter-Regular.ttf", argv[2]);  fonts.reg.load(slurp(p, &n));
	snprintf(p, sizeof p, "%s/Inter-Medium.ttf", argv[2]);   fonts.med.load(slurp(p, &n));
	snprintf(p, sizeof p, "%s/Inter-SemiBold.ttf", argv[2]); fonts.semi.load(slurp(p, &n));
	assets.wall = load_img(argv[1], "wallpaper.png"); assets.compass = load_img(argv[1], "compass.png");
	assets.app_icons = load_img(argv[1], "app_icons.png");

	st.cw = W; st.ch = H;
	float const k = Scene::minf(W / Scene::DW, H / Scene::DH);
	float const ox = (W - Scene::DW * k) * 0.5f, oy = (H - Scene::DH * k) * 0.5f;
	static float const d[6][4] = { { 22, 555, 505, 245 }, { 555, 560, 450, 241 }, { 1065, 562, 450, 241 },
	                               { 12, 815, 565, 206 }, { 604, 815, 372, 204 }, { 1001, 814, 511, 207 } };
	for (int i = 0; i < 6; ++i) st.win[i] = { ox + d[i][0] * k, oy + d[i][1] * k, d[i][2] * k, d[i][3] * k };
	/* sample values, only for looking at the layout; the OS fills these at runtime */
	auto setstr = [](char *d, size_t n, char const *v) { snprintf(d, n, "%s", v); };
	setstr(st.sys.version, sizeof st.sys.version, "HermOS V5 Beta (Genode 26.08)");
	setstr(st.sys.kernel,  sizeof st.sys.kernel,  "NOVA x86_64");
	setstr(st.sys.uptime,  sizeof st.sys.uptime,  "12 min");
	setstr(st.sys.memory,  sizeof st.sys.memory,  "Desktop 41 of 96 MiB");
	setstr(st.sys.cpu,     sizeof st.sys.cpu,     "4 CPUs, family 6 model 0xbe, 2.9 GHz");
	setstr(st.sys.graphics,sizeof st.sys.graphics,"1536x1024, 32 bpp (UEFI)");
	setstr(st.sys.storage, sizeof st.sys.storage, "QEMU NVMe Ctrl, 8 GB");
	st.payload_ok = true;
	{ struct { char const *n; int k; bool second; } t[] = { {"Files",0,false},{"Notes",7,false},{"Calendar",8,false},{"Clock",9,false},{"Calculator",10,false},{"Lyra",11,false},{"Iris",6,false},{"Terminal",1,false},{"MyKee",12,true} };
	  for (auto &e : t) { auto &i = st.top[st.top_count++]; setstr(i.name, sizeof i.name, e.n); i.kind = e.k; i.second_row = e.second; i.running = e.second; i.held = false; }
	  /* HERMOS_PREVIEW_LOOK=5,1: colour and wallpaper of look.h */
	  if (getenv("HERMOS_PREVIEW_LOOK")) { Look::Choice c; c.read(getenv("HERMOS_PREVIEW_LOOK")); auto &q = Look::colours[c.colour]; st.ink.accent = { q.r, q.g, q.b, 1.0f }; assets.wall_kind = c.wall; }
	  /* HERMOS_PREVIEW_MENU=1: the open HermOS menu */
	  st.menu_open = getenv("HERMOS_PREVIEW_MENU"); st.menu_hover = 5;
	  struct { char const *n; int k, w; bool o, f; } b[] = { {"Welcome",-1,0,true,false},{"System",-1,1,true,true},{"Terminal",1,2,true,false},{"Lyra",11,3,false,false},{"A very long name of a film",11,4,false,false} };
	  for (auto &e : b) { auto &i = st.bar[st.bar_count++]; setstr(i.name, sizeof i.name, e.n); i.kind = e.k; i.win = e.w; i.open = e.o; i.front = e.f; i.held = false; } }
	struct { char const *n, *sub; int kind; bool act; int slot; } demo[] = {
		{ "Hermes Agent", "Ready", 3, true, -1 }, { "Terminal", "Running", 1, true, 2 },
		{ "Files", "Ready", 0, false, -1 }, { "Terminal", "Ready", 1, false, -1 }, { "Install HermOS", "Live session", 2, false, -1 } };
	for (auto &d : demo) { auto &a = st.apps[st.app_count++]; setstr(a.name, sizeof a.name, d.n); setstr(a.sub, sizeof a.sub, d.sub); a.kind = d.kind; a.active = d.act; a.slot = d.slot; }
	for (int i = 2; i < 6; ++i) st.win_open[i] = false;
	/* HERMOS_PREVIEW_HARDWARE=1: the System Cell's Hardware page, filled by the real classification
	 * core (hermos_hw/inventory.h) from the device set of a QEMU q35 machine with a USB tablet and an
	 * Intel Bluetooth dongle. "held" = what the platform/USB reports would say with HermOS's drivers. */
	/* HERMOS_PREVIEW_PAGE=storage: a generic System page (layout check, sample values) */
	if (getenv("HERMOS_PREVIEW_PAGE")) {
		st.sys_page = 2; st.active_win = 1;
		for (int oi = 0, j = 0; oi < 6; ++oi) if (oi != 1) st.order[j++] = oi; st.order[5] = 1;
		auto &pg = st.page;
		setstr(pg.title, sizeof pg.title, "Storage");
		setstr(pg.intro, sizeof pg.intro, "Disks the storage drivers report, and where HermOS keeps your files.");
		auto row = [&] (char const *k, char const *v, bool w) { auto &r = pg.rows[pg.row_count++]; setstr(r.k, sizeof r.k, k); setstr(r.v, sizeof r.v, v); r.warn = w; };
		row("G537N 512G", "NVMe, 477 GB, 4 partition(s): BIOSBOOT, GRUB2, GENODE, HERMOS-DATA", false);
		row("Your files (/home)", "nvme0 partition 4, 470 GB (ext2)", false);
		row("Example warning", "in memory only: no HermOS data partition found (lost at power-off)", true);
		setstr(pg.note1, sizeof pg.note1, "Install HermOS (Agents > Install HermOS) to keep files on a disk.");
	}
	/* HERMOS_PREVIEW_NETWORK=1: the Network page with sample networks (layout + row hit-rect check) */
	if (getenv("HERMOS_PREVIEW_NETWORK")) {
		st.sys_page = 3; st.active_win = 1;
		for (int oi = 0, j = 0; oi < 6; ++oi) if (oi != 1) st.order[j++] = oi; st.order[5] = 1;
		auto &pg = st.page; pg = Scene::SysPage();
		setstr(pg.title, sizeof pg.title, "Network");
		setstr(pg.intro, sizeof pg.intro, "Cable or Wi-Fi: whichever has a connection gives HermOS its internet address.");
		auto row = [&] (char const *k, char const *v, bool w, bool link) { auto &r = pg.rows[pg.row_count++]; setstr(r.k, sizeof r.k, k); setstr(r.v, sizeof r.v, v); r.warn = w; r.link = link; };
		row("Internet", "connected, address 192.168.1.23/24, gateway 192.168.1.1, DNS 192.168.1.1", false, false);
		row("Cable", "no cable plugged in", true, false);
		row("Wi-Fi", "connected to Home   (click to disconnect)", false, true);
		row("Home", "strong signal, WPA2   connected", false, false);
		row("Neighbour-5G", "good signal, WPA3   click, then type the passphrase", false, true);
		row("Cafe Guest", "weak signal, open   click to connect", false, true);
		setstr(pg.note1, sizeof pg.note1, "Passphrase for Neighbour-5G: ********_");
		setstr(pg.note2, sizeof pg.note2, "Type it (8 to 63 characters), Enter connects, Esc cancels. Kept in memory only.");
	}
	/* HERMOS_PREVIEW_SOUND="4,3,...": System > Sound, over the whole screen, a slider held; also how long one drag step takes */
	if (getenv("HERMOS_PREVIEW_SOUND")) {
		st.sys_page = 5; st.active_win = 1; st.sound.works = true; st.sound.volume = 70; st.sound.eq.read(getenv("HERMOS_PREVIEW_SOUND")); st.sound.held = 5;
		setstr(st.sound.device, sizeof st.sound.device, "Intel audio"); setstr(st.page.note1, sizeof st.page.note1, "For everything you hear, with headphones too. Kept on this computer's disk.");
		for (int oi = 0, j = 0; oi < 6; ++oi) if (oi != 1) st.order[j++] = oi; st.order[5] = 1;
		if (getenv("HERMOS_PREVIEW_BIG")) st.win[1] = { 0, 118, float(W) - 60, float(H) - 118 - 46 };
	}
	if (getenv("HERMOS_PREVIEW_HARDWARE")) {
		using namespace Hermos::Hw;
		st.sys_page = 1; st.hw_enabled = st.hw_known = true; st.active_win = 1;
		for (int oi = 0, j = 0; oi < 6; ++oi) if (oi != 1) st.order[j++] = oi; st.order[5] = 1;
		unsigned working = 0, found = 0, none = 0;
		auto add = [&] (Kind const &k, unsigned vendor, char const *product, bool held) {
			if (k.category == Category::IGNORED) return;
			State const s_ = state_of(k, held);
			working += s_ == State::WORKING; found += s_ == State::NOT_STARTED; none += s_ == State::NO_DRIVER;
			st.hw_total++;
			if (st.hw_count >= Scene::MAX_HW_ENTRIES) return;
			Scene::HwEntry &e = st.hw[st.hw_count++];
			display_name(e.name, sizeof e.name, vendor, k, product);
			setstr(e.category, sizeof e.category, category_label(k.category));
			setstr(e.state, sizeof e.state, state_label(s_));
		};
		struct { unsigned v; unsigned long cls; bool held; } pci[] = {
			{ 0x8086, 0x060000, false }, { 0x1234, 0x030000, true }, { 0x8086, 0x010601, true },
			{ 0x8086, 0x020000, true },  { 0x1b36, 0x0c0330, true }, { 0x8086, 0x040300, false } };
		Usb_iface const tablet[] = { { 0x03, 0x00, 0x00 } }, bt[] = { { 0xe0, 0x01, 0x01 } };
		if (strcmp(getenv("HERMOS_PREVIEW_HARDWARE"), "laptop") == 0) {
			/* about what the ACEMAGIC N97 reports (14 devices): checks the two-column layout */
			struct { unsigned v; unsigned long cls; bool held; } lp[] = {
				{ 0x8086, 0x030000, true }, { 0x8086, 0x010601, true }, { 0x8086, 0x010802, true },
				{ 0x10ec, 0x028000, false }, { 0x8086, 0x040300, false }, { 0x8086, 0x0c8000, false },
				{ 0x8086, 0x0c8000, false }, { 0x8086, 0x0c8000, false }, { 0x8086, 0x0c0330, true },
				{ 0x8086, 0x078000, false } };
			for (auto &d : lp) add(pci_kind(d.cls), d.v, nullptr, d.held);
			Usb_iface const cam[] = { { 0x0e, 0x01, 0x00 } }, mouse[] = { { 0x03, 0x01, 0x02 } }, crw[] = { { 0x08, 0x06, 0x50 } };
			add(usb_kind(0xef, cam, 1), 0x0c45, "HD WebCam", false);
			add(usb_kind(0xe0, bt, 1), 0x0bda, "Bluetooth Radio", false);
			add(usb_kind(0x00, crw, 1), 0x0bda, "USB2.0-CRW", false);
			add(usb_kind(0x00, mouse, 1), 0x046d, "USB Optical Mouse", true);
		} else {
			for (auto &d : pci) add(pci_kind(d.cls), d.v, nullptr, d.held);
			add(usb_kind(0x00, tablet, 1), 0x0627, "QEMU USB Tablet", true);
			add(usb_kind(0xe0, bt, 1), 0x8087, nullptr, false);
		}
		snprintf(st.hw_summary, sizeof st.hw_summary, "%u working, %u found but not started, %u without a HermOS driver",
		         working, found, none);
	}
	/* HERMOS_PREVIEW_CELL=picture.ppm [HERMOS_PREVIEW_CELL_RECT=x,y,w,h]: a program in Cell 2 */
	static unsigned char *cell_px = nullptr; static int cell_w = 0, cell_h = 0;
	if (getenv("HERMOS_PREVIEW_CELL")) {
		size_t cn; unsigned char *b = slurp(getenv("HERMOS_PREVIEW_CELL"), &cn); int at = 0; sscanf((char *)b, "P6 %d %d 255%n", &cell_w, &cell_h, &at); cell_px = b + at + 1;
		float x = 380, y = 110, w = 1000, h = 700; if (getenv("HERMOS_PREVIEW_CELL_RECT")) sscanf(getenv("HERMOS_PREVIEW_CELL_RECT"), "%f,%f,%f,%f", &x, &y, &w, &h);
		st.win[2] = { x, y, w, h }; st.win_open[2] = st.win_hosted[2] = st.win_app[2] = true; st.active_win = 2; st.order[2] = 5; st.order[5] = 2; setstr(st.apps[1].name, sizeof st.apps[1].name, "Files");
		st.win_held[2] = getenv("HERMOS_PREVIEW_HELD") != nullptr;
	}
	if (argc > 6) { st.left.pinned = atoi(argv[6]) != 0; st.left.t = st.left.pinned ? 1.0f : 0.0f; }
	if (argc > 7) { st.bottom.pinned = false; st.bottom.mode = atoi(argv[7]) ? Scene::Visibility::AlwaysVisible : Scene::Visibility::Hidden; st.bottom.t = atoi(argv[7]) ? 1.0f : 0.0f; }
	else st.bottom.t = 1.0f;

	static uint32_t *buf; buf = (uint32_t *)calloc((size_t)W * H, 4);
	Scene::Canvas c { buf, W, H };
	if (getenv("HERMOS_PREVIEW_SOUND")) {
		static Scene::Canvas b { new uint32_t[size_t(W) * size_t(H)], W, H }; auto t = [] { timespec q; clock_gettime(CLOCK_MONOTONIC, &q); return q.tv_sec * 1e3 + q.tv_nsec / 1e6; };
		assets.wall_cap = size_t(W) * size_t(H); assets.wall_cache = new uint32_t[assets.wall_cap];
		Scene::render_base(b, fonts, assets, st, hits); double const t0 = t(); Scene::render_base(b, fonts, assets, st, hits); double const t1 = t();
		static Scene::Canvas d { new uint32_t[size_t(W) * size_t(H)], W, H }; memcpy(d.px, b.px, size_t(W) * size_t(H) * 4);
		Scene::Rect const r = Scene::system_page_rect(st.win[1]); d.cx0 = int(r.x); d.cy0 = int(r.y); d.cx1 = int(r.x + r.w) + 1; d.cy1 = int(r.y + r.h) + 1;
		double const t2 = t(); Scene::render_base(d, fonts, assets, st, hits); double const t3 = t();
		fprintf(stderr, "whole picture %.0f ms, only the page %.0f ms, same picture: %s\n", t1 - t0, t3 - t2, memcmp(b.px, d.px, size_t(W) * size_t(H) * 4) ? "NO" : "yes");
		int n = 0, big = 0, ax = 9999, ay = 9999, bx = 0, by = 0; for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { uint32_t p = b.px[y*W+x], q = d.px[y*W+x]; if (p != q) { ++n; int m = 0; for (int s = 0; s < 24; s += 8) { int v = int(p >> s & 255) - int(q >> s & 255); v = v < 0 ? -v : v; m = v > m ? v : m; } big = m > big ? m : big; ax = x < ax ? x : ax; ay = y < ay ? y : ay; bx = x > bx ? x : bx; by = y > by ? y : by; } }
		fprintf(stderr, "%d points differ by at most %d, in %d,%d..%d,%d\n", n, big, ax, ay, bx, by);
	}
	if (getenv("HERMOS_PREVIEW_BENCH")) {
		auto now = [] { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6; };
		static uint32_t cachebuf[1920 * 1200]; assets.wall_cache = cachebuf; assets.wall_cap = 1920 * 1200;
		double t0 = now(); for (int i = 0; i < 10; ++i) Scene::render_base(c, fonts, assets, st, hits);
		double t1 = now(); for (int i = 0; i < 10; ++i) Scene::render_top(c, fonts, assets, st, [] (void *, int) { }, nullptr);
		double t2 = now(); for (int i = 0; i < 10; ++i) Scene::render_panels(c, fonts, assets, st, hits);
		double t3 = now();
		{ double w0 = now(); Scene::Ctx g = Scene::make_ctx(c, fonts, assets); for (int i = 0; i < 10; ++i) Scene::draw_wallpaper(g);
		  double w1 = now(); for (int i = 0; i < 10; ++i) Scene::draw_header(g);
		  double w2 = now(); for (int i = 0; i < 10; ++i) Scene::draw_greeting_search(g, st);
		  double w3 = now();
		  for (int i = 0; i < 6; ++i) if (st.win_open[i]) { double a0 = now(); for (int k = 0; k < 10; ++k) Scene::draw_window(g, i, st.win[i], i == st.active_win, st.win_hosted[i], st); fprintf(stderr, "window %d: %.1f ms (%.0fx%.0f)\n", i, (now()-a0)/10, st.win[i].w * g.k, st.win[i].h * g.k); }
		  { double a0 = now(); for (int k = 0; k < 10; ++k) { Scene::WinGeom wg { st.win[0].x, st.win[0].y, st.win[0].w, st.win[0].h, 1 }; Scene::window_frame(g, wg, true, false, st.frame); } fprintf(stderr, "frame only (win 0): %.1f ms\n", (now()-a0)/10); }
		  fprintf(stderr, "wallpaper %.1f ms, header %.1f ms, greeting %.1f ms\n", (w1-w0)/10, (w2-w1)/10, (w3-w2)/10); }
		fprintf(stderr, "per frame: base %.1f ms, top %.1f ms, panels %.1f ms\n", (t1-t0)/10, (t2-t1)/10, (t3-t2)/10);
	}
	/* like the desktop: the program inside, the band up to the frame in its colour */
	struct Blit { uint32_t *buf; int W, H; unsigned char *px; int w, h; Scene::WinRect r; } bl { buf, W, H, cell_px, cell_w, cell_h, st.win[2] };
	if (cell_px) { st.right.pinned = true; st.right.t = 1.0f; }
	Scene::render_base(c, fonts, assets, st, hits);
	Scene::render_top(c, fonts, assets, st, [] (void *p, int i) {
		Blit &b = *(Blit *)p; if (i != 2 || !b.px) return;
		int const x0 = int(b.r.x), y0 = int(b.r.y), w = int(b.r.w), h = int(b.r.h), c0 = int(Scene::win_corner(b.r.w, b.r.h)), side = c0 + 20 - 38 > 14 ? c0 + 20 - 38 : 14;
		int const l = x0 + side, t = y0 + 38, r = x0 + w - side, e = y0 + h - 38;
		for (int y = t; y < y0 + h - 14; ++y) {
			int const d = y - y0 < y0 + h - 1 - y ? y - y0 : y0 + h - 1 - y, ins = c0 + 14 - d > 14 ? c0 + 14 - d : 14;
			for (int x = x0 + ins; x < x0 + w - ins; ++x) {
				if (x < 0 || y < 0 || x >= b.W || y >= b.H) continue;
				int u = x < l ? 2 : x >= r ? r - l - 3 : x - l, v = y >= e ? e - t - 3 : y - t; if (u >= b.w) u = b.w - 1; if (v >= b.h) v = b.h - 1; if (x < l || x >= r) v = 2;
				unsigned char const *q = b.px + (v * b.w + u) * 3; b.buf[y * b.W + x] = uint32_t(q[0]) << 16 | uint32_t(q[1]) << 8 | q[2];
			}
		} }, &bl);
	Scene::render_panels(c, fonts, assets, st, hits);
	/* outline the Network page's clickable row rects: they must sit on the drawn rows */
	if (getenv("HERMOS_PREVIEW_NETWORK"))
		for (int i = 0; i < st.page.row_count; ++i) {
			Scene::Rect const r = Scene::system_row_rect(st.win[1], i);
			for (int x = int(r.x); x < int(r.x + r.w); ++x) for (int y : (int[2]){ int(r.y), int(r.y + r.h) - 1 })
				if (x >= 0 && x < W && y >= 0 && y < H) buf[y * W + x] = 0x00ff40;
		}

	FILE *o = fopen(argv[3], "wb"); fprintf(o, "P6\n%d %d\n255\n", W, H);
	for (int i = 0; i < W * H; ++i) { unsigned char rgb[3] = { (unsigned char)(buf[i] >> 16), (unsigned char)(buf[i] >> 8), (unsigned char)buf[i] }; fwrite(rgb, 1, 3, o); }
	fclose(o); return 0;
}
