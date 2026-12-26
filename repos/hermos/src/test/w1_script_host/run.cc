/*
 * \brief  Run a page's scripts with W1's script engine on the development host
 *
 *   w1_script_host page.html url out.html [script-url=file ...]
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "../../app/w1_script/engine.h"

static std::string read_file(char const *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) { perror(path); exit(1); }
	std::string s; char buf[65536];
	for (size_t n; (n = fread(buf, 1, sizeof(buf), f)); ) s.append(buf, n);
	fclose(f);
	return s;
}

static timespec start;
static int interrupt(JSRuntime *, void *)
{
	timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
	double const ms = (t.tv_sec - start.tv_sec)*1000.0 + (t.tv_nsec - start.tv_nsec)/1e6;
	return ms > (getenv("W1_TIME_MS") ? atof(getenv("W1_TIME_MS")) : 4000);
}

int main(int argc, char **argv)
{
	if (argc < 4) { fprintf(stderr, "usage: w1_script_host page.html url out.html [url=file ...]\n"); return 1; }
	std::string const dir = std::string(argv[0]).substr(0, std::string(argv[0]).rfind('/') + 1);
	std::string const dom  = read_file(getenv("W1_DOM") ? getenv("W1_DOM") : (dir + "dom.js").c_str());
	std::string const html = read_file(argv[1]);

	std::vector<std::string> urls, texts;
	for (int i = 4; i < argc; i++) {
		char const *eq = strrchr(argv[i], '=');   /* script URLs may contain "=" */
		if (!eq) continue;
		urls.push_back(std::string(argv[i], eq - argv[i]));
		texts.push_back(read_file(eq + 1));
	}
	std::vector<W1_script::Script> scripts;
	for (size_t i = 0; i < urls.size(); i++)
		scripts.push_back({ urls[i].data(), urls[i].size(), texts[i].data(), texts[i].size() });

	clock_gettime(CLOCK_MONOTONIC, &start);
	{
		W1_script::Engine e(64u << 20, interrupt, nullptr);
		size_t len = 0;
		char const *list = e.script_urls(dom.data(), dom.size(), html.data(), html.size(), argv[2], len);
		printf("external scripts:\n%.*s\n%s\n", int(len), list ? list : "", e.last_error);
	}

	clock_gettime(CLOCK_MONOTONIC, &start);
	W1_script::Engine e((getenv("W1_MEM_MB") ? size_t(atoi(getenv("W1_MEM_MB"))) : 224u) << 20, interrupt, nullptr);
	W1_script::Result r = e.run(dom.data(), dom.size(), html.data(), html.size(), argv[2],
	                            scripts.data(), unsigned(scripts.size()), 5000);
	/* requests of the scripts: answered from the files given, like the web reader would */
	for (unsigned round = 0; r.pending && round < 40; round++) {
		std::vector<std::pair<unsigned, std::string>> wanted;
		e.outstanding([&] (unsigned seq, char const *url, size_t len) { wanted.push_back({ seq, std::string(url, len) }); });
		if (wanted.empty()) break;
		auto const &w = wanted.front();
		std::string body; unsigned status = 0;
		for (size_t i = 0; i < urls.size(); i++) if (urls[i] == w.second) { body = texts[i]; status = 200; }
		/* W1_NET=1: download what is not given, like page_fetch would (GET) */
		if (!status && getenv("W1_NET") && w.second.find('\'') == std::string::npos) {
			std::string const cmd = "curl -sL -m 15 -A 'Mozilla/5.0 (compatible; HermOS-W1/0.5)' -o /tmp/w1net.body -w '%{http_code}' '"
			                      + w.second + "'";
			if (FILE *pp = popen(cmd.c_str(), "r")) {
				char code[16] { }; if (fgets(code, sizeof(code), pp)) status = unsigned(atoi(code));
				pclose(pp);
				if (status >= 400) status = status;   /* scripts see the code */
				if (status) body = read_file("/tmp/w1net.body");
				/* W1_NET_DIR: keep the answers, to replay them without network */
				if (char const *dir = getenv("W1_NET_DIR")) {
					std::string const f = std::string(dir) + "/net-" + std::to_string(w.first);
					if (FILE *o = fopen(f.c_str(), "wb")) { fwrite(body.data(), 1, body.size(), o); fclose(o); }
					if (FILE *o = fopen((std::string(dir) + "/net-urls").c_str(), "a")) { fprintf(o, "%s=%s\n", w.second.c_str(), f.c_str()); fclose(o); }
				}
			}
		}
		printf("request %u: %s -> %u, %zu bytes\n", w.first, w.second.c_str(), status, body.size());
		e.deliver(w.first, status, body.data(), body.size());
		if (e.resume(2000) == 0) { r = e.finish(); break; }
	}
	if (r.pending) r = e.finish();
	/* requests of the scripts: answered from the files given, like the web reader would */
	for (unsigned round = 0; r.pending && round < 40; round++) {
		std::vector<std::pair<unsigned, std::string>> wanted;
		e.outstanding([&] (unsigned seq, char const *url, size_t len) { wanted.push_back({ seq, std::string(url, len) }); });
		if (wanted.empty()) break;
		auto const &w = wanted.front();
		std::string body; unsigned status = 0;
		for (size_t i = 0; i < urls.size(); i++) if (urls[i] == w.second) { body = texts[i]; status = 200; }
		/* W1_NET=1: download what is not given, like page_fetch would (GET) */
		if (!status && getenv("W1_NET") && w.second.find('\'') == std::string::npos) {
			std::string const cmd = "curl -sL -m 15 -A 'Mozilla/5.0 (compatible; HermOS-W1/0.5)' -o /tmp/w1net.body -w '%{http_code}' '"
			                      + w.second + "'";
			if (FILE *pp = popen(cmd.c_str(), "r")) {
				char code[16] { }; if (fgets(code, sizeof(code), pp)) status = unsigned(atoi(code));
				pclose(pp);
				if (status >= 400) status = status;   /* scripts see the code */
				if (status) body = read_file("/tmp/w1net.body");
				/* W1_NET_DIR: keep the answers, to replay them without network */
				if (char const *dir = getenv("W1_NET_DIR")) {
					std::string const f = std::string(dir) + "/net-" + std::to_string(w.first);
					if (FILE *o = fopen(f.c_str(), "wb")) { fwrite(body.data(), 1, body.size(), o); fclose(o); }
					if (FILE *o = fopen((std::string(dir) + "/net-urls").c_str(), "a")) { fprintf(o, "%s=%s\n", w.second.c_str(), f.c_str()); fclose(o); }
				}
			}
		}
		printf("request %u: %s -> %u, %zu bytes\n", w.first, w.second.c_str(), status, body.size());
		e.deliver(w.first, status, body.data(), body.size());
		if (e.resume(2000) == 0) { r = e.finish(); break; }
	}
	if (r.pending) r = e.finish();
	timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
	printf("ran %u, missing %u, skipped %u, blocked %u, requests %u (%u answered), errors %u, failed %d (%s), %ld ms\n",
	       r.ran, r.missing, r.skipped, r.blocked, r.requested, r.answered, r.errors, r.failed, r.error,
	       long((t.tv_sec - start.tv_sec)*1000 + (t.tv_nsec - start.tv_nsec)/1000000));
	if (getenv("W1_TIMERS")) { size_t n = 0; char const *t = e.eval_string("JSON.stringify(__w1_timers())", n); printf("timers: %.*s\n", int(n), t ? t : ""); }
	{ size_t n = 0; char const *e_s = e.errors(n); if (n) printf("errors:\n%.*s\n", int(n), e_s); }
	if (r.html) {
		FILE *o = fopen(argv[3], "wb"); fwrite(r.html, 1, r.html_len, o); fclose(o);
		printf("%zu bytes out\n", r.html_len);
	}
	return r.failed;
}
