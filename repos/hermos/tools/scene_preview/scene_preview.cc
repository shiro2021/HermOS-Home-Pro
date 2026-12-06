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
	assets.hydro_thumb = load_img(argv[1], "hydro_thumb.png"); assets.hydro_big = load_img(argv[1], "hydro_big.png");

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
	struct { char const *n, *sub; int kind; bool act; int slot; } demo[] = {
		{ "Hermes Agent", "Ready", 3, true, -1 }, { "Terminal", "Running", 1, true, 2 },
		{ "Files", "Ready", 0, false, -1 }, { "Terminal", "Ready", 1, false, -1 }, { "Install HermOS", "Live session", 2, false, -1 } };
	for (auto &d : demo) { auto &a = st.apps[st.app_count++]; setstr(a.name, sizeof a.name, d.n); setstr(a.sub, sizeof a.sub, d.sub); a.kind = d.kind; a.active = d.act; a.slot = d.slot; }
	for (int i = 3; i < 6; ++i) st.win_open[i] = false;
	/* HERMOS_PREVIEW_HARDWARE=1: the System Cell's Hardware page, filled by the real classification
	 * core (hermos_hw/inventory.h) from the device set of a QEMU q35 machine with a USB tablet and an
	 * Intel Bluetooth dongle. "held" = what the platform/USB reports would say with HermOS's drivers. */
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
		for (auto &d : pci) add(pci_kind(d.cls), d.v, nullptr, d.held);
		Usb_iface const tablet[] = { { 0x03, 0x00, 0x00 } }, bt[] = { { 0xe0, 0x01, 0x01 } };
		add(usb_kind(0x00, tablet, 1), 0x0627, "QEMU USB Tablet", true);
		add(usb_kind(0xe0, bt, 1), 0x8087, nullptr, false);
		snprintf(st.hw_summary, sizeof st.hw_summary, "%u working, %u found but not started, %u without a HermOS driver",
		         working, found, none);
	}
	if (argc > 6) { st.left.pinned = atoi(argv[6]) != 0; st.left.t = st.left.pinned ? 1.0f : 0.0f; }
	if (argc > 7) { st.bottom.pinned = false; st.bottom.mode = atoi(argv[7]) ? Scene::Visibility::AlwaysVisible : Scene::Visibility::Hidden; st.bottom.t = atoi(argv[7]) ? 1.0f : 0.0f; }
	else st.bottom.t = 1.0f;

	static uint32_t *buf; buf = (uint32_t *)calloc((size_t)W * H, 4);
	Scene::Canvas c { buf, W, H };
	Scene::render(c, fonts, assets, st, hits);

	FILE *o = fopen(argv[3], "wb"); fprintf(o, "P6\n%d %d\n255\n", W, H);
	for (int i = 0; i < W * H; ++i) { unsigned char rgb[3] = { (unsigned char)(buf[i] >> 16), (unsigned char)(buf[i] >> 8), (unsigned char)buf[i] }; fwrite(rgb, 1, 3, o); }
	fclose(o); return 0;
}
