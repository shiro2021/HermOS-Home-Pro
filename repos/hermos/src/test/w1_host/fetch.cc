/*
 * \brief  Host test of the web reader's download code and of the address finder
 *
 * usage: fetch            offline tests, with a server on 127.0.0.1 (run_fetch.sh)
 *        fetch URL        download URL, print state and size
 */

#include <cstdio>
#include <cstdint>
#include <arpa/inet.h>
#include "../../app/page_fetch/fetch.h"
#include <w1/ask.h>

static int passed, failed;
static void check(bool ok, char const *what)
{
	ok ? passed++ : failed++;
	if (!ok) printf("FAILED: %s\n", what);
}

static void ask(char const *in, char const *url, char const *question)
{
	W1::Ask const a(in);
	bool const ok = url ? a.valid && !strcmp(a.url, url) && !strcmp(a.question, question) : !a.valid;
	if (!ok) printf("  got valid=%d [%s] [%s]\n", a.valid, a.url, a.question);
	check(ok, in);
}

int main(int argc, char **argv)
{
	curl_global_init(CURL_GLOBAL_DEFAULT);

	if (argc == 2) {
		auto r = Page_fetch::fetch(argv[1], "/etc/ssl/certs/ca-certificates.crt");
		printf("%s | %s | %s | %s | %zu bytes\n", r.state.c_str(), r.url.c_str(),
		       r.charset.c_str(), r.detail.c_str(), r.body.size());
		return 0;
	}

	ask("example.com", "https://example.com", "");
	ask("example.com what does it cost?", "https://example.com", "what does it cost?");
	ask("What is on https://example.com/a?b=1 today", "https://example.com/a?b=1", "What is on today");
	ask("price at shop.example.de?", "https://shop.example.de", "price at");
	ask("(http://example.org/x).", "http://example.org/x", "");
	ask("genode.org/news the newest release", "https://genode.org/news", "the newest release");
	ask("1.1.1.1", "https://1.1.1.1", "");
	ask("HTTPS://Example.com", "HTTPS://Example.com", "");
	ask("example.com/readme.txt", "https://example.com/readme.txt", "");
	ask("open notes.txt", nullptr, "");
	ask("what is 3.5 times 2", nullptr, "");
	ask("mail me@example.com", nullptr, "");
	ask("e.g. this", nullptr, "");
	ask("how are you today?", nullptr, "");
	ask("edit main.cc please", nullptr, "");
	ask("-bad.example.com", nullptr, "");
	ask("", nullptr, "");
	ask("ftp://example.com/x", nullptr, "");
	ask("javascript:alert(1)", nullptr, "");
	{ std::string s(600, 'a'); ask((s + ".com").c_str(), nullptr, ""); }

	auto priv = [] (char const *s) {
		sockaddr_storage st { }; sockaddr_in &a = reinterpret_cast<sockaddr_in &>(st); a.sin_family = AF_INET; inet_pton(AF_INET, s, &a.sin_addr);
		return Page_fetch::private_address(reinterpret_cast<sockaddr *>(&st)); };
	auto priv6 = [] (char const *s) {
		sockaddr_in6 a { }; a.sin6_family = AF_INET6; inet_pton(AF_INET6, s, &a.sin6_addr);
		return Page_fetch::private_address(reinterpret_cast<sockaddr *>(&a)); };
	for (char const *s : { "127.0.0.1", "10.0.3.1", "192.168.178.1", "172.16.0.1", "172.31.255.255",
	                       "169.254.169.254", "0.0.0.0", "100.64.0.1", "224.0.0.1", "255.255.255.255" })
		check(priv(s), s);
	for (char const *s : { "1.1.1.1", "172.32.0.1", "192.169.0.1", "100.128.0.1", "8.8.8.8" })
		check(!priv(s), s);
	for (char const *s : { "::1", "fe80::1", "fd00::1", "::ffff:192.168.0.1", "::" }) check(priv6(s), s);
	for (char const *s : { "2606:4700::1111", "::ffff:1.1.1.1" }) check(!priv6(s), s);

	check(Page_fetch::charset_of("text/html; charset=windows-1251") == "windows-1251", "charset");
	check(Page_fetch::charset_of("text/html; Charset=\"UTF-8\"; x") == "UTF-8", "quoted charset");
	check(Page_fetch::charset_of("text/html") == "", "no charset");

	auto get = [] (char const *path, bool local = true) {
		return Page_fetch::fetch(std::string("http://127.0.0.1:8099") + path, nullptr, local); };
	{ auto r = get("/ok");       check(r.state == "ok" && r.body.size() > 10 && r.charset == "windows-1251", "page"); }
	{ auto r = get("/redirect"); check(r.state == "ok" && r.url == "http://127.0.0.1:8099/ok", "redirect"); }
	{ auto r = get("/loop");     check(r.state == "failed", "redirect loop"); }
	{ auto r = get("/file");     check(r.state != "ok" && r.body.empty(), "redirect to file://"); }
	{ auto r = get("/big");      check(r.state == "too_large" && r.body.empty(), "endless page"); }
	{ auto r = get("/gzip");     check(r.state == "ok" && r.body == "<p>unpacked</p>", "gzip"); }
	{ auto r = get("/bomb");     check(r.state == "too_large", "compression bomb"); }
	{ auto r = get("/missing");  check(r.state == "http_error" && r.detail == "404", "404"); }
	{ auto r = get("/forbidden");check(r.state == "ok" && !r.body.empty(), "403 with page"); }
	{ auto r = get("/image");    check(r.state == "not_a_page" && r.detail == "image/png", "image"); }
	{ auto r = get("/ok", false);check(r.state == "private_address" && r.body.empty(), "local address refused"); }
	{ auto r = Page_fetch::fetch("http://127.0.0.1:1/", nullptr, true); check(r.state == "no_connection", "closed port"); }
	{ auto r = Page_fetch::fetch("gopher://example.com/", nullptr); check(r.state == "bad_address", "gopher"); }

	printf("%d passed, %d failed\n", passed, failed);
	return failed != 0;
}
