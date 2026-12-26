/*
 * \brief  Downloads the description of the newest HermOS, and on request the new system itself
 *
 * The only part of the updater with network access. It can write one folder, not the disk's system
 * areas, and never decides anything: the desktop starts it to look, and again with a file size
 * once the person has clicked "Update". Config: url, size (0: a small text), name (of the version).
 * Reports: "info" (the text), "state": "load <percent> <MB>\n", "done <ok or reason>\n".
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <report_session/connection.h>
#include <util/string.h>
#include <time.h>
#include "download.h"

namespace {
	struct Raw
	{
		Report::Connection report; Genode::Attached_dataspace ds; size_t const max;
		Raw(Genode::Env &env, char const *label, size_t size)
		: report(env, label, size), ds(env.rm(), report.dataspace()), max(size) { }
		void submit(std::string const &s)
		{
			size_t const n = s.size() < max ? s.size() : max;
			Genode::memcpy(ds.local_addr<char>(), s.data(), n); report.submit(n);
		}
	};
	struct Progress { Raw &state; unsigned last { 1000 }; };

	std::string run { };        /* "<number> ", tells the desktop which start a report belongs to */

	void progress(void *ctx, uint64_t have, uint64_t size)
	{
		Progress &p = *static_cast<Progress *>(ctx);
		unsigned const pct = unsigned(have * 100 / size);
		if (pct == p.last) return;
		p.last = pct;
		p.state.submit(run + "load " + std::to_string(pct) + " " + std::to_string(have >> 20) + "\n");
	}

	bool entropy_ok()
	{
		unsigned char a[16] { }, b[16] { };
		int const fd = open("/dev/random", O_RDONLY);
		if (fd < 0) return false;
		bool const ok = read(fd, a, 16) == 16 && read(fd, b, 16) == 16;
		close(fd);
		return ok && Genode::memcmp(a, b, 16) != 0;
	}

	void sleep_s(long s) { struct timespec const ts = { s, 0 }; nanosleep(&ts, nullptr); }
}

void Libc::Component::construct(Libc::Env &env)
{
	static Raw info { env, "info", 16*1024 }, state { env, "state", 4096 };
	Genode::Attached_rom_dataspace config { env, "config" };
	std::string const url = config.node().attribute_value("url", Genode::String<256>()).string();
	uint64_t    const size = config.node().attribute_value("size", (Genode::uint64_t)0);
	bool        const fresh = config.node().attribute_value("fresh", false);   /* the last download was damaged */
	std::string const name = config.node().attribute_value("name", Genode::String<64>()).string();

	run = std::to_string(config.node().attribute_value("run", 0u)) + " ";

	Libc::with_libc([&] {
		curl_global_init(CURL_GLOBAL_DEFAULT);
		char const *result = "no_network";
		Progress pr { state };
		Update_fetch::Job j { };
		j.url = url; j.size = size; j.ca = "/etc/ssl/ca-bundle.crt"; j.ctx = &pr; j.progress = progress;

		if (!entropy_ok()) result = "no_random";
		else if (!size) {
			for (int i = 0; i < 4; ++i) {       /* right after a start the network may still connect */
				if (i) sleep_s(3);
				result = Update_fetch::run(j);
				if (Genode::strcmp(result, "no_network") && Genode::strcmp(result, "interrupted")) break;
			}
			if (!Genode::strcmp(result, "ok")) info.submit(run + "\n" + j.text);
		} else {
			/* a part that belongs to another version is of no use */
			{
				char was[65] { }; int const f = open("/updates/version", O_RDWR | O_CREAT, 0600);
				if (f >= 0) {
					ssize_t const n = read(f, was, 64);
					if (n < 0 || name != std::string(was, size_t(n)) || fresh) {
						unlink("/updates/system.part");
						lseek(f, 0, SEEK_SET);
						if (ftruncate(f, 0) || write(f, name.data(), name.size()) < 0) { }
					}
					close(f);
				}
			}
			j.fd = Update_fetch::open_part("/updates/system.part", size, j.have);
			if (j.fd < 0) result = "no_folder";
			else if (j.have == size) result = "ok";
			else for (int fails = 0; ; ) {     /* continue where the connection broke off */
				uint64_t const before = j.have;
				result = Update_fetch::run(j);
				Genode::log("update_fetch: ", result, ", ", (unsigned)(j.have >> 20), " MB");
				if (Genode::strcmp(result, "no_network") && Genode::strcmp(result, "interrupted")) break;
				fails = j.have > before ? 0 : fails + 1;
				if (fails == 6) break;
				sleep_s(5);
			}
			if (j.fd >= 0) { fsync(j.fd); close(j.fd); }
		}
		Genode::log("update_fetch: done ", result);
		state.submit(run + "done " + result + "\n");
	});
}
