/*
 * \brief  Download a single web page
 *
 * One GET request without cookies, credentials, scripts, or sub resources.
 * The code depends on nothing but libcurl and the C library, so the very same
 * code is tested on the host (src/test/w1_host/fetch.cc).
 */

#ifndef _PAGE_FETCH__FETCH_H_
#define _PAGE_FETCH__FETCH_H_

#include <curl/curl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <string>
#include <cstring>
#include <strings.h>

namespace Page_fetch {

	/* config 'max_bytes': the W1 browser's downloaders take scripts of several MB */
	inline size_t MAX_PAGE = 3*1024*1024;

	struct Result
	{
		/* ok, no_network, no_host, no_connection, bad_certificate, timeout, too_large,
		 * private_address, http_error, not_a_page, bad_address, failed */
		std::string state   { "failed" };
		std::string url     { };   /* after redirects */
		std::string charset { };
		std::string detail  { };
		std::string body    { };
	};

	struct Context
	{
		std::string &body;
		bool too_large     = false;
		bool no_page       = false;   /* a file, only its beginning came */
		CURL *curl         = nullptr;
		bool blocked       = false;
		bool allow_private = false;   /* host tests only */
	};

	/*
	 * A web page must not be able to redirect the fetcher to the user's router
	 * or to other devices at home.
	 */
	static inline bool private_ipv4(uint32_t a)
	{
		auto in = [&] (uint32_t net, unsigned bits) { return (a >> (32 - bits)) == (net >> (32 - bits)); };
		return in(0x00000000, 8)  || in(0x0a000000, 8)  || in(0x64400000, 10)
		    || in(0x7f000000, 8)  || in(0xa9fe0000, 16) || in(0xac100000, 12)
		    || in(0xc0a80000, 16) || in(0xc6120000, 15) || in(0xe0000000, 3);
	}

	static inline bool private_address(sockaddr const *sa)
	{
		if (sa->sa_family == AF_INET) {
			sockaddr_in in4 { };
			memcpy(&in4, sa, sizeof(in4));
			return private_ipv4(ntohl(in4.sin_addr.s_addr));
		}
		if (sa->sa_family == AF_INET6) {
			sockaddr_in6 in6 { };
			memcpy(&in6, sa, sizeof(in6));
			unsigned char const *b = in6.sin6_addr.s6_addr;
			static unsigned char const mapped[12] = { 0,0,0,0, 0,0,0,0, 0,0,0xff,0xff };
			if (!memcmp(b, mapped, 12))
				return private_ipv4(uint32_t(b[12]) << 24 | uint32_t(b[13]) << 16
				                  | uint32_t(b[14]) << 8  | uint32_t(b[15]));
			return (b[0] & 0xe0) != 0x20;   /* only 2000::/3 is the public internet */
		}
		return true;
	}

	static curl_socket_t open_socket(void *p, curlsocktype, curl_sockaddr *addr)
	{
		Context &ctx = *static_cast<Context *>(p);
		if (!ctx.allow_private && private_address(&addr->addr)) {
			ctx.blocked = true;
			return CURL_SOCKET_BAD;
		}
		return socket(addr->family, addr->socktype, addr->protocol);
	}

	static inline bool text_type(std::string const &);

	static size_t receive(char *data, size_t size, size_t n, void *p)
	{
		Context &ctx = *static_cast<Context *>(p);
		size_t const len = size*n;
		if (ctx.curl && ctx.body.empty()) {
			char *type = nullptr; curl_easy_getinfo(ctx.curl, CURLINFO_CONTENT_TYPE, &type);
			if (type && !text_type(type)) { ctx.no_page = true; return 0; }
		}
		if (ctx.body.size() + len > MAX_PAGE) { ctx.too_large = true; return 0; }
		ctx.body.append(data, len);
		return len;
	}

	/* "text/html; charset=windows-1251" */
	static inline std::string charset_of(std::string const &type)
	{
		std::string out;
		for (size_t i = 0; i + 8 <= type.size(); i++) {
			if (strncasecmp(type.c_str() + i, "charset=", 8)) continue;
			for (size_t k = i + 8; k < type.size() && out.size() < 31; k++) {
				char const c = type[k];
				bool const ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				             || (c >= '0' && c <= '9') || c == '-' || c == '_';
				if (ok) out += c;
				else if (!out.empty()) break;
				else if (c != '"' && c != '\'' && c != ' ') break;
			}
			break;
		}
		return out;
	}

