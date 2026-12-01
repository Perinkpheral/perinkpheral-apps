/* SPDX-License-Identifier: MIT */
#include "helpers.h"

static int32_t consecutive_days(int32_t year, int32_t month, int32_t day, int32_t days)
{
    int32_t length = snprintf(
        body, sizeof body,
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":%d,\"weeks\":[{\"contributionDays\":[",
        days);
    int32_t first = app_days_from_date(year, month, day);
    for (int32_t i = 0; i < days; i++) {
        int32_t y, m, d;
        app_date_from_days(first + i, &y, &m, &d);
        length += snprintf(body + length, sizeof body - (size_t)length,
                           "%s{\"date\":\"%04d-%02d-%02d\",\"contributionCount\":1,"
                           "\"contributionLevel\":\"FIRST_QUARTILE\"}",
                           i ? "," : "", y, m, d);
    }
    length += snprintf(body + length, sizeof body - (size_t)length, "]}]}}}}}");
    assert(length > 0 && length < (int32_t)sizeof body);
    return length;
}

static void delivered(int32_t length)
{
    /* The stand-in retains answered requests. The real dispatcher dequeues
     * each request before its reply, leaving space for the next older year. */
    assert(standin()->request_count == 1);
    standin()->request_count = 0;
    answer(200, length);
}

static void more_than_five_years(void)
{
    standin_reset();
    standin_load();
    focus();
    delivered(fixture("../../../tests/fixtures/github/long-streak.json"));
    /* Six Nov 17..Nov 16 windows: 365 + 365 + 366 + 365 + 365 + 365 = 2191.
     * The 2023 window includes Feb 29 2024. History must reach a seventh request. */
    const int32_t years[] = { 2024, 2023, 2022, 2021, 2020 };
    const int32_t days[] = { 365, 366, 365, 365, 365 };
    for (int32_t i = 0; i < 5; i++) {
        assert(standin()->sends == i + 2);
        const char *query = (const char *)standin()->requests[standin()->request_count - 1].body;
        char        expected[32];
        snprintf(expected, sizeof expected, "%d-11-17T00:00:00Z", years[i]);
        assert(strstr(query, expected));
        snprintf(expected, sizeof expected, "%d-11-16T23:59:59Z", years[i] + 1);
        assert(strstr(query, expected));
        delivered(consecutive_days(years[i], 11, 17, days[i]));
    }
    assert(standin()->sends == 7);
    /* Nov 13 2020 is empty; Nov 14..16 adds 3 to the six full windows: 2194. */
    static const char previous[] =
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":3,\"weeks\":[{\"contributionDays\":["
        "{\"date\":\"2020-11-13\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"},"
        "{\"date\":\"2020-11-14\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2020-11-15\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2020-11-16\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"}]}]}}}}}";
    memcpy(body, previous, sizeof previous - 1);
    delivered(sizeof previous - 1);
    uint64_t complete = standin_draw();
    assert(strstr(standin()->draw_text, "2194\n"));
    assert(standin()->sends == 7);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == complete); /* Load validation must also accept six older years. */
    assert(standin()->sends == 7);
}

static void github_start(void)
{
    standin_reset();
    standin_load();
    focus();
    delivered(fixture("../../../tests/fixtures/github/long-streak.json"));
    /* All Nov 17..Nov 16 windows down through 2008. Only the windows beginning
     * 2023, 2019, 2015 and 2011 include a leap day. */
    for (int32_t year = 2024; year >= 2008; year--) {
        assert(standin()->sends == 2026 - year);
        int32_t days = year == 2023 || year == 2019 || year == 2015 || year == 2011 ? 366 : 365;
        delivered(consecutive_days(year, 11, 17, days));
    }
    assert(standin()->sends == 19);
    const char *query = (const char *)standin()->requests[standin()->request_count - 1].body;
    assert(strstr(query, "2008-01-01T00:00:00Z"));
    assert(strstr(query, "2008-11-16T23:59:59Z"));
    /* Jan..Oct 2008 has 305 days; Nov 1..16 adds 16 = 321.
     * Jan 1 2008..Nov 16 2026 = 18 * 365 + 5 leap days + 320 = 6895. */
    delivered(consecutive_days(2008, 1, 1, 321));
    uint64_t complete = standin_draw();
    assert(strstr(standin()->draw_text, "6895\n"));
    assert(standin()->sends == 19);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == complete);
    assert(standin()->sends == 19);
    assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) < 4096);
}

int main(void)
{
    handlers();
    more_than_five_years();
    github_start();
    puts("History continues past five collections and stops at 2008-01-01: ok");
    return 0;
}
