/*
 * \brief  Allocation, string, and text-encoding helpers of the F1 web engine
 *
 * This header is freestanding on purpose: no libc, no STL, no exceptions, no
 * floating point. The same code runs as native Genode component and in the
 * host-side test suite.
 */

#ifndef _F1__BASE_H_
#define _F1__BASE_H_

namespace F1 {

	using size_t = decltype(sizeof(0));
	using u8     = unsigned char;
	using u16    = unsigned short;
	using u32    = unsigned;
	using u64    = unsigned long long;

	struct Str;
	struct Arena;
	struct Text;

	static inline bool space(u8 c)
	{
		return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
	}

	static inline bool digit(u8 c) { return c >= '0' && c <= '9'; }

	static inline bool alpha(u8 c)
	{
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
	}

	static inline u8 lower(u8 c)
	{
		return (c >= 'A' && c <= 'Z') ? u8(c + 32) : c;
	}

	template <typename T> static inline T min(T a, T b) { return a < b ? a : b; }
	template <typename T> static inline T max(T a, T b) { return a > b ? a : b; }
}


/**
 * Non-owning piece of text
 */
struct F1::Str
{
	char const *p = nullptr;
	size_t      n = 0;

	constexpr Str() { }
	constexpr Str(char const *p, size_t n) : p(p), n(n) { }

	template <size_t N>
	constexpr Str(char const (&lit)[N]) : p(lit), n(N - 1) { }

	u8 at(size_t i) const { return i < n ? u8(p[i]) : u8(0); }

	bool empty() const { return !n; }

	Str from(size_t i) const { return i < n ? Str(p + i, n - i) : Str(); }

	Str sub(size_t i, size_t len) const
	{
		if (i >= n) return Str();
		return Str(p + i, min(len, n - i));
	}

	Str trimmed() const
	{
		size_t a = 0, b = n;
		while (a < b && space(u8(p[a])))     a++;
		while (b > a && space(u8(p[b - 1]))) b--;
		return Str(p + a, b - a);
	}

	bool operator == (Str const &o) const
	{
		if (n != o.n) return false;
		for (size_t i = 0; i < n; i++)
			if (p[i] != o.p[i]) return false;
		return true;
	}

	/* ASCII case-insensitive comparison */
	bool is(Str const &o) const { return n == o.n && starts(o); }

	bool starts(Str const &o) const
	{
		if (n < o.n) return false;
		for (size_t i = 0; i < o.n; i++)
			if (lower(u8(p[i])) != lower(u8(o.p[i]))) return false;
		return true;
	}

	static constexpr size_t NONE = ~size_t(0);

	size_t find(Str const &o, size_t start = 0) const
	{
		if (!o.n || o.n > n) return NONE;
		for (size_t i = start; i + o.n <= n; i++)
			if (lower(u8(p[i])) == lower(u8(o.p[0])) && sub(i, o.n).starts(o))
				return i;
		return NONE;
	}

	bool contains(Str const &o) const { return find(o) != NONE; }
};


/**
 * Fixed-size memory pool, never grows, released as a whole
 */
struct F1::Arena
{
	char * const _base;
	size_t const _size;
	size_t       _used = 0;

	Arena(char *base, size_t size) : _base(base), _size(size) { }

	Arena(Arena const &) = delete;
	Arena &operator = (Arena const &) = delete;

	/**
	 * Return zero-initialized array, or nullptr if exhausted
	 */
	template <typename T> T *array(size_t count)
	{
		size_t const at = (_used + 15) & ~size_t(15);

		if (at > _size || count > (_size - at)/sizeof(T))
			return nullptr;

		_used = at + count*sizeof(T);

		for (size_t i = 0; i < count*sizeof(T); i++)
			_base[at + i] = 0;

		return reinterpret_cast<T *>(_base + at);
	}

	size_t avail() const
	{
		size_t const at = (_used + 15) & ~size_t(15);
		return at < _size ? _size - at : 0;
	}
};


/**
 * Append-only UTF-8 text buffer
 */
struct F1::Text
{
	char  *_buf = nullptr;
	size_t _cap = 0;
	size_t _len = 0;
	bool   full = false;

	void init(Arena &arena, size_t cap)
	{
		_buf = arena.array<char>(cap);
		_cap = _buf ? cap : 0;
	}

	size_t len() const { return _len; }

	char last() const { return _len ? _buf[_len - 1] : 0; }

	void rewind(size_t len) { if (len < _len) _len = len; }

	Str str(size_t from, size_t to) const
	{
		if (to > _len)  to = _len;
		if (from >= to) return Str();
		return Str(_buf + from, to - from);
	}

	/* appends all or nothing so that no UTF-8 sequence is ever cut */
	bool append(char const *s, size_t n)
	{
		if (n > _cap - _len) { full = true; return false; }
		for (size_t i = 0; i < n; i++) _buf[_len + i] = s[i];
		_len += n;
		return true;
	}

	bool append(Str const &s) { return append(s.p, s.n); }

