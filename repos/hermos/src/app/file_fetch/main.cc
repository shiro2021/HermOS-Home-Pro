/*
 * \brief  Downloads files into Videos, Music, and Downloads for Iris
 *
 * The only part of Iris that can write files, and only into these three folders. It never sees a web
 * page: the person clicks "Download" in Iris, Iris hands over the address. Requests arrive in the file
 * /load/request: "<number>\n<url>\n", or "<number>\ncancel\n" for the download with this number.
 * Report "state", one line: "<number> load <have> <size> <folder>/<name>" (size 0: unknown), or
 * "<number> done <ok or reason> <folder>/<name>".
 */

#include <base/attached_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <report_session/connection.h>
#include <util/string.h>
#include <time.h>
#include "load.h"

namespace {
	struct State
	{
		Report::Connection report; Genode::Attached_dataspace ds; size_t const max;
		State(Genode::Env &env, size_t size) : report(env, "state", size), ds(env.rm(), report.dataspace()), max(size) { }
		void submit(std::string const &s)
		{
			size_t const n = s.size() + 1 < max ? s.size() + 1 : max;
			Genode::memcpy(ds.local_addr<char>(), s.c_str(), n); report.submit(n);
		}
	};

	void sleep_ms(long ms) { struct timespec const ts = { ms/1000, (ms % 1000)*1000*1000 }; nanosleep(&ts, nullptr); }
	uint64_t now_ms() { struct timespec t { }; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec)*1000 + uint64_t(t.tv_nsec)/1000000; }

	struct Request { std::string id { }, url { }; };

	Request request()
	{
		std::string s; int const fd = open("/load/request", O_RDONLY); if (fd < 0) return { };
		char b[1024]; ssize_t n; while (s.size() < 8192 && (n = read(fd, b, sizeof b)) > 0) s.append(b, size_t(n));
		close(fd);
		size_t const nl = s.find('\n'), end = nl == std::string::npos ? nl : s.find('\n', nl + 1);
		if (end == std::string::npos) return { };
		return { s.substr(0, nl), s.substr(nl + 1, end - nl - 1) };
	}

	/* the same check as in page_fetch: without randomness, there is no TLS */
	bool entropy_ok()
	{
		unsigned char a[16] { }, b[16] { }; int const fd = open("/dev/random", O_RDONLY);
		if (fd < 0) return false;
		bool const ok = read(fd, a, 16) == 16 && read(fd, b, 16) == 16; close(fd);
		return ok && Genode::memcmp(a, b, 16) != 0;
	}

	struct Run { State &state; std::string id, where; uint64_t last_look { 0 }, last_say { 0 }; };

	bool cancelled(Run const &r) { Request const q = request(); return q.id == r.id && q.url == "cancel"; }

	bool progress(void *p, File_fetch::Job const &j)
	{
		Run &r = *static_cast<Run *>(p); uint64_t const t = now_ms();
		if (t - r.last_say > 400) { r.last_say = t; r.state.submit(r.id + " load " + std::to_string(j.have) + " " + std::to_string(j.size) + " " + r.where); }
		if (t - r.last_look > 300) { r.last_look = t; if (cancelled(r)) return false; }
		return true;
	}
}

void Libc::Component::construct(Libc::Env &env)
{
	static State state { env, 4096 };
	Libc::with_libc([&] {
		curl_global_init(CURL_GLOBAL_DEFAULT);
		bool const rng = entropy_ok(); if (!rng) Genode::error("file_fetch: /dev/random is not random, refusing to load");
		Genode::log("file_fetch: ready");
		std::string last = request().id;                  /* an old request is not repeated after a restart */
		for (;; sleep_ms(200)) {
			Request const q = request();
			if (q.id.empty() || q.id == last) continue;
			last = q.id; if (q.url == "cancel") continue;
			File_fetch::Job j; j.url = q.url; j.ca = "/etc/ssl/ca-bundle.crt"; j.name = File_fetch::safe_name(q.url);
			std::string const folder = File_fetch::folder_of(j.name); j.dir = "/home/" + folder;
			Run r { state, q.id, folder + "/" + j.name }; j.ctx = &r; j.progress = progress;
			state.submit(q.id + " load 0 0 " + r.where);
			char const *result = "no_random";
			if (rng) result = File_fetch::run(j, [&] { for (int i = 0; i < 15; i++) { if (cancelled(r)) return false; sleep_ms(200); } return true; });
			/* the log says how it ended, not what it was */
			Genode::log("file_fetch: ", result, ", ", (unsigned)(j.have >> 10), " KB");
			state.submit(q.id + " done " + result + " " + folder + "/" + j.name);
		}
	});
}
