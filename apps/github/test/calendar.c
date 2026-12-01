/* SPDX-License-Identifier: MIT */
#include "helpers.h"

/* Saturday Dec 26 through Monday Jan 4. The Sunday Dec 27 week crosses both
 * month and year: 1 + 3 + 6 + 15 + 0 + 1 + 3 = 29. The next week has 6 + 15 = 21. */
static const char CROSS_YEAR[] =
    "{\"data\":{\"viewer\":{\"login\":\"desk-owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
    "\"totalContributions\":50,\"weeks\":[{\"contributionDays\":["
    "{\"date\":\"2026-12-26\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"}]},"
    "{\"contributionDays\":["
    "{\"date\":\"2026-12-27\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
    "{\"date\":\"2026-12-28\",\"contributionCount\":3,\"contributionLevel\":\"SECOND_QUARTILE\"},"
    "{\"date\":\"2026-12-29\",\"contributionCount\":6,\"contributionLevel\":\"THIRD_QUARTILE\"},"
    "{\"date\":\"2026-12-30\",\"contributionCount\":15,\"contributionLevel\":\"FOURTH_QUARTILE\"},"
    "{\"date\":\"2026-12-31\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"},"
    "{\"date\":\"2027-01-01\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
    "{\"date\":\"2027-01-02\",\"contributionCount\":3,\"contributionLevel\":\"SECOND_QUARTILE\"}]},"
    "{\"contributionDays\":["
    "{\"date\":\"2027-01-03\",\"contributionCount\":6,\"contributionLevel\":\"THIRD_QUARTILE\"},"
    "{\"contributionLevel\":\"FOURTH_QUARTILE\",\"contributionCount\":15,\"date\":\"2027-01-04\"}]}]}}}}}";

static void parsed_counts(void)
{
    const int32_t pieces[] = { 1, 7, 1000 };
    for (size_t p = 0; p < sizeof pieces / sizeof *pieces; p++) {
        calendar_picker_start(&picker);
        int32_t length = (int32_t)strlen(CROSS_YEAR);
        for (int32_t at = 0; at < length; at += pieces[p]) {
            int32_t size = length - at < pieces[p] ? length - at : pieces[p];
            calendar_picker_feed(&picker, (const uint8_t *)CROSS_YEAR + at, size);
        }
        assert(calendar_picker_finish(&picker));
        const contribution_calendar_t *calendar = &picker.calendar;
        assert(calendar->count == 10);
        assert(calendar->first_day == app_days_from_date(2026, 12, 26));
        const int32_t levels[] = { 0, 1, 2, 3, 4, 0, 1, 2, 3, 4 };
        for (int32_t i = 0; i < 10; i++) {
            assert(calendar_level(calendar, i) == levels[i]);
        }
        int32_t december31 = app_days_from_date(2026, 12, 31);
        int32_t january4 = app_days_from_date(2027, 1, 4);
        assert(calendar_today(calendar, december31) == 0);
        assert(calendar_streak(calendar, december31) == 4);
        assert(calendar_week(calendar, december31) == 25);
        assert(calendar_week(calendar, december31 + 2) == 29);
        assert(calendar_today(calendar, january4) == 15);
        assert(calendar_streak(calendar, january4) == 4);
        assert(calendar_week(calendar, january4) == 21);
        assert(calendar_week(calendar, january4 - 1) == 6);
        /* An absent today can still finish yesterday; a two-day gap cannot. */
        assert(calendar_streak(calendar, january4 + 1) == 4);
        assert(calendar_streak(calendar, january4 + 2) == 0);
        assert(calendar_today(calendar, january4 + 1) == 0);
        assert(calendar_week(calendar, january4 + 1) == 21);
    }
    assert(date_read("2026-02-29") == -1);
    assert(date_read("2028-02-29") == app_days_from_date(2028, 2, 29));
    assert(date_read("2026-13-01") == -1);
    char malformed[sizeof CROSS_YEAR];
    memcpy(malformed, CROSS_YEAR, sizeof malformed);
    char *count = strstr(malformed, "contributionCount\":0");
    assert(count != NULL);
    count[strlen("contributionCount\":")] = '1'; /* NONE cannot hide a positive count. */
    calendar_picker_start(&picker);
    calendar_picker_feed(&picker, (const uint8_t *)malformed, (int32_t)strlen(malformed));
    assert(!calendar_picker_finish(&picker));
    calendar_picker_start(&picker);
    calendar_picker_feed(&picker, (const uint8_t *)CROSS_YEAR, sizeof CROSS_YEAR - 2);
    assert(!calendar_picker_finish(&picker));
}

