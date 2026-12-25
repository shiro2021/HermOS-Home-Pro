/*
 * \brief  Draw a page as the W1 browser shows it, on the development host
 *
 *   preview <out.ppm> <width> <height> [file.html url [scroll]]
 *
 * Without a page, the start page is drawn. The document is filled the way the
 * browser fills it from W1's card: content blocks with their positions, links
 * with theirs.
 */

#define HERMOS_HOST 1
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <w1/facts.h>
#include "../../app/w1_browser/pages.h"

static std::vector<char> read_file(char const *path)
{
	std::vector<char> data;
	FILE *f = fopen(path, "rb");
	if (!f) { perror(path); exit(1); }
	char buf[65536];
	for (size_t n; (n = fread(buf, 1, sizeof(buf), f)); ) data.insert(data.end(), buf, buf + n);
	fclose(f);
	data.push_back(0);
	return data;
}

int main(int argc, char **argv)
{
	if (argc < 4) { fprintf(stderr, "usage: preview out.ppm w h [file.html url [scroll]]\n"); return 1; }
	int const W = atoi(argv[2]), H = atoi(argv[3]);

	static std::vector<unsigned char> pool_mem(64u << 20);
	W1b::Pool pool { pool_mem.data(), pool_mem.size(), 0 };

	std::string const dir = std::string(argv[0]).substr(0, std::string(argv[0]).rfind('/') + 1);
	auto font_dir = getenv("FONT_DIR") ? std::string(getenv("FONT_DIR")) : dir;
	static auto reg  = read_file((font_dir + "/Inter-Regular.ttf").c_str());
	static auto semi = read_file((font_dir + "/Inter-SemiBold.ttf").c_str());
	static auto med  = read_file((font_dir + "/Inter-Medium.ttf").c_str());
	static W1b::Font f_reg, f_semi, f_med;
	f_reg.load(reg.data()); f_semi.load(semi.data()); f_med.load(med.data());

	W1b::Glyph_cache gc;
	gc.init(pool, 4u << 20);
	gc.fonts[W1b::REGULAR] = &f_reg; gc.fonts[W1b::SEMIBOLD] = &f_semi; gc.fonts[W1b::MEDIUM] = &f_med;

	W1b::Document doc;
	std::string url = "w1:start";
	int scroll = 0;

	if (argc >= 6) {
		auto html = read_file(argv[4]);
		url = argv[5];
		if (argc >= 7) scroll = atoi(argv[6]);

		std::vector<char> mem((html.size())*24 + (1u << 20));
		W1::Arena arena(mem.data(), mem.size());
		static W1::Page page;
		page.parse(arena, { .html = { html.data(), html.size() - 1 },
		                    .url  = { url.data(), url.size() }, .charset = { }, .rendered = false });
		printf("state %s, %u blocks, %u links\n", W1::state_name(page.state), page.num_blocks, page.num_links);

		doc.init(pool, html.size()*2 + 4096, page.num_blocks + 1, page.num_links + 1);
		for (unsigned i = 0; i < page.num_blocks; i++) {
			W1::Block const &b = page.blocks[i];
			if (!b.content) continue;
			W1::Str const s = page.text.str(b.text_begin, b.text_end);
			unsigned const off = doc.add_text(s.p, s.n);
			doc.add_block(W1b::Kind(b.kind), b.level, off, unsigned(b.text_begin));
		}
		for (unsigned i = 0; i < page.num_links; i++) {
			W1::Link const &l = page.links[i];
			unsigned const off = doc.add_text(l.url.p, l.url.n);
			doc.add_link(unsigned(l.text_begin), unsigned(l.text_end), off);
		}
		doc.title_off = doc.add_text(page.meta.title.text.p, page.meta.title.text.n);
		doc.title_len = unsigned(page.meta.title.text.n);
		doc.finish();
	} else {
		doc.init(pool, 16384, 64, 32);
		W1b::write_start_page(doc);
	}

	std::vector<uint32_t> px(size_t(W)*H);
	W1b::Canvas c(px.data(), W, H);

	int const page_y = W1b::Chrome::BAR_H, page_h = H - W1b::Chrome::BAR_H - W1b::Chrome::STATUS_H;

	W1b::Layout lay;
	lay.init(pool, 200000, 40000);
	W1b::Layouter(doc, lay, gc).run(W, "");
	printf("layout: %u runs, %u decos, height %d\n", lay.num_runs, lay.num_decos, lay.height);

	/* hover the first link, to see that state as well */
	int hover = doc.num_links ? 0 : -1;
	W1b::draw_page(c, gc, doc, lay, 0, page_y, W, page_h, scroll, hover);

	std::string title(doc.text + doc.title_off, doc.title_len);
	std::string status = hover >= 0 ? std::string(doc.text + doc.links[0].off, doc.links[0].len) : "Done";
	W1b::Chrome::State s { };
	s.can_back = true; s.can_forward = false; s.loading = argc >= 8; s.address_focus = false;
	s.secure = url.rfind("https://", 0) == 0; s.stop = false;
	s.address = url == "w1:start" ? "" : url.c_str();
	s.status_left = status.c_str();
	s.status_right = "W1  ·  no scripts  ·  3 hidden characters removed";
	s.tick = 40; s.hover = W1b::Chrome::NONE;
	W1b::Chrome::draw(c, gc, s);

	FILE *out = fopen(argv[1], "wb");
	fprintf(out, "P6\n%d %d\n255\n", W, H);
	for (uint32_t v : px) { unsigned char rgb[3] = { (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v }; fwrite(rgb, 1, 3, out); }
	fclose(out);
	return 0;
}
