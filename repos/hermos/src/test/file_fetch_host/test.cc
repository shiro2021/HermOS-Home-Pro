/* Host test of the downloads: test <port> <work dir>, against server.py */
#include <cstdio>
#include <fstream>
#include <sstream>
#include "../../app/file_fetch/load.h"
using namespace File_fetch; static int bad = 0;
static void ck(bool ok, std::string const &w) { printf("%s %s\n", ok ? "PASS" : "WRONG", w.c_str()); bad += !ok; }
static std::string slurp(std::string const &p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static std::string body(size_t n) { std::string s(n, 0); for (size_t i = 0; i < n; i++) s[i] = char(i*7 + i/251); return s; }
int main(int, char **a)
{
	std::string const base = std::string("http://127.0.0.1:") + a[1], W = a[2]; curl_global_init(CURL_GLOBAL_DEFAULT);
	struct { char const *u, *n, *f; } const N[] = {
		{ "https://x.org/a/Big_Buck_Bunny_720p.mp4?dl=1#t", "Big Buck Bunny 720p.mp4", "Videos" }, { "https://x.org/Moonlight%20Sonata%2C%20op.%2027.ogg", "Moonlight Sonata, op. 27.ogg", "Music" },
		{ "https://x.org/a/..%2F..%2Fetc%2Fpasswd", "-..-etc-passwd", "Downloads" }, { "https://x.org", "Download", "Downloads" }, { "https://x.org/", "Download", "Downloads" }, { "https://x.org/.bashrc", "bashrc", "Downloads" },
		{ "https://x.org/%D0%9F%D1%80%D0%B8%D0%B2%D0%B5%D1%82.MP3", "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82.MP3", "Music" }, { "https://x.org/a%FFb%0A.pdf", "a-b-.pdf", "Downloads" } };
	for (auto &t : N) { std::string const n = safe_name(t.u); ck(n == t.n && std::string(folder_of(n)) == t.f, std::string("name of ") + t.u + ": " + n + " in " + folder_of(n)); }
	{ std::string const n = safe_name("https://x.org/" + std::string(400, 'a') + ".flac"); ck(n.size() == 120 && n.substr(115) == ".flac", "a long name keeps its ending"); }
	auto get = [&] (std::string const &path, std::string const &name, auto setup) { Job j; j.url = base + path; j.dir = W; j.name = name; j.allow_private = true; setup(j); std::string r = run(j, [&] { return true; }); return std::pair<std::string, std::string>(r, j.name); };
	auto none = [] (Job &) { };
	auto r = get("/file/3000000", "film.mp4", none); ck(r.first == "ok" && slurp(W + "/film.mp4") == body(3000000), "a file: " + r.first);
	r = get("/file/1000", "film.mp4", none); ck(r.first == "ok" && r.second == "film (2).mp4" && slurp(W + "/film.mp4").size() == 3000000, "never over an older one: " + r.second);
	r = get("/cut/2000000", "cut.mp4", none); ck(r.first == "ok" && slurp(W + "/cut.mp4") == body(2000000), "broken off three times, continued: " + r.first);
	r = get("/norange/900000", "norange.mp4", none); ck(r.first == "ok" && slurp(W + "/norange.mp4") == body(900000), "a server that cannot continue: " + r.first);
	r = get("/nosize/700000", "nosize.mp3", none); ck(r.first == "ok" && slurp(W + "/nosize.mp3") == body(700000), "size not told: " + r.first);
	r = get("/redirect", "moved.ogg", none); ck(r.first == "ok" && slurp(W + "/moved.ogg") == body(5000), "moved: " + r.first);
	r = get("/page", "page.mp4", none); ck(r.first == "a_page" && !there(W + "/page.mp4") && !there(W + "/page.mp4.part"), "a page instead of the file: " + r.first);
	r = get("/404", "x.mp4", none); ck(r.first == "not_found" && !there(W + "/x.mp4.part"), "not there: " + r.first);
	r = get("/always_cut/100000", "y.mp4", none); ck(r.first == "interrupted" && !there(W + "/y.mp4") && !there(W + "/y.mp4.part"), "gives up, no half file: " + r.first);
	r = get("/file/5000", "z.mp4", [] (Job &j) { j.allow_private = false; }); ck(r.first == "private_address", "not into the home network: " + r.first);
	r = get("/slow", "s.mp4", [] (Job &j) { j.progress = [] (void *, Job const &x) { return x.have < 200000; }; }); ck(r.first == "stopped" && !there(W + "/s.mp4.part"), "Cancel: " + r.first);
	r = get("/file/5000", "q.mp4", [] (Job &j) { j.dir = "/nowhere"; }); ck(r.first == "no_folder", "no folder: " + r.first);
	/* a full disk: /dev/full through a link */
	if (symlink("/dev/full", (W + "/full.mp4.part").c_str()) == 0) { Job j; j.dir = W; j.name = "full.mp4"; j.url = base + "/file/9000"; j.allow_private = true; j.fd = open("/dev/full", O_WRONLY); std::string c = connect_once(j); ck(c == "disk_full", "disk full: " + c); }
	printf("%s\n", bad ? "file_fetch: FAILED" : "file_fetch: all right"); return bad != 0;
}
