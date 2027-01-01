/*
 * \brief  Lira's two helpers on the internet: 'role' find or load (work.h)
 *
 * Each sees the folders Videos and Music and the network, nothing else of the computer. Lira herself and
 * the Cell that decodes the films have no network.
 */
#include <base/log.h>
#include <libc/component.h>
#include <util/string.h>
#include <time.h>
#define STB_IMAGE_IMPLEMENTATION
#include "work.h"

void Libc::Component::construct(Libc::Env &env)
{
	static Genode::String<8> role { };
	env.with_config([&] (Genode::Node const &c) { role = c.attribute_value("role", role); });
	Libc::with_libc([&] {
		curl_global_init(CURL_GLOBAL_DEFAULT);
		unsigned char a[16] { }, b[16] { }; int const fd = open("/dev/random", O_RDONLY);
		bool const rng = fd >= 0 && read(fd, a, 16) == 16 && read(fd, b, 16) == 16 && Genode::memcmp(a, b, 16); if (fd >= 0) close(fd);
		if (!rng) { Genode::error("lyra_online: /dev/random is not random, no connection is made"); return; }
		Online::Place const at { }; char const *said = ""; size_t n = 0;
		Genode::log("lyra_online: ", role, " ready");
		if (role == "load") { Online::Loader l(at); for (;; Online::nap(150)) if (l.step(said)) Genode::log("lyra_online: load, ", said, ", ", (unsigned)(l.have >> 10), " KB"); }
		Online::Finder f(at); for (;; Online::nap(150)) if (f.step(said, n)) Genode::log("lyra_online: find, ", said, ", ", (unsigned)n, " found");
	});
}
