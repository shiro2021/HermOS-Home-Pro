/*
 * \brief  Search the web without an account: DuckDuckGo's page without scripts
 *
 * Freestanding, also used by the host tests. The search engine sees the words, nothing else: page_fetch
 * sends no cookies.
 */

#ifndef _W1__SEARCH_H_
#define _W1__SEARCH_H_

namespace W1 { namespace Search {

	static inline bool starts(char const *s, char const *prefix)
	{
		while (*prefix) if (*s++ != *prefix++) return false;
		return true;
	}

	static inline int hex(char c)
	{
		return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
		     : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
	}

	/* start of the host name within an address */
	static inline char const *host(char const *url)
	{
		for (char const *p = url; *p; p++) if (p[0] == '/' && p[1] == '/') return p + 2;
		return url;
	}

	static inline unsigned host_len(char const *h)
	{
		unsigned n = 0;
		while (h[n] && h[n] != '/' && h[n] != '?' && h[n] != '#' && h[n] != ':') n++;
		return n;
	}

	/* 'domain' itself or a name below it */
	static inline bool host_is(char const *h, char const *domain)
	{
		unsigned const n = host_len(h);
		unsigned d = 0; while (domain[d]) d++;
		if (n < d || (n > d && h[n - d - 1] != '.')) return false;
		for (unsigned i = 0; i < d; i++) if ((h[n - d + i] | 32) != (domain[i] | 32)) return false;
		return true;
	}

	static inline bool same_host(char const *a, char const *b)
	{
		char const *x = host(a), *y = host(b);
		unsigned const n = host_len(x);
		if (host_len(y) != n) return false;
		for (unsigned i = 0; i < n; i++) if ((x[i] | 32) != (y[i] | 32)) return false;
		return true;
	}

	/* address of the result page for 'words', false if they do not fit */
	static inline bool address(char *out, unsigned cap, char const *words)
	{
		static char const hexd[] = "0123456789ABCDEF";
		unsigned n = 0;
		for (char const *b = "https://html.duckduckgo.com/html/?q="; *b; b++) if (n + 1 < cap) out[n++] = *b;
		while (*words == ' ') words++;
		for (char const *p = words; *p; p++) {
			if (n + 4 >= cap) { out[n] = 0; return false; }
			unsigned char const c = (unsigned char)*p;
			bool const plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
			                || c == '-' || c == '_' || c == '.' || c == '~';
			if (plain)         out[n++] = char(c);
			else if (c == ' ') out[n++] = '+';
			else { out[n++] = '%'; out[n++] = hexd[c >> 4]; out[n++] = hexd[c & 15]; }
		}
		out[n] = 0;
		return true;
	}

	/*
	 * Destination of a result link: DuckDuckGo names it in the 'uddg' parameter of its redirect page.
	 * False for the search engine's own links and for advertisements.
	 */
	static inline bool destination(char *out, unsigned cap, char const *link)
	{
		char const *p = nullptr;
		if (starts(link, "https://duckduckgo.com/l/") || starts(link, "https://html.duckduckgo.com/l/")) p = link;
		if (!p) return false;
		for (; *p; p++) if ((*p == '?' || *p == '&') && starts(p + 1, "uddg=")) break;
		if (!*p) return false;
		p += 6;
		unsigned n = 0;
		for (; *p && *p != '&'; p++) {
			if (n + 1 >= cap) return false;
			if (*p == '%' && hex(p[1]) >= 0 && hex(p[2]) >= 0) { out[n++] = char(hex(p[1])*16 + hex(p[2])); p += 2; }
			else out[n++] = *p;
		}
		out[n] = 0;
		for (unsigned i = 0; i < n; i++) if ((unsigned char)out[i] <= ' ') return false;
		if (!starts(out, "https://") && !starts(out, "http://")) return false;
		char const *h = host(out);
		return !host_is(h, "duckduckgo.com");
	}
} }

#endif /* _W1__SEARCH_H_ */
