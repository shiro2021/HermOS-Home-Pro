/* A small, strict reader for JSON from the internet: limits on depth and number of values, no exceptions */
#ifndef _LYRA_ONLINE__JSON_H_
#define _LYRA_ONLINE__JSON_H_
#include <string>
#include <vector>
#include <utility>
#include <stdlib.h>
#include <string.h>

namespace Json {

	struct Value
	{
		std::string text { };                                   /* of a string or a number */
		std::vector<Value> list { };
		std::vector<std::pair<std::string, Value>> fields { };
		Value const &operator [] (char const *k) const { static Value const none { }; for (auto const &f : fields) if (f.first == k) return f.second; return none; }
		long long number() const { char *e = nullptr; double const d = strtod(text.c_str(), &e); return e == text.c_str() || !(d > -1e15 && d < 1e15) ? 0 : (long long)d; }
		std::string const &first() const { return text.empty() && !list.empty() ? list[0].text : text; }     /* a value that may also be a list of them */
	};

	struct Reader
	{
		char const *p, *e; int depth { 0 }; size_t values { 0 };
		void space() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
		static void utf8(std::string &o, unsigned c)
		{
			if (c < 0x80) o += char(c);
			else if (c < 0x800) { o += char(0xc0 | c >> 6); o += char(0x80 | (c & 63)); }
			else if (c < 0x10000) { o += char(0xe0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
			else { o += char(0xf0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
		}
		bool hex(unsigned &v)
		{
			if (e - p < 4) return false;
			v = 0; for (int i = 0; i < 4; i++, p++) { char const c = *p; int const d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; if (d < 0) return false; v = v*16 + unsigned(d); }
			return true;
		}
		bool string(std::string &o)
		{
			if (p >= e || *p != '"') return false;
			for (p++; p < e && *p != '"'; ) {
				if (*p != '\\') { o += *p++; continue; }
				if (++p >= e) return false;
				char const c = *p++;
				if (strchr("nrtbf", c) && c) { o += ' '; continue; }
				if (c != 'u') { o += c; continue; }
				unsigned v; if (!hex(v)) return false;
				if (v >= 0xd800 && v < 0xdc00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') { p += 2; unsigned l; if (!hex(l)) return false; v = l >= 0xdc00 && l < 0xe000 ? 0x10000 + ((v - 0xd800) << 10) + (l - 0xdc00) : 0xfffd; }
				if (v >= 0xd800 && v < 0xe000) v = 0xfffd;
				if (v) utf8(o, v);
			}
			if (p >= e) return false;
			p++; return true;
		}
		bool value(Value &v)
		{
			if (++values > 300000 || depth > 40) return false;
			space(); if (p >= e) return false;
			if (*p == '"') return string(v.text);
			if (*p == '{' || *p == '[') {
				char const end = *p == '{' ? '}' : ']'; p++; depth++; space(); if (p < e && *p == end) { p++; depth--; return true; }
				for (;;) {
					if (end == '}') { v.fields.emplace_back(); space(); if (!string(v.fields.back().first)) return false; space(); if (p >= e || *p++ != ':') return false; if (!value(v.fields.back().second)) return false; }
					else { v.list.emplace_back(); if (!value(v.list.back())) return false; }
					space(); if (p >= e) return false;
					if (*p == ',') { p++; continue; }
					if (*p == end) { p++; depth--; return true; }
					return false;
				}
			}
			while (p < e && *p && !strchr(",]} \n\r\t", *p)) { if (v.text.size() > 60) return false; v.text += *p++; }
			if (v.text == "null" || v.text == "false") v.text.clear();
			return p >= e || *p;
		}
	};
	static inline bool parse(std::string const &s, Value &v) { Reader r { s.data(), s.data() + s.size() }; v = Value(); return r.value(v); }
}
#endif
