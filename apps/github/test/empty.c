/* SPDX-License-Identifier: MIT */
#include "helpers.h"

static uint64_t zero_screen(void)
{
    uint64_t frame = standin_draw();
    assert(!standin()->visible_failure);
    const char *today = strstr(standin()->draw_text, "00\n");
    assert(today && strstr(today + 3, "00\n"));
    assert(strstr(standin()->draw_text, "0\nMay\nAug\nNov\n"));
    /* Twenty-five full weeks and Sunday/Monday of this week must have dots. */
    assert(standin()->draw_calls >= 25 * 7 + 2);
    return frame;
}

static uint64_t empty_calendar(const char *weeks, int32_t days)
{
    standin_reset();
    standin_load();
    focus();
    int32_t length = snprintf(body, sizeof body,
                              "{\"data\":{\"viewer\":{\"login\":\"new-owner\",\"contributionsCollection\":{"
                              "\"contributionCalendar\":{\"totalContributions\":0,\"weeks\":%s}}}}}",
                              weeks);
    assert(length > 0 && length < (int32_t)sizeof body);
    answer(200, length);
    assert(cache.calendar.count == days && cache.calendar.total == 0);
    uint64_t frame = zero_screen();
    int32_t  writes = standin()->file_writes;
    answer(200, length);
    assert(standin()->file_writes == writes);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(zero_screen() == frame);
    assert(standin()->sends == 1);
    standin_leave();
    standin_restart();
    standin_clock(0);
    standin_load();
    focus();
    assert(zero_screen() == frame); /* The saved UTC date also works without a clock. */
    standin_clock(standin_subject.at);
    standin_pass(DEFAULT_REFRESH * 1000LL);
    standin_refresh(REFRESH_POLL);
    answer(503, 0);
    assert(zero_screen() == frame);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(zero_screen() == frame); /* Success survives a later failed fetch and restart. */
    standin_set("token", "another-token");
    standin_settings();
    /* Another account cannot reuse the success marker: nothing is known of it yet. */
    assert(standin_draw() != frame && !standin()->visible_failure);
    standin_set("token", "");
    standin_settings();
    assert(standin_draw() != frame); /* Perinkpheral OS says "Not set up". */
    return frame;
}

static void replacement(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/calendar.json"));
    standin_pass(DEFAULT_REFRESH * 1000LL);
    standin_refresh(REFRESH_POLL);
    static const char empty[] =
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":0,\"weeks\":[]}}}}}";
    standin_data(answer_tag(), -1, 200, empty, sizeof empty - 1, 7, STANDIN_WHOLE, 0);
    uint64_t frame = zero_screen();
    standin_set("refresh", "1 h");
    standin_pass(3600 * 1000LL);
    standin_refresh(REFRESH_POLL);
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    uint64_t current = standin_draw();
    assert(current != frame);
    assert(strstr(standin()->draw_text, "365+\n"));
    assert(strstr(standin()->draw_text, "01\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == current);
    answer(503, 0);
    assert(standin_draw() == current);
}

int main(void)
{
    handlers();
    uint64_t empty = empty_calendar("[]", 0);
    uint64_t zero_days = empty_calendar(
        "[{\"contributionDays\":["
        "{\"date\":\"2026-11-15\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"},"
        "{\"date\":\"2026-11-16\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"}]}]",
        2);
    assert(empty == zero_days);
    replacement();
    puts("Empty successful calendars show zero counts and dots across failures and restarts: ok");
    return 0;
}
