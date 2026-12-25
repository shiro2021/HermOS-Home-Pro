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
	return ms > 4000;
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
	W1_script::Engine e(128u << 20, interrupt, nullptr);
	W1_script::Result r = e.run(dom.data(), dom.size(), html.data(), html.size(), argv[2],
	                            scripts.data(), unsigned(scripts.size()), 5000);
	timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
	printf("ran %u, missing %u, skipped %u, network blocked %u, errors %u, failed %d (%s), %ld ms\n",
	       r.ran, r.missing, r.skipped, r.blocked, r.errors, r.failed, r.error,
	       long((t.tv_sec - start.tv_sec)*1000 + (t.tv_nsec - start.tv_nsec)/1000000));
	if (r.html) {
		FILE *o = fopen(argv[3], "wb"); fwrite(r.html, 1, r.html_len, o); fclose(o);
		printf("%zu bytes out\n", r.html_len);
	}
	return r.failed;
}
