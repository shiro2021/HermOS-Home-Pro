/*
 * \brief  Puts the start menu of this version into the boot partition of an installed HermOS
 *
 * Installations of V11.15 to V11.24 have the older menu. Its file has the same size, so it is
 * replaced in its place, and only when every byte of it is the known old one: nothing of the file
 * system changes, and a file that somebody has changed, or that does not lie in one piece, stays.
 * Plain code, no dependencies besides pread and pwrite.
 */
#ifndef _UPDATE_WRITER__MENU_H_
#define _UPDATE_WRITER__MENU_H_
#include "slot_writer.h"

namespace Update {

	enum { MENU_SIZE = 4134, MENU_SPAN = 4608 };      /* whole sectors */
	static constexpr char const *OLD_MENU = "c44ab254c30d39b6aded451f4d8417850553e1b43a49804337552d4c2a9016d6";

	template <typename READ, typename WRITE, typename SYNC>
	static inline char const *replace_menu(char const *want, size_t size, READ const &read, WRITE const &write, SYNC const &sync)
	{
		static char const head[] = "# HermOS boot partition GRUB configuration";
		static uint8_t buf[64*1024 + MENU_SPAN], old[MENU_SPAN], now[MENU_SPAN], got[MENU_SPAN];
		if (size != MENU_SIZE) return "menu_size";
		for (uint64_t off = 0; off < (uint64_t(256) << 20); off += 64*1024) {
			long const n = read(buf, sizeof buf, off);
			if (n < long(MENU_SPAN)) break;
			for (long i = 0; i < 64*1024 && i + long(MENU_SPAN) <= n; i += 512) {
				if (memcmp(buf + i, head, sizeof head - 1)) continue;
				if (!memcmp(buf + i, want, size)) return "ok";          /* it is there already */
				Sha256 s { }; s.add(buf + i, MENU_SIZE); char hex[65]; s.hex(hex);
				if (strcmp(hex, OLD_MENU)) continue;                   /* not the one we know */
				memcpy(old, buf + i, sizeof old); memcpy(now, old, sizeof now); memcpy(now, want, size);
				auto put = [&] (uint8_t const *p) { return write(p, sizeof now, off + uint64_t(i)) == long(MENU_SPAN) && !sync() && read(got, sizeof got, off + uint64_t(i)) == long(MENU_SPAN) && !memcmp(got, p, sizeof got); };
				if (put(now)) return "ok";
				return put(old) ? "write_failed" : "menu_damaged";
			}
		}
		return "no_menu";
	}
}
#endif