static void persistence_and_refresh(void)
{
    standin_reset();
    standin_load();
    focus();
    assert(standin()->sends == 1);
    int32_t length = fixture("../../../tests/fixtures/github/calendar.json");
    answer(200, length);
    int32_t today = app_days_from_date(2026, 11, 16);
    assert(calendar_streak(&cache.calendar, today) == 12); /* Nov 5..16 inclusive. */
    assert(calendar_today(&cache.calendar, today) == 3);
    assert(calendar_week(&cache.calendar, today) == 18); /* Sunday 15 + Monday 3. */
    int32_t files = standin()->file_writes;
    answer(200, length);
    assert(standin()->file_writes == files);
    /* OK asks Perinkpheral OS for the refresh poll; the application sends nothing by itself. */
    standin_press(2);
    assert(standin()->sends == 1 && standin()->polls_run[REFRESH_POLL] == 1);
    uint64_t frame = standin_draw();
    standin_leave();
    standin_restart();
    standin_load();
    /* Taking the screen asks nothing and sets no alarm: the pace is the poll's. */
    standin_focus();
    assert(standin_draw() == frame);
    assert(standin()->sends == 1);
    assert(standin_alarms() == 0);
    standin_pass(6 * 3600 * 1000LL);
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 2);
    /* Failure keeps the last complete calendar; the next due refresh asks at once. */
    answer(401, 0);
    assert(cache.calendar.count == 365 && pace.status == 401);
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 3);
    standin_pass(6 * 3600 * 1000LL);
    answer(200, length);
    assert(pace.status == 200);
    /* Twelve hours after 12:30 UTC crosses midnight. Identical counts still
     * save the new snapshot date, so a later unknown-clock boot uses Nov 17. */
    assert(cache.snapshot_day == app_days_from_date(2026, 11, 17));
    assert(standin()->file_writes == files + 1);
    int32_t old_tag = pace.tag;
    standin_set("token", "another-offline-token");
    standin_settings();
    assert(pace.tag != old_tag && cache.token != pace.token);
    standin_data(old_tag, -1, 200, body, length, 7, STANDIN_WHOLE, 0);
    assert(cache.token != pace.token);
    /* A failed save remains dirty and can be retried without changing the answer. */
    standin()->refuse_writes = HOST_ERR_FAILED;
    cache.calendar.contributions[364]++;
    assert(!save());
    standin()->refuse_writes = 0;
    assert(save());
    assert(standin()->file_writes == files + 2);
}
static void rate_limit_and_clock(void)
{
    standin_reset();
    standin_load();
    focus();
    static const standin_pair_t headers[] = { { "Retry-After", "43200" },
                                              { "X-RateLimit-Remaining", "0" },
                                              { "X-RateLimit-Reset", "1794875400" } };
    static const char limited[] = "{\"data\":{\"viewer\":null},\"errors\":[{\"type\":\"RATE_LIMITED\"}]}";
    standin_answer_headers(headers, 3);
    standin_data(answer_tag(), -1, 200, limited, sizeof limited - 1, 1, STANDIN_WHOLE, 0);
    assert(pace.status == 429);
    /* The server's delay is the one the application keeps: a due refresh waits it out, and a
     * moved clock does not shorten it within the boot. */
    assert(cooling_down());
    standin_refresh(REFRESH_POLL);
    int64_t before = time_now();
    standin_clock(before + 86400);
    standin_intent(HOST_INTENT_TIME_CHANGED);
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 1 && cooling_down());
    standin_clock(before);
    standin_pass(12 * 3600 * 1000LL);
    assert(!cooling_down());
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 2);
    int32_t length = fixture("../../../tests/fixtures/github/long-streak.json");
    answer(200, length);
    int32_t today = app_days_from_date(2026, 11, 16);
    assert(calendar_streak(&cache.calendar, today) == 365);
    assert(calendar_today(&cache.calendar, today) == 1);
    assert(calendar_week(&cache.calendar, today) == 2);
    /* The long streak queued an older year; begin a new refresh before
     * delivering another current-year answer. */
    standin_pass(DEFAULT_REFRESH * 1000LL);
    standin_refresh(REFRESH_POLL);
    length = fixture("../../../tests/fixtures/github/broken-today.json");
    answer(200, length);
    assert(calendar_streak(&cache.calendar, today) == 11); /* Nov 5..15. Today is still open. */
    assert(calendar_today(&cache.calendar, today) == 0);
    assert(calendar_week(&cache.calendar, today) == 15);
}
static void stream_transactions(void)
{
    standin_reset();
    standin_load();
    focus();
    int32_t length = fixture("../../../tests/fixtures/github/calendar.json");
    answer(200, length);
    cache_t complete = cache;
    length = fixture("../../../tests/fixtures/github/long-streak.json");
    standin_data(answer_tag(), -1, 200, body, length, 1, STANDIN_CUT, 0);
    assert(same_bytes(&cache, &complete, sizeof cache));
    standin_leave();
    standin_load();
    focus();
    assert(same_bytes(&cache, &complete, sizeof cache));
    standin_data(answer_tag(), -1, 200, body, length, 7, STANDIN_FAILED, HOST_FAILED_NO_ANSWER);
    assert(same_bytes(&cache, &complete, sizeof cache));
    answer(200, length);
    /* The complete current stream publishes all 365 days immediately. The previous
     * 12-day streak never reached its calendar boundary, so it knew no older history. */
    assert(calendar_streak(&cache.calendar, app_days_from_date(2026, 11, 16)) == 365);
    assert(cache.history_incomplete && cache.history_days == 0);
    standin_draw();
    assert(strstr(standin()->draw_text, "365+\n"));
    answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
    assert(current_streak(app_days_from_date(2026, 11, 16)) == 368);
    /* A torn cache is never displayed or rewritten from display defaults. */
    standin_leave();
    cache.checksum ^= 1;
    standin_file_put(CACHE_FILE, &cache, sizeof cache);
    int32_t writes = standin()->file_writes;
    standin_load();
    assert(cache.calendar.count == 0 && readable);
    assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) == HOST_ERR_NOT_FOUND);
    assert(standin()->file_writes == writes + 1); /* Remove the confirmed torn cache. */
    standin_terminate();
    assert(standin()->file_writes == writes + 1); /* Do not write display defaults. */
    standin_reset();
    standin_clock(0);
    standin_load();
    focus();
    assert(standin()->sends == 0);
}
int main(void)
{
    handlers();
    parsed_counts();
    persistence_and_refresh();
    rate_limit_and_clock();
    stream_transactions();
    puts("GitHub counts, levels, streaks, streams, persistence and refresh: ok");
    return 0;
}
