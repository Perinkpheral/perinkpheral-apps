/* SPDX-License-Identifier: MIT */
#include "helpers.h"

static void seed(bool complete)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    if (complete) {
        answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
    } else {
        answer(503, 0);
    }
    standin_draw();
    /* Nov 17 2025..Nov 16 2026 = 365; known Nov 14..16 adds three = 368. */
    assert(strstr(standin()->draw_text, complete ? "368\n" : "365+\n"));
}

static void current_calendar(int32_t first, int32_t days)
{
    int32_t length = snprintf(
        body, sizeof body,
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":%d,\"weeks\":[{\"contributionDays\":[",
        days);
    for (int32_t i = 0; i < days; i++) {
        int32_t year, month, day;
        app_date_from_days(first + i, &year, &month, &day);
        length += snprintf(body + length, sizeof body - (size_t)length,
                           "%s{\"date\":\"%04d-%02d-%02d\",\"contributionCount\":1,"
                           "\"contributionLevel\":\"FIRST_QUARTILE\"}",
                           i ? "," : "", year, month, day);
    }
    length += snprintf(body + length, sizeof body - (size_t)length, "]}]}}}}}");
    assert(length > 0 && length < (int32_t)sizeof body);
    answer(200, length);
}

static uint64_t fresh_counts(const char *streak, const char *week)
{
    uint64_t frame = standin_draw();
    assert(!standin()->visible_failure);
    assert(strstr(standin()->draw_text, streak));
    assert(strstr(standin()->draw_text, "01\n"));
    assert(strstr(standin()->draw_text, week));
    int32_t today = utc_today();
    assert(cache.snapshot_day == today);
    assert(calendar_today(&cache.calendar, today) == 1);
    /* The grid reads this published calendar, including its newest cell. */
    assert(calendar_level(&cache.calendar, today - cache.calendar.first_day) == 1);
    return frame;
}

static void restored(uint64_t frame)
{
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == frame);
}

static void covered_history(bool rolling)
{
    seed(true);
    int32_t first = app_days_from_date(2025, 11, 17);
    for (int32_t offset = 1; offset <= 2; offset++) {
        standin_pass(86400 * 1000LL);
        standin_refresh(REFRESH_POLL);
        current_calendar(first + (rolling ? offset : 0), rolling ? 365 : 365 + offset);
        /* Nov 14 2025..Nov 17/18 2026 = 369/370 days. Sunday Nov 15
         * through Tuesday/Wednesday has 3/4 contributions; today has one. */
        uint64_t frame = fresh_counts(offset == 1 ? "369\n" : "370\n", offset == 1 ? "03\n" : "04\n");
        restored(frame); /* The fresh current calendar is already persisted while history waits. */
        answer(503, 0);
        assert(standin_draw() == frame);
        restored(frame);
        answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
        assert(standin_draw() == frame); /* A late reply to the failed request is ignored. */
    }
}

static void incomplete_history(void)
{
    seed(false);
    standin_pass(2 * 86400 * 1000LL);
    standin_refresh(REFRESH_POLL);
    current_calendar(app_days_from_date(2025, 11, 19), 365);
    /* The cached Nov 17..18 2025 bridges to the new 365-day window: 367+.
     * The beginning remains unknown. Nov 15..18 2026 contributes four. */
    uint64_t frame = fresh_counts("367+\n", "04\n");
    answer(503, 0);
    assert(standin_draw() == frame);
    restored(frame);
}

static void uncovered_history(void)
{
    seed(true);
    standin_pass(367 * 86400 * 1000LL);
    standin_refresh(REFRESH_POLL);
    current_calendar(app_days_from_date(2026, 11, 19), 365);
    /* Nov 17..18 2026 is unknown between the old and new windows. The fresh
     * Nov 19 2026..Nov 18 2027 window proves 365+; Sunday Nov 14..18 gives five. */
    uint64_t frame = fresh_counts("365+\n", "05\n");
    answer(503, 0);
    assert(standin_draw() == frame);
    restored(frame);
}

int main(void)
{
    handlers();
    covered_history(false);
    covered_history(true);
    incomplete_history();
    uncovered_history();
    puts("Fresh current counts and grid survive failed history with exact or lower-bound streaks: ok");
    return 0;
}
