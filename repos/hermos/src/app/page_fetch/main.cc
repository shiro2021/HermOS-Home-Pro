/*
 * \brief  Download the page that W1 is going to read
 *
 * This is the only part of the web reader with network access. It obtains
 * "<id>\n<url>\n" from /web/request and answers with two reports:
 *
 *   page    the bytes as received, for the W1 cell
 *   status  "<id>\n<state>\n<url>\n<charset>\n<detail>\n<bytes>\n",
 *           for web_reader
 *
 * It never interprets the page and has no access to files, the GUI, or keys.
 */

#include <base/attached_dataspace.h>
#include <base/attached_rom_dataspace.h>
#include <base/log.h>
#include <libc/component.h>
#include <report_session/connection.h>
#include <util/string.h>

#include <fcntl.h>
#include <time.h>
#include <unistd.h>

#include "fetch.h"

namespace {

	struct Raw_report
	{
		size_t const               _size;
		Report::Connection         _report;
		Genode::Attached_dataspace _ds;

		Raw_report(Genode::Env &env, char const *label, size_t size)
		: _size(size), _report(env, label, size), _ds(env.rm(), _report.dataspace()) { }

		void submit(std::string const &s)
		{
			size_t const n = s.size() < _size ? s.size() : _size;
			Genode::memcpy(_ds.local_addr<char>(), s.data(), n);
			_report.submit(n);
		}
	};

	std::string read_file(char const *path)
	{
		std::string out;
		int const fd = open(path, O_RDONLY);
		if (fd < 0) return out;
		char    buf[1024];
		ssize_t n;
		while (out.size() < 8192 && (n = read(fd, buf, sizeof(buf))) > 0)
			out.append(buf, size_t(n));
		close(fd);
		size_t const zero = out.find('\0');
		if (zero != std::string::npos) out.resize(zero);
		return out;
	}

	/* one line of a status report: no line breaks from a foreign server */
	std::string line(std::string const &in, size_t max)
	{
		std::string out;
		for (char const c : in) {
			if (out.size() == max) break;
			if ((unsigned char)c >= 0x20 && c != 0x7f) out += c;
		}
		return out + "\n";
	}

	void sleep_ms(long ms)
	{
		struct timespec const ts = { ms/1000, (ms % 1000)*1000*1000 };
		nanosleep(&ts, nullptr);
	}

	/* same check as mykee_router: without randomness, there is no TLS */
	bool entropy_ok()
	{
		unsigned char a[16] { }, b[16] { };
		int const fd = open("/dev/random", O_RDONLY);
		if (fd < 0) return false;
		bool const ok = read(fd, a, sizeof(a)) == ssize_t(sizeof(a))
		             && read(fd, b, sizeof(b)) == ssize_t(sizeof(b));
		close(fd);
		return ok && memcmp(a, b, sizeof(a)) != 0;
	}
}


void Libc::Component::construct(Libc::Env &env)
{
	{
		Genode::Attached_rom_dataspace config { env, "config" };
		Page_fetch::MAX_PAGE = Genode::max(size_t(64*1024),
			Genode::min(size_t(config.node().attribute_value("max_bytes", (unsigned long)Page_fetch::MAX_PAGE)),
			            size_t(32*1024*1024)));
	}
	static Raw_report page   { env, "page",   Page_fetch::MAX_PAGE };
	static Raw_report status { env, "status", 8192 };

	Libc::with_libc([&] {

		curl_global_init(CURL_GLOBAL_DEFAULT);
		bool const rng_ok = entropy_ok();
		if (!rng_ok) Genode::error("page_fetch: /dev/random is not random, refusing to fetch");
		Genode::log("page_fetch: ready");

		std::string last;
		for (;; sleep_ms(200)) {

			std::string const request = read_file("/web/request");
			size_t const nl  = request.find('\n');
			size_t const end = nl == std::string::npos ? nl : request.find('\n', nl + 1);
			if (end == std::string::npos || request == last) continue;
			last = request;

			std::string const id  = request.substr(0, nl);
			std::string const url = request.substr(nl + 1, end - nl - 1);

			Page_fetch::Result r { };
			if (rng_ok) {
				/* right after boot, the network may still be connecting */
				for (unsigned attempt = 0; attempt < 4; attempt++) {
					if (attempt) sleep_ms(2000);
					r = Page_fetch::fetch(url, "/etc/ssl/ca-bundle.crt");
					if (r.state != "no_host" && r.state != "no_connection") break;
				}
			} else r.detail = "no entropy";

			Genode::log("page_fetch: request ", id.c_str(), ": ", r.state.c_str(),
			            ", ", r.body.size(), " bytes");

			/* first the page, then the status that announces it */
			page.submit(r.body);
			status.submit(line(id, 16) + line(r.state, 32) + line(r.url, 2000)
			            + line(r.charset, 31) + line(r.detail, 200)
			            + line(std::to_string(r.body.size()), 16));
		}
	});
}