	static inline bool text_type(std::string const &type)
	{
		auto starts = [&] (char const *s) { return !strncasecmp(type.c_str(), s, strlen(s)); };
		/* scripts too: the W1 browser runs them in a cell without network */
		return type.empty() || starts("text/") || starts("application/xhtml") || starts("application/xml")
		    || starts("application/javascript") || starts("application/x-javascript")
		    || starts("application/ecmascript") || starts("application/json");
	}

	static inline Result fetch(std::string const &url, char const *ca_file, bool allow_private = false)
	{
		Result r { };
		r.url = url;

		CURL *c = curl_easy_init();
		if (!c) return r;

		Context ctx { .body = r.body, .curl = c, .allow_private = allow_private };

		curl_easy_setopt(c, CURLOPT_URL, url.c_str());
		curl_easy_setopt(c, CURLOPT_USERAGENT, "Mozilla/5.0 (compatible; HermOS-W1/0.4; page reader)");
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR,       "http,https");
		curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(c, CURLOPT_MAXREDIRS,      5L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
		if (ca_file) curl_easy_setopt(c, CURLOPT_CAINFO, ca_file);
		curl_easy_setopt(c, CURLOPT_NOPROXY, "*");
		curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
		curl_easy_setopt(c, CURLOPT_TIMEOUT,        30L);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
		curl_easy_setopt(c, CURLOPT_WRITEDATA, &ctx);
		curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, open_socket);
		curl_easy_setopt(c, CURLOPT_OPENSOCKETDATA, &ctx);
		/* whatever compression this libcurl was built with, none at worst */
		curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");

		curl_slist *headers = curl_slist_append(nullptr, "Accept: text/html,application/xhtml+xml;q=0.9,application/json;q=0.8,text/*;q=0.5,*/*;q=0.1");
		curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);

		CURLcode const res = curl_easy_perform(c);

		long  http = 0;
		char *type = nullptr, *effective = nullptr;
		curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
		curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE,  &type);
		curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &effective);

		std::string const content_type = type ? type : "";
		if (effective && *effective) r.url = effective;
		r.charset = charset_of(content_type);

		if      (ctx.blocked)   r.state = "private_address";
		else if (ctx.no_page && http < 400) { r.state = "not_a_page"; r.detail = content_type.substr(0, content_type.find(';')); }
		else if (ctx.no_page)   { r.state = "http_error"; r.detail = std::to_string(http); }
		else if (ctx.too_large) r.state = "too_large";
		else switch (res) {
		case CURLE_OK:
			if (http >= 400) { r.state = "http_error"; r.detail = std::to_string(http); }
			else if (!text_type(content_type)) {
				r.state = "not_a_page";
				r.detail = content_type.substr(0, content_type.find(';')); }
			else r.state = "ok";
			break;
		case CURLE_COULDNT_RESOLVE_HOST:    r.state = "no_host";         break;
		case CURLE_COULDNT_CONNECT:         r.state = "no_connection";   break;
		case CURLE_OPERATION_TIMEDOUT:      r.state = "timeout";         break;
		case CURLE_PEER_FAILED_VERIFICATION:r.state = "bad_certificate"; break;
		case CURLE_URL_MALFORMAT:
		case CURLE_UNSUPPORTED_PROTOCOL:    r.state = "bad_address";     break;
		default: r.state = "failed"; r.detail = curl_easy_strerror(res); break;
		}

		/*
		 * The body of an error page or of a foreign file is of no use. The page of
		 * a server that refuses robots or asks for a login is: W1 tells them apart.
		 */
		if (r.state == "http_error" && !r.body.empty() && text_type(content_type)
		 && (http == 401 || http == 403 || http == 429)) r.state = "ok";
		if (r.state != "ok") r.body.clear();

		curl_slist_free_all(headers);
		curl_easy_cleanup(c);
		return r;
	}
}

#endif /* _PAGE_FETCH__FETCH_H_ */
