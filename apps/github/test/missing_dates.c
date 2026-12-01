/* SPDX-License-Identifier: MIT */
#include "helpers.h"

int main(void)
{
    /* Deliberately unordered. Jan 2 is absent, so the four slots contain
     * 1, 0, 6, 15 with levels 1, 0, 3, 4. Sunday Jan 3 starts the week. */
    static const char missing[] =
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":22,\"weeks\":[{\"contributionDays\":["
        "{\"date\":\"2027-01-04\",\"contributionCount\":15,\"contributionLevel\":\"FOURTH_QUARTILE\"},"
        "{\"date\":\"2027-01-01\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2027-01-03\",\"contributionCount\":6,\"contributionLevel\":\"THIRD_QUARTILE\"}]}]}}}}}";
    const int32_t chunks[] = { 1, 7, 1000 };
    for (size_t i = 0; i < sizeof chunks / sizeof *chunks; i++) {
        calendar_picker_start(&picker);
        for (int32_t at = 0; at < (int32_t)sizeof missing - 1; at += chunks[i]) {
            int32_t size = (int32_t)sizeof missing - 1 - at;
            if (size > chunks[i]) {
                size = chunks[i];
            }
            calendar_picker_feed(&picker, (const uint8_t *)missing + at, size);
        }
        assert(calendar_picker_finish(&picker));
        int32_t jan1 = app_days_from_date(2027, 1, 1);
        assert(picker.calendar.first_day == jan1 && picker.calendar.count == 4);
        const int32_t counts[] = { 1, 0, 6, 15 }, levels[] = { 1, 0, 3, 4 };
        for (int32_t day = 0; day < 4; day++) {
            assert(calendar_today(&picker.calendar, jan1 + day) == counts[day]);
            assert(calendar_level(&picker.calendar, day) == levels[day]);
        }
        assert(calendar_streak(&picker.calendar, jan1 + 3) == 2);
        assert(calendar_week(&picker.calendar, jan1 + 3) == 21);
        assert(calendar_streak(&picker.calendar, jan1 + 1) == 1);
    }
    /* A duplicate is still malformed, and the 378-slot bound includes holes. */
    char invalid[sizeof missing];
    memcpy(invalid, missing, sizeof missing);
    char *date = strstr(invalid, "2027-01-03");
    assert(date);
    memcpy(date, "2027-01-01", 10);
    calendar_picker_start(&picker);
    calendar_picker_feed(&picker, (const uint8_t *)invalid, sizeof invalid - 1);
    assert(!calendar_picker_finish(&picker));
    memcpy(date, "2028-01-14", 10); /* 379 slots from Jan 1 2027, inclusive. */
    calendar_picker_start(&picker);
    calendar_picker_feed(&picker, (const uint8_t *)invalid, sizeof invalid - 1);
    assert(!calendar_picker_finish(&picker));
    puts("Missing dates are empty calendar slots: ok");
    return 0;
}
