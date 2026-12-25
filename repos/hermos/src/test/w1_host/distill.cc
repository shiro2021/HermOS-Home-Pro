/*
 * \brief  Command-line front end of the W1 web engine for the development host
 *
 *   distill <file.html> [url] [question]
 */

#include <w1/facts.h>
#include <w1/sha256.h>

#include <cstdio>
#include <string>
#include <vector>

using namespace W1;

static void line(char const *key, Str const &s)
{
	if (s.n) printf("  %-10s %.*s\n", key, int(s.n), s.p);
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: distill file [url] [question]\n"); return 1; }

	std::string html;
	FILE *f = fopen(argv[1], "rb");
	if (!f) { perror(argv[1]); return 1; }
	char buf[65536];
	for (size_t n; (n = fread(buf, 1, sizeof(buf), f)); ) html.append(buf, n);
	fclose(f);

	std::string const url = argc > 2 ? argv[2] : "", question = argc > 3 ? argv[3] : "";

	std::vector<char> memory(html.size()*24 + (1u << 20));
	Arena arena(memory.data(), memory.size());

	static Page page;
	page.parse(arena, { .html = { html.data(), html.size() },
	                    .url  = { url.data(),  url.size()  }, .charset = { }, .rendered = getenv("W1_RENDERED") != nullptr });

	Sha256 const hash(page.html);
	printf("page: %s\n", state_name(page.state));
	line("title",     page.meta.title.text);
	line("author",    page.meta.author.text);
	line("published", page.meta.published.text);
	line("price",     page.meta.price.text);
	line("currency",  page.meta.currency.text);
	line("sha256",    Str(hash.hex, 64));

	if (question.empty()) {
		for (u32 i = 0; i < page.num_blocks; i++) {
			Block const &b = page.blocks[i];
			if (!b.content) continue;
			Str const s = page.text.str(b.text_begin, b.text_end);
			printf("%s: %.*s\n", Block::kind_name(b.kind), int(s.n), s.p);
		}
		return 0;
	}

	Fact facts[5];
	u32 const n = Fact_finder::find(page, Query({ question.data(), question.size() }), facts, 5);
	for (u32 i = 0; i < n; i++) {
		Fact const &fact = facts[i];
		printf("fact %u (score %u, covers %u%%%s, bytes %zu-%zu)\n", i + 1, fact.score,
		       fact.cover, fact.aside ? ", beside the content" : "",
		       fact.source.begin, fact.source.end);
		line("value",   fact.value);
		line("text",    fact.text);
		line("columns", fact.columns);
		line("heading", fact.heading);
	}
	return 0;
}
