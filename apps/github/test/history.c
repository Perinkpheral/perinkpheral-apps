/* SPDX-License-Identifier: MIT */
#include "helpers.h"

static void crosses_year(void)
{
    handlers();
    standin_reset();
    standin_load();
    focus();
    int32_t length = fixture("../../../tests/fixtures/github/long-streak.json");
    answer(200, length);
    assert(standin()->sends == 2);
    assert(standin()->requests[standin()->request_count - 1].tag == HISTORY_TAG);
    const char *query = (const char *)standin()->requests[standin()->request_count - 1].body;
    assert(strstr(query, "2024-11-17T00:00:00Z"));
    assert(strstr(query, "2025-11-16T23:59:59Z"));
    /* Nov 13 breaks the older streak. Nov 14..16 add three days to the
     * 365 dates Nov 17 2025..Nov 16 2026: the displayed streak must be 368. */
    static const char previous[] =
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":3,\"weeks\":[{\"contributionDays\":["
        "{\"date\":\"2025-11-13\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"},"
        "{\"date\":\"2025-11-14\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2025-11-15\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2025-11-16\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"}]}]}}}}}";
    standin_leave();
    standin_load(); /* A later/background request must survive unloading. */
    standin_data(answer_tag(), -1, 200, previous, sizeof previous - 1, 1, STANDIN_WHOLE, 0);
    int32_t writes = standin()->file_writes;
    standin_data(answer_tag(), -1, 200, previous, sizeof previous - 1, 7, STANDIN_WHOLE, 0);
    assert(standin()->file_writes == writes); /* Completed history is not counted twice. */
    focus();
    uint64_t frame = standin_draw();
    assert(strstr(standin()->draw_text, "368\n"));
    assert(strstr(standin()->draw_text, "01\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    assert(standin()->sends == 2);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == frame);
    assert(standin()->sends == 2);
    assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) < 4096);
}
static int32_t year_answer(int32_t year, int32_t days)
{
    int32_t length = snprintf(
        body, sizeof body,
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":%d,\"weeks\":[{\"contributionDays\":[",
        days);
    int32_t first = app_days_from_date(year, 11, 17);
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
static void five_complete_years(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    /* Nov 17..Nov 16 windows: 365 + 365 + 366 (Feb 29 2024) + 365 + 365 = 1826. */
    const int32_t years[] = { 2024, 2023, 2022, 2021 }, days[] = { 365, 366, 365, 365 };
    for (int32_t i = 0; i < 4; i++) {
        const char *query = (const char *)standin()->requests[standin()->request_count - 1].body;
        char        expected[32];
        snprintf(expected, sizeof expected, "%d-11-17T00:00:00Z", years[i]);
        assert(strstr(query, expected));
        snprintf(expected, sizeof expected, "%d-11-16T23:59:59Z", years[i] + 1);
        assert(strstr(query, expected));
        answer(200, year_answer(years[i], days[i]));
    }
    standin_draw();
    assert(strstr(standin()->draw_text, "1826+\n"));
    assert(standin()->sends == 6);
    standin_press(2); /* OK asks Perinkpheral OS for the refresh poll and sends nothing itself. */
    assert(standin()->sends == 6);
    assert(standin_store_bytes() <= HOST_KV_TOTAL_MAX);
    assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) < 4096);
}
static void failed_history(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    standin_draw();
    assert(strstr(standin()->draw_text, "365+\n"));
    cache_t before = cache;
    int32_t length = year_answer(2024, 365);
    standin_data(answer_tag(), -1, 200, body, length, 7, STANDIN_CUT, 0);
    assert(same_bytes(&cache, &before, sizeof cache));
    answer(503, 0);
    standin_draw();
    assert(strstr(standin()->draw_text, "365+\n"));
    assert(strstr(standin()->draw_text, "01\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    assert(standin()->sends == 2);
    /* Even a late success for that completed failure cannot add history. */
    answer(200, length);
    standin_draw();
    assert(strstr(standin()->draw_text, "365+\n"));
}
int main(void)
{
    crosses_year();
    five_complete_years();
    failed_history();
    puts("Year continuation, persistence, failure handling and lower bounds: ok");
    return 0;
}
