/*
 * \brief  GRUB's environment block on the boot partition: which system area starts
 *
 * Read and written by the installer, the desktop (after a start) and update_writer (after an
 * update); GRUB's side is tools/disk/esp-grub.cfg. Host-tested, no dependencies.
 */
#ifndef _DESKTOP_BUILDER__GRUB_ENV_H_
#define _DESKTOP_BUILDER__GRUB_ENV_H_

#include <stdint.h>

namespace Installer {

/* ------------------------------------------------ GRUB's environment block (V11.15) */

enum { ENV_SIZE = 1024 };

static inline bool is_grubenv(uint8_t const *p)
{
	static char const sig[] = "# GRUB Environment Block\n";
	for (int i = 0; sig[i]; ++i) if (p[i] != (uint8_t)sig[i]) return false;
	return true;
}

struct Grub_env
{
	char     active { 'a' };      /* the area that starts: 'a' or 'b' */
	char     trying  { 0 };       /* the area for the next start only, 0: none */
	char     pending { 0 };       /* the updated area, until its desktop has run once */
	bool     starting { false };  /* written by GRUB: this start has not reached the desktop yet */
	bool     fell     { false };  /* written by GRUB: the other area failed twice */
	char     booted  { 0 };       /* written by GRUB: the area that it started last */
	uint32_t a { 0 }, b { 0 };    /* GPT entry numbers, 0: unknown */

	void write_to(uint8_t *p) const
	{
		uint32_t n = 0;
		auto put = [&] (char const *s) { while (*s) p[n++] = (uint8_t)*s++; };
		auto num = [&] (uint32_t v) { char t[12]; int k = 0; do t[k++] = char('0' + v % 10); while (v /= 10); while (k) p[n++] = (uint8_t)t[--k]; };
		put("# GRUB Environment Block\nactive="); p[n++] = (uint8_t)active; put("\n");
		if (trying) { put("try="); p[n++] = (uint8_t)trying; put("\n"); }
		if (pending) { put("pending="); p[n++] = (uint8_t)pending; put("\n"); }
		if (booted)  { put("booted=");  p[n++] = (uint8_t)booted;  put("\n"); }
		if (a) { put("a="); num(a); put("\n"); }
		if (b) { put("b="); num(b); put("\n"); }
		while (n < ENV_SIZE) p[n++] = '#';
	}

	/* false: no environment block */
	bool read_from(uint8_t const *p)
	{
		*this = Grub_env();
		if (!is_grubenv(p)) return false;
		auto area = [&] (uint32_t at, uint32_t end) { return at < end && (p[at] == 'a' || p[at] == 'b') ? char(p[at]) : char(0); };
		uint32_t i = 0;
		while (i < ENV_SIZE && p[i] != '\n') ++i;
		for (++i; i < ENV_SIZE && p[i] != '#'; ) {
			uint32_t e = i; while (e < ENV_SIZE && p[e] != '\n') ++e;
			auto is = [&] (char const *k) { uint32_t j = 0; for (; k[j]; ++j) if (i + j >= e || p[i + j] != (uint8_t)k[j]) return 0u; return j; };
			auto num = [&] (uint32_t from) { uint32_t v = 0; for (uint32_t j = from; j < e && p[j] >= '0' && p[j] <= '9' && v < 1000; ++j) v = v * 10 + (p[j] - '0'); return v; };
			if (uint32_t k = is("active=")) active = i + k < e && p[i + k] == 'b' ? 'b' : 'a';
			else if (uint32_t t = is("try="))     trying  = area(i + t, e);
			else if (uint32_t q = is("pending=")) pending = area(i + q, e);
			else if (uint32_t o = is("booted="))  booted  = area(i + o, e);
			else if (uint32_t h = is("starting=")) starting = i + h < e;
			else if (uint32_t f = is("fell="))     fell     = i + f < e;
			else if (uint32_t x = is("a=")) a = num(i + x);
			else if (uint32_t y = is("b=")) b = num(i + y);
			i = e + 1;
		}
		return true;
	}
};

}

#endif /* _DESKTOP_BUILDER__GRUB_ENV_H_ */
