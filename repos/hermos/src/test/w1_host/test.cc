/*
 * \brief  Host-side tests of the W1 web engine
 */

#include <w1/facts.h>
#include <w1/sha256.h>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace W1;

static unsigned failed, passed;

static std::string str(Str const &s) { return std::string(s.p ? s.p : "", s.n); }

static void check(char const *what, std::string const &got, std::string const &expected)
{
	if (got == expected) { passed++; return; }
	failed++;
	printf("FAIL %s\n  got:      '%s'\n  expected: '%s'\n", what, got.c_str(), expected.c_str());
}

struct Doc
{
	std::string           html, url, charset;
	std::vector<char>     memory;
	Arena                 arena;
	std::unique_ptr<Page> page { new Page() };

	Doc(std::string h, std::string u = "https://a.example/dir/page.html?x=1",
	    std::string c = "", size_t mem = 0, bool rendered = false)
	:
		html(h), url(u), charset(c), memory(mem ? mem : h.size()*100 + 200000),
		arena(memory.data(), memory.size())
	{
		page->parse(arena, { .html    = { html.data(), html.size() },
		                     .url     = { url.data(), url.size() },
		                     .charset = { charset.data(), charset.size() },
		                     .rendered = rendered });
	}

	std::string state() const { return state_name(page->state); }

	std::string content() const
	{
		std::string r;
		for (u32 i = 0; i < page->num_blocks; i++) {
			Block const &b = page->blocks[i];
			if (!b.content) continue;
			if (!r.empty()) r += "/";
			r += str(page->text.str(b.text_begin, b.text_end));
		}
		return r;
	}

	std::string kinds() const
	{
		std::string r;
		for (u32 i = 0; i < page->num_blocks; i++)
			if (page->blocks[i].content)
				r += std::string(r.empty() ? "" : " ") + Block::kind_name(page->blocks[i].kind);
		return r;
	}

	std::string links() const
	{
		std::string r;
		for (u32 i = 0; i < page->num_links; i++)
			r += (r.empty() ? "" : " ") + str(page->links[i].url);
		return r;
	}

	Fact best(std::string const &q) const
	{
		static Fact f[5];
		for (Fact &x : f) x = Fact { };
		Fact_finder::find(*page, Query({ q.data(), q.size() }), f, 5);
		return f[0];
	}
};

static std::string value(char const *s, bool price = false)
{
	return str(Fact_finder::find_value({ s, __builtin_strlen(s) }, price).text);
}

static std::string sentences(char const *s)
{
	std::string r;
	Fact_finder::for_each_sentence({ s, __builtin_strlen(s) }, [&] (Str const &x) {
		r += (r.empty() ? "" : "/") + str(x); });
	return r;
}

static std::string url(char const *ref, char const *base = "http://a/b/c/d;p?q")
{
	static char buf[8192];
	Arena a(buf, sizeof(buf));
	Text t;
	t.init(a, 4096);
	return str(resolve_url(t, { base, __builtin_strlen(base) }, { ref, __builtin_strlen(ref) }));
}

static std::string sha(std::string const &s) { return Sha256({ s.data(), s.size() }).hex; }

