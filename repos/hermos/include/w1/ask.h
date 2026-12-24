/*
 * \brief  Find the web address in what the user typed
 *
 * "example.com what does it cost?" and "What does it cost on https://example.com/x?"
 * both yield an address and a question. Anything without an address is not
 * for W1. The header is freestanding, it is also used by the host tests.
 */

#ifndef _W1__ASK_H_
#define _W1__ASK_H_

namespace W1 { struct Ask; }


struct W1::Ask
{
	enum { MAX = 512 };

	char url[MAX + 16]  { };   /* always with scheme */
	char question[MAX]  { };
	bool valid = false;

	static bool _space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
	static bool _alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
	static bool _digit(char c) { return c >= '0' && c <= '9'; }
	static char _lower(char c) { return (c >= 'A' && c <= 'Z') ? char(c + 32) : c; }

	static bool _equal(char const *s, unsigned n, char const *lit)
	{
		unsigned i = 0;
		for (; i < n && lit[i]; i++) if (_lower(s[i]) != lit[i]) return false;
		return i == n && !lit[i];
	}

	static bool _starts(char const *s, unsigned n, char const *lit)
	{
		unsigned i = 0;
		for (; lit[i]; i++) if (i >= n || _lower(s[i]) != lit[i]) return false;
		return true;
	}

	/* names like "notes.txt" are files, not hosts */
	static bool _file_ending(char const *s, unsigned n)
	{
		static char const *const endings[] = {
			"txt", "pdf", "doc", "docx", "xls", "xlsx", "odt", "png", "jpg", "jpeg",
			"gif", "svg", "zip", "tar", "gz", "xz", "iso", "img", "html", "htm", "xml",
			"json", "js", "ts", "css", "cc", "cpp", "hpp", "mk", "md", "py", "sh", "rs",
			"exe", "mp3", "mp4", "wav", "run", "log", "conf", "csv" };
		for (char const *e : endings) if (_equal(s, n, e)) return true;
		return false;
	}

	static unsigned _scheme_len(char const *s, unsigned n)
	{
		return _starts(s, n, "https://") ? 8 : _starts(s, n, "http://") ? 7 : 0;
	}

	/* host name (or IPv4 address) up to '/', '?', '#', or ':' */
	static bool _host_like(char const *s, unsigned n, bool scheme)
	{
		unsigned host = 0;
		while (host < n && s[host] != '/' && s[host] != '?' && s[host] != '#' && s[host] != ':') host++;
		if (!host || host > 253) return false;

		unsigned label = 0, dots = 0, last_dot = 0;
		bool digits_only = true;
		for (unsigned i = 0; i < host; i++) {
			char const c = s[i];
			if (c == '.') {
				if (!label || s[i - 1] == '-') return false;
				label = 0; dots++; last_dot = i;
				continue;
			}
			if (!_alpha(c) && !_digit(c) && c != '-') return false;
			if (c == '-' && !label) return false;
			if (!_digit(c)) digits_only = false;
			label++;
		}
		if (!label || s[host - 1] == '-') return false;
		if (scheme) return true;
		if (!dots)  return false;

		if (digits_only) return dots == 3;        /* 3.5 is a number */

		unsigned const tld = host - last_dot - 1;
		if (tld < 2) return false;                /* "e.g." */
		if (_starts(s + last_dot + 1, tld, "xn--")) return true;
		for (unsigned i = last_dot + 1; i < host; i++) if (!_alpha(s[i])) return false;

		return host < n || !_file_ending(s + last_dot + 1, tld);
	}

	explicit Ask(char const *in)
	{
		unsigned len = 0;
		while (in[len]) len++;
		if (len >= MAX) return;

		for (unsigned i = 0; i < len; ) {
			while (i < len && _space(in[i])) i++;
			unsigned begin = i;
			while (i < len && !_space(in[i])) i++;
			unsigned end = i;

			while (begin < end && (in[begin] == '(' || in[begin] == '<' || in[begin] == '"' || in[begin] == '\'')) begin++;
			while (begin < end) {
				char const c = in[end - 1];
				if (c != '.' && c != ',' && c != ';' && c != ':' && c != '!' && c != '?'
				 && c != ')' && c != '>' && c != '"' && c != '\'') break;
				end--;
			}
			if (begin >= end) continue;

			unsigned const n = end - begin, scheme = _scheme_len(in + begin, n);
			if (!_host_like(in + begin + scheme, n - scheme, scheme)) continue;

			unsigned u = 0;
			if (!scheme) for (char const *p = "https://"; *p; p++) url[u++] = *p;
			for (unsigned k = begin; k < end; k++) url[u++] = in[k];
			url[u] = 0;

			/* everything else is the question, with single spaces */
			unsigned q = 0;
			auto append = [&] (unsigned from, unsigned to) {
				for (unsigned k = from; k < to; k++) {
					if (_space(in[k])) { if (q && question[q - 1] != ' ') question[q++] = ' '; }
					else question[q++] = in[k];
				}
			};
			append(0, begin);
			append(i, len);

			while (q && question[q - 1] == ' ') q--;
			question[q] = 0;
			bool word = false;
			for (unsigned k = 0; k < q; k++)
				if (_alpha(question[k]) || _digit(question[k]) || (unsigned char)question[k] >= 0x80) word = true;
			if (!word) question[0] = 0;

			valid = true;
			return;
		}
	}
};

#endif /* _W1__ASK_H_ */
