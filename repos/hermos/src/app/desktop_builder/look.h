/*
 * \brief  System > Look: what the user can change about the appearance of HermOS
 *
 * Pure data and arithmetic, host-tested by tools/scene_preview. theme.hid stays the starting point;
 * the choices here are laid over it, take effect at once and are kept in the settings block
 * ("look=<colour>,<wallpaper>,<glow>,<line>").
 */
#ifndef _DESKTOP_BUILDER__LOOK_H_
#define _DESKTOP_BUILDER__LOOK_H_

#include "scene_gfx.h"

namespace Look {

	struct Colour { char const *name; float r, g, b; };
	static Colour const colours[] = {
		{ "Solar Orange", 255, 156,  48 }, { "Gold",      255, 205,  70 }, { "Red",    255,  92,  80 },
		{ "Rose",         255, 120, 176 }, { "Violet",    184, 140, 255 }, { "Blue",    92, 166, 255 },
		{ "Turquoise",     64, 220, 214 }, { "Green",     116, 220, 110 }, { "Silver", 206, 214, 224 } };

	static char const *const walls[] = { "Lake at dawn", "Lake at night", "Lake in mist", "Lake without colours", "Plain dark" };
	static char const *const glows[] = { "strong", "soft", "off" };
	static char const *const lines[] = { "normal", "bold", "fine" };

	enum { COLOURS = sizeof colours / sizeof colours[0], WALLS = 5, GLOWS = 3, LINES = 3 };

	struct Choice
	{
		unsigned colour { 0 }, wall { 0 }, glow { 0 }, line { 0 };

		bool operator != (Choice const &o) const { return colour != o.colour || wall != o.wall || glow != o.glow || line != o.line; }

		/* "5,1,0,0"; anything that is not a choice counts as the first one */
		void read(char const *s)
		{
			unsigned v[4] { }; int i = 0;
			for (; *s && i < 4; ++s) { if (*s >= '0' && *s <= '9' && v[i] < 100) v[i] = v[i] * 10 + unsigned(*s - '0'); else if (*s == ',') ++i; else break; }
			colour = v[0] < COLOURS ? v[0] : 0; wall = v[1] < WALLS ? v[1] : 0;
			glow   = v[2] < GLOWS   ? v[2] : 0; line = v[3] < LINES ? v[3] : 0;
		}
	};

	/* one pixel of the wallpaper; y: 0 top, 1 bottom */
	static inline void wall_pixel(unsigned wall, float y, float &r, float &g, float &b)
	{
		float const lum = 0.30f * r + 0.59f * g + 0.11f * b;
		auto mix = [] (float &v, float to, float a) { v += (to - v) * a; };
		switch (wall) {
		case 1: { float const l = lum * 0.42f;
			r = r * 0.10f + l * 0.42f; g = g * 0.12f + l * 0.60f + 2; b = b * 0.16f + l * 1.02f + 9; break; }
		case 2: mix(r, lum, 0.45f); mix(g, lum, 0.45f); mix(b, lum, 0.45f);
			mix(r, 150, 0.34f); mix(g, 160, 0.34f); mix(b, 172, 0.34f); r *= 0.86f; g *= 0.86f; b *= 0.88f; break;
		case 3: r = g = b = lum * 0.86f; break;
		case 4: r = 24 - 12 * y; g = 26 - 13 * y; b = 31 - 15 * y; break;
		default: break;
		}
	}
}

#endif /* _DESKTOP_BUILDER__LOOK_H_ */
