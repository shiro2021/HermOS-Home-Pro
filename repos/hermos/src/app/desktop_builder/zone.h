/*
 * \brief  Time zones: the computer's clock gives UTC, this gives the time on the wall
 *
 * Without any Genode header, so that src/test/zone_host can check it against the C library.
 */
#ifndef _ZONE_H_
#define _ZONE_H_

#include <stdint.h>

namespace Zone {

	enum Rule { NONE, EU, US };      /* daylight saving time */
	struct Entry { char const *id, *title; int minutes; Rule rule; };

	static Entry const list[] = {
		{ "cet",  "Berlin, Paris, Rome, Madrid",  60, EU },
		{ "eet",  "Sofia, Athens, Helsinki",     120, EU },
		{ "wet",  "London, Lisbon, Canary Is.",    0, EU },
		{ "msk",  "Moscow, Istanbul",            180, NONE },
		{ "ist",  "India",                       330, NONE },
		{ "cst8", "China, Singapore",            480, NONE },
		{ "jst",  "Japan, Korea",                540, NONE },
		{ "est",  "New York, Toronto",          -300, US },
		{ "cst",  "Chicago",                    -360, US },
		{ "mst",  "Denver",                     -420, US },
		{ "pst",  "Los Angeles",                -480, US },
		{ "utc",  "the computer's own clock",      0, NONE },
	};
	enum { COUNT = sizeof list / sizeof list[0] };

	struct Time { int year, month, day, hour, minute, second; };

	static inline int64_t days(int64_t y, unsigned m, unsigned d)
	{
		y -= m <= 2;
		int64_t const era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
		int64_t const doy = (153 * int64_t(m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
		return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
	}
	static inline int64_t unix_time(Time const &t)
	{ return days(t.year, unsigned(t.month), unsigned(t.day)) * 86400 + t.hour * 3600 + t.minute * 60 + t.second; }

	static inline Time time(int64_t u)
	{
		int64_t d = u / 86400, s = u % 86400; if (s < 0) { s += 86400; --d; }
		int64_t const z = d + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
		int64_t const yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
		int64_t const mp = (5 * doy + 2) / 153; int const m = int(mp < 10 ? mp + 3 : mp - 9);
		return { int(yoe + era * 400 + (m <= 2)), m, int(doy - (153 * mp + 2) / 5 + 1), int(s / 3600), int(s / 60 % 60), int(s % 60) };
	}

	/* the n-th Sunday of a month (n = 0: the last one), as a day since 1970 */
	static inline int64_t sunday(int year, unsigned month, int n)
	{
		if (n == 0) {
			int64_t const last = days(month == 12 ? year + 1 : year, month == 12 ? 1 : month + 1, 1) - 1;
			return last - (last + 4) % 7;
		}
		int64_t const first = days(year, month, 1);
		return first + (7 - (first + 4) % 7) % 7 + 7 * (n - 1);
	}

	/* minutes to add to UTC at this moment */
	static inline int offset(Entry const &z, int64_t utc)
	{
		int const y = time(utc).year;
		if (z.rule == EU)   /* everywhere at 01:00 UTC */
			return z.minutes + (utc >= sunday(y, 3, 0) * 86400 + 3600 && utc < sunday(y, 10, 0) * 86400 + 3600 ? 60 : 0);
		if (z.rule == US)   /* at 02:00 on the wall */
			return z.minutes + (utc >= sunday(y, 3, 2) * 86400 + 7200 - z.minutes * 60
			                 && utc <  sunday(y, 11, 1) * 86400 + 3600 - z.minutes * 60 ? 60 : 0);
		return z.minutes;
	}

	static inline int index_of(char const *id)
	{
		for (int i = 0; i < COUNT; ++i) {
			char const *a = list[i].id, *b = id; while (*a && *a == *b) { ++a; ++b; }
			if (*a == *b) return i;
		}
		return 0;
	}
}
#endif
