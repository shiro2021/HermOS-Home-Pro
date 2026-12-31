/*
 * \brief  System > Updates: what the newest version is, and where an update stands
 *
 * Pure logic without Genode, host-tested in src/test/update_host. The work is done by three
 * programs that see only their part (update_fetch: network and one folder; update_writer: the free
 * system area; update_writer in "switch" mode: the boot partition).
 */
#ifndef _DESKTOP_BUILDER__UPDATES_H_
#define _DESKTOP_BUILDER__UPDATES_H_

#include <stdint.h>
#include <stddef.h>

namespace Updates {

	/* the version of this system, the only place where it is written */
	#define HERMOS_VERSION "11.21"

	/* "11.15" -> 11015; 0: not a version */
	static inline unsigned number(char const *v)
	{
		unsigned a = 0, b = 0, digits = 0;
		for (; *v >= '0' && *v <= '9' && digits < 4; ++v, ++digits) a = a * 10 + unsigned(*v - '0');
		if (!digits || *v != '.') return 0;
		++v; digits = 0;
		for (; *v >= '0' && *v <= '9' && digits < 3; ++v, ++digits) b = b * 10 + unsigned(*v - '0');
		if (!digits || (*v && *v != '\n')) return 0;
		return a * 1000 + b;
	}

	/* the description of a release: "HERMOS-UPDATE 1", then key=value lines */
	struct Info
	{
		char     version[16] { }, file[96] { }, sha256[65] { }, news[3][88] { };
		uint64_t size { 0 };
		int      news_count { 0 };
		bool     valid { false };

		static bool _is(char const *s, char const *k) { while (*k) if (*s++ != *k++) return false; return true; }

		static void _take(char *out, size_t cap, char const *s, char const *end)
		{
			size_t n = 0;
			for (; s < end && n + 1 < cap; ++s) if ((unsigned char)*s >= 0x20) out[n++] = *s;
			out[n] = 0;
		}

		void read(char const *s)
		{
			*this = Info();
			if (!_is(s, "HERMOS-UPDATE 1\n")) return;
			for (s += 16; *s; ) {
				char const *e = s; while (*e && *e != '\n') ++e;
				if      (_is(s, "version=")) _take(version, sizeof version, s + 8, e);
				else if (_is(s, "file="))    _take(file, sizeof file, s + 5, e);
				else if (_is(s, "sha256="))  _take(sha256, sizeof sha256, s + 7, e);
				else if (_is(s, "size="))    { size = 0; for (char const *p = s + 5; p < e && *p >= '0' && *p <= '9' && size < (1ull << 40); ++p) size = size * 10 + unsigned(*p - '0'); }
				else if (_is(s, "news=") && news_count < 3) _take(news[news_count++], sizeof news[0], s + 5, e);
				s = *e ? e + 1 : e;
			}
			int hex = 0;
			while (hex < 64 && ((sha256[hex] >= '0' && sha256[hex] <= '9') || (sha256[hex] >= 'a' && sha256[hex] <= 'f'))) ++hex;
			/* the file name continues the address of the releases: no other server, no way up */
			bool name_ok = file[0] != 0 && file[0] != '/';
			for (char const *p = file; *p; ++p) {
				bool const c = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' || *p == '/';
				if (!c || (p[0] == '.' && p[1] == '.')) name_ok = false;
			}
			valid = number(version) && hex == 64 && name_ok && size > 64*1024 && size % 512 == 0 && size <= (3ull << 30) - 4096;
		}
	};

	enum Step { IDLE, LOOK, CURRENT, AVAILABLE, LOAD, INSTALL, SWITCH, READY, FAILED };

	/* one line of a program's state report: "<run> <word> <word> ..."; false: of another run */
	struct State
	{
		char word[24] { }, arg[24] { };
		unsigned percent { 0 };
		bool done { false }, ok { false };

		bool read(char const *s, unsigned run)
		{
			unsigned r = 0; bool any = false;
			for (; *s >= '0' && *s <= '9'; ++s) { r = r * 10 + unsigned(*s - '0'); any = true; }
			if (!any || r != run || *s != ' ') return false;
			++s;
			auto take = [&] (char *out, size_t cap) {
				size_t n = 0; while (*s && *s != ' ' && *s != '\n') { if (n + 1 < cap) out[n++] = *s; ++s; }
				out[n] = 0; if (*s == ' ') ++s; };
			take(word, sizeof word); take(arg, sizeof arg);
			percent = 0; for (char const *p = arg; *p >= '0' && *p <= '9' && percent < 101; ++p) percent = percent * 10 + unsigned(*p - '0');
			if (percent > 100) percent = 100;
			done = Info::_is(word, "done"); ok = done && Info::_is(arg, "ok") && !arg[2];
			return word[0] != 0;
		}
	};

	/* what went wrong, for people */
	static inline char const *reason(char const *code)
	{
		static struct { char const *code, *text; } const t[] = {
			{ "no_network",      "no internet connection. Check System > Network" },
			{ "interrupted",     "the connection broke off. Click to continue where it stopped" },
			{ "bad_certificate", "the server could not prove who it is. Check the clock" },
			{ "not_found",       "there is no update file for this version yet" },
			{ "disk_full",       "not enough space on the data partition" },
			{ "too_large",       "the file is larger than announced" },
			{ "damaged_file",    "the download was damaged. Click to download it again" },
			{ "file_unreadable", "the downloaded file cannot be read" },
			{ "write_failed",    "the disk refused to write" },
			{ "verify_failed",   "the disk did not keep what was written" },
			{ "no_area",         "the second system area is not reachable" },
			{ "no_folder",       "the data partition is not reachable" },
			{ "no_env",          "the boot partition has no start settings" } };
		for (auto const &e : t) {
			char const *a = e.code, *b = code; while (*a && *a == *b) { ++a; ++b; }
			if (!*a && !*b) return e.text;
		}
		return "an unexpected error";
	}
}

#endif /* _DESKTOP_BUILDER__UPDATES_H_ */
