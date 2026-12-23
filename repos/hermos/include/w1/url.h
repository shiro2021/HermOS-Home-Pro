/*
 * \brief  Resolution of relative links (RFC 3986, section 5)
 */

#ifndef _W1__URL_H_
#define _W1__URL_H_

#include <w1/base.h>

namespace W1 {

	struct Url
	{
		Str scheme { }, host { }, path { }, query { };   /* 'host' includes user and port */
		bool has_host = false, has_query = false;

		static Url parse(Str s)
		{
			Url u;
			s = s.trimmed();
			for (size_t i = 0; i < s.n; i++) if (s.at(i) == '#') { s = s.sub(0, i); break; }

			if (alpha(s.at(0)))
				for (size_t i = 1; i < s.n; i++) {
					u8 const c = s.at(i);
					if (c == ':') { u.scheme = s.sub(0, i); s = s.from(i + 1); break; }
					if (!alpha(c) && !digit(c) && c != '+' && c != '-' && c != '.') break;
				}

			if (s.starts("//")) {
				u.has_host = true;
				s = s.from(2);
				size_t i = 0;
				while (i < s.n && s.at(i) != '/' && s.at(i) != '?') i++;
				u.host = s.sub(0, i);
				s = s.from(i);
			}
			size_t i = 0;
			while (i < s.n && s.at(i) != '?') i++;
			u.has_query = i < s.n;
			u.path  = s.sub(0, i);
			u.query = s.from(i + 1);
			return u;
		}

		bool web() const { return scheme.is("http") || scheme.is("https"); }
	};


	/**
	 * Append absolute form of 'ref' to 'out'
	 *
	 * \return resolved http(s) URL, or empty string for anything else
	 */
	static inline Str resolve_url(Text &out, Str const &base_url, Str const &ref_url)
	{
		Url const base = Url::parse(base_url);
		Url const ref  = Url::parse(ref_url);

		if (ref.scheme.n ? !ref.web() : !base.web())
			return Str();

		size_t const start = out.len();
		bool ok = true;
		auto put = [&] (Str const &s) {
			/* a space or control character never belongs into a URL */
			for (size_t i = 0; i < s.n; i++) {
				u8 const c = s.at(i);
				static char const hex[] = "0123456789ABCDEF";
				if (c <= 0x20 || c == 0x7f || c == '"' || c == '<' || c == '>' || c == '|') {
					if (c == '\n' || c == '\r' || c == '\t') continue;
					char const e[3] = { '%', hex[c >> 4], hex[c & 15] };
					ok &= out.append(e, 3);
				} else
					ok &= out.append(s.p + i, 1);
			}
		};

		put(ref.scheme.n ? ref.scheme : base.scheme);
		put("://");

		bool const own_host = ref.has_host;
		put(own_host ? ref.host : base.host);

		size_t const path_start = out.len();

		/* append path while removing "." and ".." segments */
		auto put_path = [&] (Str const &dir, Str const &path) {
			Str const parts[2] = { dir, path };
			for (Str const &part : parts)
				for (size_t i = 0; i < part.n; ) {
					if (part.at(i) == '/') i++;
					size_t const at = i;
					while (i < part.n && part.at(i) != '/') i++;
					Str const seg = part.sub(at, i - at);
					bool const final = (i == part.n);

					auto up = [&] {
						size_t l = out.len();
						while (l > path_start && out.str(l - 1, l).at(0) != '/') l--;
						out.rewind(l > path_start ? l - 1 : path_start);
					};
					if (seg == ".") { if (final) put("/"); continue; }
					if (seg == "..") { up(); if (final) put("/"); continue; }
					put("/");
					put(seg);
				}
			if (out.len() == path_start) put("/");
		};

		if (own_host || ref.path.at(0) == '/' || ref.path.at(0) == '\\')
			put_path(Str(), ref.path);
		else if (!ref.path.n)
			put_path(Str(), base.path);
		else {
			size_t cut = base.path.n;
			while (cut && base.path.at(cut - 1) != '/') cut--;
			put_path(base.path.sub(0, cut ? cut - 1 : 0), ref.path);
		}

		Url const &q = (ref.has_query || own_host || ref.path.n) ? ref : base;
		if (q.has_query) { put("?"); put(q.query); }

		if (!ok || out.len() - start > 2000) { out.rewind(start); return Str(); }
		return out.str(start, out.len());
	}
}

#endif /* _W1__URL_H_ */
