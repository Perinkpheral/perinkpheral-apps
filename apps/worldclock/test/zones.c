/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include "../zones.c"

static int64_t instant(int32_t year, int32_t month, int32_t day, int32_t hour, int32_t minute)
{
    return (int64_t)app_days_from_date(year, month, day) * 86400 + hour * 3600 + minute * 60;
}

static void boundary(const char *name, int32_t year, int32_t month, int32_t day, int32_t hour, int32_t minute,
                     int32_t before, int32_t after)
{
    const city_t *city = city_find(name);
    assert(city != NULL);
    int64_t utc = instant(year, month, day, hour, minute);
    assert(city_offset(city, utc - 1) == before);
    assert(city_offset(city, utc) == after);
}

int main(void)
{
    /* Expected UTC instants and offsets transcribed from IANA 2026f Rule lines.
     * EU: last Sundays, 01:00 UTC. US: second Sunday in March at 02:00 standard,
     * first Sunday in November at 02:00 daylight. */
    boundary("London", 2026, 3, 29, 1, 0, 0, 60);
    boundary("London", 2026, 10, 25, 1, 0, 60, 0);
    boundary("Paris", 2028, 3, 26, 1, 0, 60, 120);
    boundary("New York", 2026, 3, 8, 7, 0, -300, -240);
    boundary("New York", 2026, 11, 1, 6, 0, -240, -300);
    boundary("St. John's", 2026, 3, 8, 5, 30, -210, -150);
    /* AN/AS: first Sundays, October 02:00 standard, April 02:00 standard. */
    boundary("Sydney", 2026, 4, 4, 16, 0, 660, 600);
    boundary("Sydney", 2026, 10, 3, 16, 0, 600, 660);
    boundary("Adelaide", 2026, 4, 4, 16, 30, 630, 570);
    /* NZ: last Sunday September and first Sunday April, 02:00 standard.
     * Chatham's transition is simultaneous with Auckland. */
    boundary("Auckland", 2026, 4, 4, 14, 0, 780, 720);
    boundary("Auckland", 2026, 9, 26, 14, 0, 720, 780);
    boundary("Chatham Islands", 2026, 4, 4, 14, 0, 825, 765);
    boundary("Chatham Islands", 2026, 9, 26, 14, 0, 765, 825);
    /* Chile: Sunday on/after April 2 at 03:00 UTC and September 2 at 04:00 UTC. */
    boundary("Santiago", 2026, 4, 5, 3, 0, -180, -240);
    boundary("Santiago", 2026, 9, 6, 4, 0, -240, -180);
    /* Egypt: last Friday April 00:00 wall, last Thursday October 24:00 wall. */
    boundary("Cairo", 2026, 4, 23, 22, 0, 120, 180);
    boundary("Cairo", 2026, 10, 29, 21, 0, 180, 120);
    /* Zion: Friday on/after March 23 at 02:00 wall, last Sunday October 02:00 wall. */
    boundary("Jerusalem", 2026, 3, 27, 0, 0, 120, 180);
    boundary("Jerusalem", 2026, 10, 24, 23, 0, 180, 120);
    /* Lebanon: last Sunday March/October 00:00 wall. */
    boundary("Beirut", 2026, 3, 28, 22, 0, 120, 180);
    boundary("Beirut", 2026, 10, 24, 21, 0, 180, 120);
    /* LH: half-hour saving, first Sundays at 02:00 wall. */
    boundary("Lord Howe Island", 2026, 4, 4, 15, 0, 660, 630);
    boundary("Lord Howe Island", 2026, 10, 3, 15, 30, 630, 660);
    /* 2026f includes Canada's final advance and Morocco's permanent UTC change. */
    boundary("Vancouver", 2026, 3, 8, 10, 0, -480, -420);
    boundary("Edmonton", 2026, 3, 8, 9, 0, -420, -360);
    boundary("Winnipeg", 2026, 3, 8, 8, 0, -360, -300);
    boundary("Vancouver", 2026, 11, 1, 9, 0, -420, -420);
    boundary("Casablanca", 2026, 2, 15, 2, 0, 60, 0);
    boundary("Casablanca", 2026, 3, 22, 2, 0, 0, 60);
    boundary("Casablanca", 2026, 9, 20, 1, 0, 60, 0);
    assert(city_offset(city_find("Casablanca"), instant(2027, 2, 1, 0, 0)) == 0);
    assert(city_offset(city_find("Vancouver"), instant(2027, 1, 1, 0, 0)) == -420);
    assert(city_offset(city_find("Sydney"), instant(2027, 1, 1, 0, 0)) == 660);
    assert(city_offset(city_find("Santiago"), instant(2027, 1, 1, 0, 0)) == -180);
    assert(city_offset(city_find("Moscow"), instant(2026, 1, 1, 0, 0)) == 180);
    assert(city_offset(city_find("Delhi"), instant(2026, 7, 1, 0, 0)) == 330);
    assert(city_offset(city_find("Kathmandu"), instant(2026, 7, 1, 0, 0)) == 345);
    assert(city_find("lOnDoN") == city_find("London"));
    assert(city_find("New Delhi") == city_find("Delhi"));
    assert(city_find("Atlantis") == NULL && city_find("") == NULL && city_find(NULL) == NULL);
    bool kinds[ZONE_RULE_COUNT] = { false };
    for (size_t i = 0; i < sizeof cities / sizeof cities[0]; i++) {
        const city_t *city = &cities[i];
        assert(city_find(city->name) == city);
        kinds[city->rule] = true;
        for (int32_t month = 1; month <= 12; month++) {
            int32_t offset = city_offset(city, instant(2026, month, 1, 0, 0));
            assert(offset >= -720 && offset <= 840);
        }
    }
    for (int32_t kind = 0; kind < ZONE_RULE_COUNT; kind++) {
        assert(kinds[kind]);
    }
    return 0;
}