int main()
{
	/* structure */
	check("paragraphs", Doc("<p>one<p>two<div>three</div>four").content(), "one/two/three/four");
	check("inline",     Doc("<p>a<b>b</b>c <i> d </i>\n e</p>").content(), "abc d e");
	check("break",      Doc("<p>a<br>b<br><br>c</p>").content(), "a b/c");
	check("entities",   Doc("<p>&lt;b&gt; &amp;amp; &euro;5 &#x20AC; &#8364; &nope; AT&T &amp</p>").content(),
	      "<b> &amp; €5 € € &nope; AT&T &");
	check("pre",        Doc("<pre>a  b\n  c</pre>").content(), "a  b\n  c");
	check("list",       Doc("<ul><li>a<li>b<ul><li>c</ul><li>d</ul>").content(), "a/b/c/d");
	check("comment",    Doc("<p>a<!-- <p>x</p> -->b<!-->c<!---->d</p>").content(), "abcd");
	check("cdata",      Doc("<p>a<![CDATA[x]]>b</p>").content(), "ab");
	check("raw",        Doc("<script>if (a<b) '</p>'</script><p>t</p><style>p{}</style>").content(), "t");
	check("unclosed script", Doc("<p>t</p><script>alert('").content(), "t");
	check("misnested",  Doc("<div><p>a<b>b</p><p>c</b>d</p></div>").content(), "ab/cd");
	check("stray end",  Doc("</div></p></table><p>a</p>").content(), "a");
	check("attribute with >", Doc("<p title='a>b'>x</p>").content(), "x");
	check("cut tag",    Doc("<p>x</p><a href=\"").content(), "x");
	check("lone <",     Doc("<p>1 < 2 and 3<4</p>").content(), "1 < 2 and 3<4");

	/* tables */
	check("table", Doc("<table><tr><th>A<th>B<tr><td>1<td>2</table>").content(), "A | B/1 | 2");
	check("table kinds", Doc("<table><tr><th>A<th>B<tr><td>1<td>2</table>").kinds(), "head_row row");
	check("table with paragraphs", Doc("<table><tr><td><p>a</p><p>b</p></td><td><div>c</div></td></tr></table>").content(), "a b | c");
	check("empty cell", Doc("<table><tr><td>a<td><td>c</table>").content(), "a |  | c");
	check("layout table", Doc("<table><tr><td><h1>T</h1><p>x</p><td><p>y</p></table>").content(), "T/x/y");

	/* what a human does not see */
	{
		Doc d("<p>visible</p><p hidden>one</p><p style='display : none'>two</p>"
		      "<div aria-hidden=true><p>three</p></div><p style='font-size:0px'>four</p>"
		      "<p style='opacity:0.5'>five</p>");
		check("hidden", d.content(), "visible/five");
		check("hidden is counted", std::to_string(d.page->hidden_bytes), "15");
	}
	{
		Doc d("<p>a\u202eb\u2066c\u200bd\U000e0041e&shy;f</p>");
		check("disguise", d.content(), "abcdef");
		check("disguise is counted", std::to_string(d.page->disguised), "3");
	}

	/* boilerplate */
	std::string const prose = "This is a sentence with quite some words, commas, and meaning, "
	                          "which makes it look like the real thing to any reader. ";
	check("boilerplate",
	      Doc("<nav><a href=/>Home</a></nav><div class=cookie-banner><p>We use cookies.</p></div>"
	          "<div id=c><p>" + prose + "</p><p>" + prose + "</p></div>"
	          "<aside><p>Other news</p></aside><footer>Imprint</footer>").content(),
	      prose.substr(0, prose.size() - 1) + "/" + prose.substr(0, prose.size() - 1));
	{
		std::string many;
		for (int i = 0; i < 10; i++) many += "<p>" + prose + "</p>";
		check("prose beats a bad name",
		      Doc("<div class=read-more>" + many + "</div>").content().size() > 1000 ? "y" : "n", "y");
	}

	/* character sets */
	check("cp1252", Doc("<meta charset=iso-8859-1><p>D\xe4mmung 5 \x80</p>").content(), "Dämmung 5 €");
	check("cp1251", Doc("<meta charset=windows-1251><p>\xd6\xe5\xed\xe0</p>").content(), "Цена");
	check("from http", Doc("<p>\xd6\xe5\xed\xe0</p>", "", "windows-1251").content(), "Цена");
	check("wrong label", Doc("<meta charset=windows-1251><p>Цена</p>").content(), "Цена");
	check("unlabeled", Doc("<p>D\xe4mmung</p>").content(), "Dämmung");
	check("broken utf-8", Doc("<meta charset=utf-8><p>a\xff" "b\xc3</p>").content(), "a\ufffdb\ufffd");
	check("surrogate", Doc("<p>\xed\xa0\x80x</p>", "", "utf-8").content(), "\ufffd\ufffd\ufffdx");
	check("unsupported", Doc("<meta charset=shift_jis><p>\x82\xa0</p>").state(), "unsupported_charset");

	/* states */
	check("ok",       Doc("<p>x</p>").state(), "ok");
	check("empty",    Doc("").state(), "empty");
	check("pdf",      Doc("%PDF-1.7 ...").state(), "not_html");
	check("js",       Doc("<div id=root></div><script src=a.js></script>").state(), "needs_js");
	check("js rendered", Doc("<div id=root><p>x</p></div><script src=a.js></script>", "", "", 0, true).state(), "ok");
	check("js rendered, empty", Doc("<div id=root></div><script src=a.js></script>", "", "", 0, true).state(), "empty");
	check("login",    Doc("<form><p>Please sign in</p><input type=password></form>").state(), "login");
	check("blocked",  Doc("<title>Just a moment...</title><p>Verify you are human</p>").state(), "blocked");
	check("memory",   Doc("<p>x</p>", "", "", 2000).state(), "out_of_memory");

	/* metadata */
	{
		Doc d("<title>News | Site</title><meta property=og:title content='News'>"
		      "<script type='application/ld+json'>{\"datePublished\":\"2026-12-03\","
		      "\"author\":{\"@type\":\"Person\",\"name\":\"J\\u00f6rg \\\"X\\\"\"},"
		      "\"offers\":{\"price\":38.5,\"priceCurrency\":\"EUR\"}}</script><p>x</p>");
		Page::Meta const &m = d.page->meta;
		check("title",     str(m.title.text), "News");
		check("published", str(m.published.text), "2026-12-03");
		check("author",    str(m.author.text), "Jörg \"X\"");
		check("price",     str(m.price.text) + str(m.currency.text), "38.5EUR");
		check("price evidence", d.html.substr(m.price.source.begin,
		      m.price.source.end - m.price.source.begin), "38.5");
	}

	/* found by the fuzzer */
	check("empty canonical", std::to_string(Doc("<link rel=canonical href=''><p>x</p>")
	      .page->meta.canonical.source.end), "0");

	/* links, RFC 3986 section 5.4 */
	check("links", Doc("<p>see <a href='../x?a=1&amp;b=2'>x</a> or <a href='#top'>top</a> or "
	                   "<a href='javascript:evil()'>js</a> or <a href=mailto:a@b>m</a></p>").links(),
	      "https://a.example/x?a=1&b=2");
	check("url 1",  url("g"),         "http://a/b/c/g");
	check("url 2",  url("./g/"),      "http://a/b/c/g/");
	check("url 3",  url("/g"),        "http://a/g");
	check("url 4",  url("//g"),       "http://g/");
	check("url 5",  url("?y"),        "http://a/b/c/d;p?y");
	check("url 6",  url("g?y#s"),     "http://a/b/c/g?y");
	check("url 7",  url(""),          "http://a/b/c/d;p?q");
	check("url 8",  url(".."),        "http://a/b/");
	check("url 9",  url("../../g"),   "http://a/g");
	check("url 10", url("../../../g"),"http://a/g");
	check("url 11", url("/./g"),      "http://a/g");
	check("url 12", url("g/../h"),    "http://a/b/c/h");
	check("url 13", url("https://x.y"), "https://x.y/");
	check("url 14", url("file:///etc/passwd"), "");
	check("url 15", url("a b\n|\"c"), "http://a/b/c/a%20b%7C%22c");

	/* sentences */
	check("sentences", sentences("One. Two! Three? Four"), "One./Two!/Three?/Four");
	check("dates",     sentences("Am 3. Dezember kostet es ca. 5 Euro. Danach mehr."),
	      "Am 3. Dezember kostet es ca. 5 Euro./Danach mehr.");
	check("quotes",    sentences("He said \"yes.\" She left."), "He said \"yes.\"/She left.");
	check("footnotes", sentences("It is 5.[12][a] Next one."), "It is 5.[12][a]/Next one.");
	check("decimals",  sentences("It is 3.5 m. Version 2.0 is out."), "It is 3.5 m. Version 2.0 is out.");

	/* values */
	check("value 1",  value("Es kostet 38 € pro m² inkl.", true),  "38 € pro m²");
	check("value 2",  value("It costs $1,299.99 today", true),     "$1,299.99");
	check("value 3",  value("ab EUR 38,50 netto", true),           "EUR 38,50");
	check("value 4",  value("zwischen 38 und 44 €", true),         "44 €");
	check("value 5",  value("38 - 44 €/m²", true),                 "38 - 44 €/m²");
	check("value 6",  value("цена 25 лв. за месец", true),         "25 лв. за месец");
	check("value 7",  value("Weight: 1.2 kg"),                     "1.2 kg");
	check("value 8",  value("HermOS V10 in 2026"),                 "");
	check("ambiguous price", value("was 50 €, now 38 €", true),    "");
	check("ambiguous size",  value("5 cm by 7 cm"),                "");
	check("no unit",  value("about 5 grams or 5 mice"),            "");
	check("mm",       value("Dicke 160 mm"),                       "160 mm");

	/* facts */
	{
		Doc d("<h1>Dämmstoffe</h1><p>Wir liefern seit 1990.</p><h2>Preise</h2>"
		      "<table><tr><th>Material<th>Preis<tr><td>Holzfaser<td>44 €/m²"
		      "<tr><td>Mineralwolle<td>21 €/m²</table>"
		      "<p>Die Dachdämmung mit Zellulose kostet 38 € pro m². Der Versand ist frei.</p>");
		Fact const a = d.best("Was kostet Mineralwolle?");
		check("fact row",     str(a.text),    "Mineralwolle | 21 €/m²");
		check("fact value",   str(a.value),   "21 €/m²");
		check("fact columns", str(a.columns), "Material | Preis");
		check("fact heading", str(a.heading), "Preise");
		check("fact evidence", d.html.substr(a.source.begin, a.source.end - a.source.begin),
		      "Mineralwolle<td>21 €/m²");
		check("fact compound", str(d.best("Dämmung Preis Zellulose").text),
		      "Die Dachdämmung mit Zellulose kostet 38 € pro m².");
		check("no answer", str(d.best("Wer gewann die Weltmeisterschaft?").text), "");
	}
	/* found with live pages: common words are no answer */
	{
		Doc d("<title>pillow</title><h1>Release files</h1><p>How to use checksums of pillow files.</p>"
		      "<p>Download the files and use them.</p><p>More files follow, use a mirror.</p>");
		check("unknown matter", str(d.best("What license does pillow use?").text), "");
	}
	{
		std::string many;
		for (int i = 0; i < 5; i++) many += "<p>" + prose + "</p>";
		Doc d("<title>pillow</title><main>" + many + "</main><aside><p>License: MIT-CMU</p></aside>");
		Fact const f = d.best("What license does pillow use?");
		check("answer beside the content", str(f.text) + (f.aside ? "!" : ""), "License: MIT-CMU!");
	}
	check("subject of the page", str(Doc("<title>numpy</title><meta name=description content='Array "
	      "computing in Python'><p>numpy is numpy.</p>").best("What is NumPy used for?").text),
	      "Array computing in Python");
	check("line of a program", str(Doc("<pre>$ make\n$ make install  # all users\n$ make clean</pre>")
	      .best("install").text), "$ make install  # all users");
	check("cyrillic", str(Doc("<p>Нищо друго.</p><p>Цената на изолацията е 25 лв. за м².</p>")
	      .best("Каква е цената на изолация?").value), "25 лв. за м²");

	/* fingerprint, FIPS 180-4 examples */
	check("sha 0", sha(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	check("sha 1", sha("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	check("sha 2", sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
	      "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	check("sha 3", sha(std::string(1000000, 'a')),
	      "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

	printf("%u passed, %u failed\n", passed, failed);
	return failed ? 1 : 0;
}
