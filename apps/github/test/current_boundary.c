/* SPDX-License-Identifier: MIT */
#include "helpers.h"

/* Model a contribution at 08:00 UTC every day of a 400-day streak. A
 * timestamp at 12:30 excludes the first morning; its returned day is zero. */
static void collection(int32_t first, int32_t last, int32_t streak_start, bool partial_first)
{
    int32_t length = snprintf(
        body, sizeof body,
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":%d,\"weeks\":[{\"contributionDays\":[",
        last - first + 1);
    for (int32_t date = first; date <= last; date++) {
        int32_t year, month, day;
        app_date_from_days(date, &year, &month, &day);
        bool positive = date >= streak_start && !(partial_first && date == first);
        length += snprintf(body + length, sizeof body - (size_t)length,
                           "%s{\"date\":\"%04d-%02d-%02d\",\"contributionCount\":%d,"
                           "\"contributionLevel\":\"%s\"}",
                           date == first ? "" : ",", year, month, day, positive ? 1 : 0,
                           positive ? "FIRST_QUARTILE" : "NONE");
    }
    length += snprintf(body + length, sizeof body - (size_t)length, "]}]}}}}}");
    assert(length > 0 && length < (int32_t)sizeof body);
    answer(200, length);
}

static void morning_streak(int32_t year, int32_t month, int32_t day, const char *expected_from)
{
    standin_reset();
    int32_t today = app_days_from_date(year, month, day), start = today - 399;
    standin_clock((int64_t)today * 86400 + 12 * 3600 + 30 * 60);
    standin_load();
    focus();
    assert(standin()->sends == 1);
    const char *query = (const char *)standin()->requests[0].body;
    bool        midnight = strstr(query, expected_from) != NULL;
    /* The omitted from defaults to this time one year ago. Explicit from
     * must instead include the whole first day and stay within one year. */
    int32_t anniversary = app_days_from_date(year - 1, month, month == 2 && day == 29 ? 28 : day);
    int32_t first = midnight ? today - 364 : anniversary;
    collection(first, today, start, !midnight);
    assert(standin()->sends == 2); /* A partial oldest day used to stop history at exactly 365. */
    assert(midnight);
    assert((int64_t)first * 86400 > (int64_t)anniversary * 86400 + 12 * 3600 + 30 * 60);
    query = (const char *)standin()->requests[1].body;
    char    expected_to[32];
    int32_t y, m, d;
    app_date_from_days(first - 1, &y, &m, &d);
    snprintf(expected_to, sizeof expected_to, "%04d-%02d-%02dT23:59:59Z", y, m, d);
    assert(strstr(query, expected_to));
    collection(start - 1, first - 1, start, false);
    uint64_t frame = standin_draw();
    assert(strstr(standin()->draw_text, "400\n"));
    assert(!cache.history_incomplete && cache.history_days == 35);
    assert(standin()->sends == 2);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == frame && standin()->sends == 2);
}

int main(void)
{
    handlers();
    morning_streak(2026, 11, 16, "2025-11-17T00:00:00Z");
    morning_streak(2028, 2, 29, "2027-03-02T00:00:00Z");
    morning_streak(2028, 3, 1, "2027-03-03T00:00:00Z");
    puts("Midnight current bounds preserve morning contributions and a 400-day streak across leap years: ok");
    return 0;
}
