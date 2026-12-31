/* checks zone.h against the C library's time zones, every 30 minutes from 2024 to 2037 */
#include "../../app/desktop_builder/zone.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>
int main()
{
	char const *tz[Zone::COUNT] = { "Europe/Berlin", "Europe/Sofia", "Atlantic/Canary", "Europe/Moscow", "Asia/Kolkata", "Asia/Shanghai",
	                                "Asia/Tokyo", "America/New_York", "America/Chicago", "America/Denver", "America/Los_Angeles", "UTC" };
	int bad = 0;
	for (int i = 0; i < Zone::COUNT; i++) {
		setenv("TZ", tz[i], 1); tzset(); long n = 0;
		for (time_t t = 1704067200; t < 2114380800; t += 1800, n++) {
			struct tm l; localtime_r(&t, &l);
			Zone::Time const m = Zone::time(int64_t(t) + 60 * Zone::offset(Zone::list[i], t));
			if (m.year != l.tm_year + 1900 || m.month != l.tm_mon + 1 || m.day != l.tm_mday || m.hour != l.tm_hour || m.minute != l.tm_min) {
				if (bad++ < 5) printf("FAIL %s %ld: %d:%d, not %d:%d\n", tz[i], long(t), m.hour, m.minute, l.tm_hour, l.tm_min); }
			if (Zone::unix_time(Zone::time(t)) != t) bad++;
		}
		printf("%-20s %ld moments\n", tz[i], n);
	}
	if (Zone::index_of("est") != 7 || Zone::index_of("nonsense") != 0) bad++;
	puts(bad ? "zone test: FAIL" : "zone test: PASS"); return bad != 0;
}
