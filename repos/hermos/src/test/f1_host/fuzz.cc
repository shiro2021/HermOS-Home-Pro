/*
 * \brief  Fuzzer: whatever a web server sends, the engine must survive it
 *
 * Besides memory safety, it checks promises made to the users of the report.
 */

#include <f1/facts.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace F1;

#define REQUIRE(cond) do { if (!(cond)) abort(); } while (0)

static void require_clean(Str const &s, bool newline)
{
	/* always valid UTF-8 without anything invisible */
	for (size_t i = 0; i < s.n; ) {
		u32 cp = 0;
		unsigned const len = decode_utf8(s, i, cp);
		REQUIRE(len);
		REQUIRE(!invisible(cp) && (newline || cp != '\n'));
		i += len;
	}
}

extern "C" int LLVMFuzzerTestOneInput(uint8_t const *data, size_t size)
{
	if (size < 2) return 0;

	/* first byte selects the amount of memory, second the character set */
	static size_t const mem[] = { 1000, 40000, 100000, 4000000 };
	static Str const charsets[] = { "", "utf-8", "windows-1251", "latin1" };

	/* exact copies let the sanitizer detect any access out of bounds */
	size_t const n = size - 2, m = mem[data[0] & 3];
	std::unique_ptr<char[]> html(new char[n ? n : 1]), memory(new char[m]);
	memcpy(html.get(), data + 2, n);

	Arena arena(memory.get(), m);
	std::unique_ptr<Page> page(new Page());
	page->parse(arena, { .html = { html.get(), n }, .url = "https://a.example/b/c?d",
	                     .charset = charsets[data[1] & 3],
	                     .rendered = bool(data[1] & 4) });

	for (u32 i = 0; i < page->num_blocks; i++) {
		Block const &b = page->blocks[i];
		REQUIRE(b.source.begin <= b.source.end && b.source.end <= n);
		REQUIRE(b.text_begin < b.text_end && b.text_end <= page->text.len());
		REQUIRE(!i || page->blocks[i - 1].source.end <= b.source.begin);
		REQUIRE(b.heading <= i);
		require_clean(page->text.str(b.text_begin, b.text_end), true);
	}
	for (u32 i = 0; i < page->num_links; i++) {
		Str const u = page->links[i].url;
		REQUIRE(u.starts("http://") || u.starts("https://"));
		for (size_t k = 0; k < u.n; k++)
			REQUIRE(u.at(k) > 0x20 && u.at(k) != '"' && u.at(k) != '|' && u.at(k) != '<');
	}
	Page::Meta const &meta = page->meta;
	for (Field const *f : { &meta.title, &meta.author, &meta.site, &meta.published,
	                        &meta.price, &meta.currency, &meta.description, &meta.canonical }) {
		require_clean(f->text, false);
		REQUIRE(f->source.begin <= f->source.end && f->source.end <= n);
	}

	for (char const *q : { "What is the price of a b?", "Dämmung цена 5" }) {
		Fact facts[4];
		u32 const num = Fact_finder::find(*page, Query({ q, strlen(q) }), facts, 4);
		for (u32 i = 0; i < num; i++) {
			Fact const &f = facts[i];
			REQUIRE(f.text.n && f.source.end <= n);
			REQUIRE(!i || facts[i - 1].score >= f.score);
			require_clean(f.text, true);
			require_clean(f.value, true);

			/* the value is part of the text, which is part of the page */
			REQUIRE(!f.value.n || (f.value.p >= f.text.p
			                    && f.value.p + f.value.n <= f.text.p + f.text.n));
		}
	}
	return 0;
}