	void codepoint(u32 c)
	{
		char b[4];
		if (c < 0x80) {
			b[0] = char(c);
			append(b, 1);
		} else if (c < 0x800) {
			b[0] = char(0xc0 | (c >> 6));
			b[1] = char(0x80 | (c & 63));
			append(b, 2);
		} else if (c < 0x10000) {
			b[0] = char(0xe0 | (c >> 12));
			b[1] = char(0x80 | ((c >> 6) & 63));
			b[2] = char(0x80 | (c & 63));
			append(b, 3);
		} else {
			b[0] = char(0xf0 | (c >> 18));
			b[1] = char(0x80 | ((c >> 12) & 63));
			b[2] = char(0x80 | ((c >> 6) & 63));
			b[3] = char(0x80 | (c & 63));
			append(b, 4);
		}
	}
};


namespace F1 {

	enum class Charset { UTF8, CP1252, CP1251, UNSUPPORTED };

	/**
	 * Decode one UTF-8 character, strict (no overlong forms or surrogates)
	 *
	 * \return number of consumed bytes, 0 if invalid
	 */
	static inline unsigned decode_utf8(Str const &s, size_t i, u32 &cp)
	{
		u8 const a = s.at(i);
		if (a < 0x80) { cp = a; return 1; }

		unsigned const len = (a >= 0xc2 && a < 0xe0) ? 2
		                   : (a >= 0xe0 && a < 0xf0) ? 3
		                   : (a >= 0xf0 && a < 0xf5) ? 4 : 0;
		if (!len || i + len > s.n) return 0;

		cp = a & (0xffu >> (len + 1));
		for (unsigned k = 1; k < len; k++) {
			u8 const c = s.at(i + k);
			if ((c & 0xc0) != 0x80) return 0;
			cp = (cp << 6) | (c & 63);
		}

		if (len == 3 && (cp < 0x800 || (cp >= 0xd800 && cp < 0xe000))) return 0;
		if (len == 4 && (cp < 0x10000 || cp > 0x10ffff))               return 0;
		return len;
	}

	static inline u32 cp1252(u8 c)
	{
		static u16 const map[32] = {
			0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
			0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd, 0x017d, 0xfffd,
			0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
			0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0xfffd, 0x017e, 0x0178 };
		return (c >= 0x80 && c < 0xa0) ? map[c - 0x80] : c;
	}

	static inline u32 cp1251(u8 c)
	{
		static u16 const map[64] = {
			0x0402, 0x0403, 0x201a, 0x0453, 0x201e, 0x2026, 0x2020, 0x2021,
			0x20ac, 0x2030, 0x0409, 0x2039, 0x040a, 0x040c, 0x040b, 0x040f,
			0x0452, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
			0xfffd, 0x2122, 0x0459, 0x203a, 0x045a, 0x045c, 0x045b, 0x045f,
			0x00a0, 0x040e, 0x045e, 0x0408, 0x00a4, 0x0490, 0x00a6, 0x00a7,
			0x0401, 0x00a9, 0x0404, 0x00ab, 0x00ac, 0x00ad, 0x00ae, 0x0407,
			0x00b0, 0x00b1, 0x0406, 0x0456, 0x0491, 0x00b5, 0x00b6, 0x00b7,
			0x0451, 0x2116, 0x0454, 0x00bb, 0x0458, 0x0405, 0x0455, 0x0457 };
		if (c < 0x80) return c;
		return c < 0xc0 ? map[c - 0x80] : 0x0410u + (c - 0xc0u);
	}

	/**
	 * Characters that are invisible or able to disguise text
	 *
	 * Control characters, zero-width characters, direction overrides, soft
	 * hyphens, byte-order marks, and the "tag" block, which can smuggle
	 * instructions to an AI past a human reader.
	 */
	static inline bool invisible(u32 c)
	{
		return (c < 0x20 && c != '\n' && c != '\t')
		    || (c >= 0x7f && c < 0xa0)
		    ||  c == 0xad || c == 0x61c || c == 0x180e || c == 0xfeff
		    || (c >= 0x200b && c <= 0x200f)
		    || (c >= 0x2028 && c <= 0x202e)
		    || (c >= 0x2060 && c <= 0x206f)
		    || (c >= 0xfff0 && c <= 0xfffb)
		    || (c >= 0xe0000 && c <= 0xe0fff);
	}

	/**
	 * Lower-case letter for Latin, Greek, and Cyrillic
	 */
	static inline u32 fold(u32 c)
	{
		if (c < 0x80) return lower(u8(c));
		if (c >= 0xc0 && c <= 0xde && c != 0xd7)     return c + 32;
		if (c >= 0x100 && c < 0x130)                 return c | 1;
		if (c >= 0x391 && c <= 0x3a9)                return c + 32;
		if (c >= 0x410 && c <= 0x42f)                return c + 32;
		if (c >= 0x400 && c <= 0x40f)                return c + 80;
		return c;
	}

	/**
	 * True for characters that belong to words
	 */
	static inline bool word_char(u32 c)
	{
		if (c < 0x80) return alpha(u8(c)) || digit(u8(c));
		if (c < 0xc0) return c == 0xaa || c == 0xb5 || c == 0xba;
		if (c == 0xd7 || c == 0xf7) return false;
		if (c >= 0x2000 && c < 0x2c00) return false;   /* punctuation, symbols */
		if (c >= 0x3000 && c < 0x3040) return false;
		if (c >= 0xff00 && c < 0xff10) return false;
		return c != 0xfffd;
	}
}

#endif /* _F1__BASE_H_ */
