/* Host test against the real services: test OUTDIR "words" [music]. Behind a proxy: PROXY=1 CA=<bundle> */
#define STB_IMAGE_IMPLEMENTATION
#include <vector>
#include "online.h"
#include <random>
int main(int n, char **a)
{
	if (n < 3) return 2;
	bool const music = n > 3; Online::Work w; w.ca = getenv("CA") ? getenv("CA") : ""; w.test = getenv("PROXY"); std::vector<Online::Hit> h; int bad = 0;
	bool const ok = Online::search(w, a[2], music, 0, h); printf("%s: %zu hits, %s\n", ok && h.size() ? "PASS" : "WRONG", h.size(), w.why); bad += !ok || h.empty();
	FILE *list = fopen((std::string(a[1]) + "/.lo-answer").c_str(), "w"); fprintf(list, "1 ok\n"); int pictures = 0, files = 0, tried = 0;
	for (size_t i = 0; i < h.size(); i++) {
		std::string b; std::vector<uint32_t> c; bool const p = Online::get(w, h[i].picture, Online::MAX_PICTURE, b) && Online::card(b, c); pictures += p; fprintf(list, "%s\t%s\t%s\t%s\t%lld\n", h[i].id.c_str(), h[i].title.c_str(), h[i].who.c_str(), h[i].where.c_str(), h[i].seconds);
		if (p) { FILE *f = fopen((std::string(a[1]) + "/.lo-1-" + std::to_string(i)).c_str(), "wb"); fwrite(c.data(), 4, c.size(), f); fclose(f); }
		printf("  %-52.52s | %-20.20s | %-18.18s | %5lld s | picture %s", h[i].title.c_str(), h[i].who.c_str(), h[i].where.c_str(), h[i].seconds, p ? "yes" : "no");
		if (i < 6) { Online::File f; bool const l = Online::locate(w, h[i].id, music, f); files += l; tried++; printf(" | %s %.1f MB", l ? f.ending.c_str() : w.why, double(f.size)/1e6); } printf("\n"); }
	fclose(list); printf("%s: %d of %zu pictures, %d of %d files\n", files*3 >= tried*2 ? "PASS" : "WRONG", pictures, h.size(), files, tried); bad += files*3 < tried*2;
	{ std::string const s = "{\"data\":[{\"name\":\"a\\u0416\\ud83d\\ude00\",\"n\":[1,2,{\"x\":null}],\"d\":-1.5e3}],\"t\":\"\"}"; Json::Value v; bool const r = Json::parse(s, v) && v["data"].list[0]["name"].text == "aЖ😀" && v["data"].list[0]["d"].number() == -1500; printf("%s: JSON\n", r ? "PASS" : "WRONG"); bad += !r; std::mt19937 g(1); for (int i = 0; i < 100000; i++) { std::string t = s; for (int k = 0; k < 3; k++) t[g() % t.size()] = char(g()); t.resize(g() % (t.size() + 1)); Json::parse(t, v); } std::string const d(100000, '['); Json::parse(d, v); }
	return bad;
}
