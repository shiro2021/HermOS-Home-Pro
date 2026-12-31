/*
 * \brief  System > Sound: the choices of the user, and the places of the controls on the page
 *
 * Pure data and arithmetic, host-tested. The equaliser itself is the last step before the sound chip
 * (tools/genode/equaliser.patch); it gets ten numbers in decibels.
 */
#ifndef _DESKTOP_BUILDER__SOUND_H_
#define _DESKTOP_BUILDER__SOUND_H_

namespace Sound {

	enum { BANDS = 10, MAX_DB = 12, PRESETS = 9, OWN = PRESETS };
	static char const *const hz[BANDS] = { "31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
	struct Preset { char const *name; signed char db[BANDS]; };
	static Preset const presets[PRESETS] = {
		{ "Flat",    {  0,  0,  0,  0,  0,  0,  0,  0,  0,  0 } },
		{ "Bass",    {  7,  6,  5,  2,  0,  0,  0,  0,  1,  1 } },
		{ "Rock",    {  5,  4,  2, -1, -2, -1,  1,  3,  4,  4 } },
		{ "Pop",     { -1,  0,  2,  4,  4,  2,  0, -1, -1,  0 } },
		{ "Jazz",    {  3,  2,  1,  2, -1, -1,  0,  1,  2,  3 } },
		{ "Classic", {  3,  2,  1,  0,  0,  0, -1,  0,  2,  3 } },
		{ "Voice",   { -6, -4, -2,  1,  4,  5,  4,  2,  0, -2 } },
		{ "Film",    {  4,  3,  1,  0,  2,  3,  3,  2,  1,  0 } },
		{ "Laptop",  { -8, -4,  3,  4,  1,  0,  1,  2,  3,  3 } } };

	struct Choice
	{
		signed char db[BANDS] { };

		int preset() const
		{
			for (int p = 0; p < PRESETS; ++p) { bool same = true; for (int i = 0; i < BANDS; ++i) same &= db[i] == presets[p].db[i]; if (same) return p; }
			return OWN;
		}
		void take(int p) { if (p >= 0 && p < PRESETS) for (int i = 0; i < BANDS; ++i) db[i] = presets[p].db[i]; }
		void set(int band, int v) { if (band >= 0 && band < BANDS) db[band] = (signed char)(v < -MAX_DB ? -MAX_DB : v > MAX_DB ? MAX_DB : v); }

		/* "3,-2,0,..."; what is missing or wrong counts as 0 */
		void read(char const *s)
		{
			*this = Choice();
			for (int i = 0; i < BANDS && *s; ++i) {
				int sign = 1, v = 0; if (*s == '-') { sign = -1; ++s; }
				while (*s >= '0' && *s <= '9') { if (v < 100) v = v * 10 + (*s - '0'); ++s; }
				set(i, sign * v); while (*s && *s != ',') ++s;
				if (*s == ',') ++s;
			}
		}
		void write(char *out) const      /* at most 4 characters each */
		{
			for (int i = 0; i < BANDS; ++i) {
				int v = db[i]; if (i) *out++ = ',';
				if (v < 0) { *out++ = '-'; v = -v; }
				if (v > 9) *out++ = char('0' + v / 10);
				*out++ = char('0' + v % 10);
			}
			*out = 0;
		}
	};

	/* places in the coordinates of the System window (scene.h: Loc) */
	constexpr float VX0 = 440, VX1 = 800, VY = 122;                        /* the volume */
	constexpr float PX = 333, PY = 164, PW = 58.6f, PH = 24, PSTEP = 62.6f;  /* the ready-made sounds */
	constexpr float BX = 384, BSTEP = 55.4f, TOP = 218, BOT = 368;           /* the ten sliders */
	constexpr float SY = 421;                                             /* the speakers */
	static inline float band_x(int i)  { return BX + float(i) * BSTEP; }
	static inline float db_y(float db) { return (TOP + BOT) / 2 - db / MAX_DB * (BOT - TOP) / 2; }

	enum Part { NOTHING, VOLUME, PRESET, BAND, SPEAKER };
	struct Hit { Part part; int index; };
	static inline Hit hit(float x, float y)
	{
		if (y > VY - 14 && y < VY + 14 && x > VX0 - 14 && x < VX1 + 14) return { VOLUME, 0 };
		if (y > PY - 14 && y < PY + 14 && x >= PX) { int const i = int((x - PX) / PSTEP); if (i < PRESETS && x - PX - float(i) * PSTEP < PW) return { PRESET, i }; }
		if (y > TOP - 16 && y < BOT + 16 && x > BX - BSTEP / 2) { int const i = int((x - BX) / BSTEP + 0.5f); if (i < BANDS) return { BAND, i }; }
		if (y > SY - 13 && y < SY + 13 && x > 333 && x < 895) return { SPEAKER, 0 };
		return { NOTHING, 0 };
	}
	static inline int volume_at(float x) { float const v = (x - VX0) / (VX1 - VX0) * 100 + 0.5f; return v < 0 ? 0 : v > 100 ? 100 : int(v); }
	static inline int db_at(float y)     { float const v = ((TOP + BOT) / 2 - y) / ((BOT - TOP) / 2) * MAX_DB; return int(v < 0 ? v - 0.5f : v + 0.5f); }
}

#endif /* _DESKTOP_BUILDER__SOUND_H_ */
