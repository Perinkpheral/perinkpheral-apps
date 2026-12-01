/* SPDX-License-Identifier: MIT */
#include "helpers.h"

static uint64_t complete_streak(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
    uint64_t frame = standin_draw();
    /* Nov 17 2025..Nov 16 2026 = 365 days; Nov 14..16 2025 adds 3 = 368. */
    assert(strstr(standin()->draw_text, "368\n"));
    assert(strstr(standin()->draw_text, "01\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    return frame;
}

static void replacement(void)
{
    standin_pass(DEFAULT_REFRESH * 1000LL);
    standin_refresh(REFRESH_POLL);
    int32_t length = fixture("../../../tests/fixtures/github/long-streak.json");
    char   *day = strstr(body, "\"date\": \"2026-11-16\"");
    assert(day);
    char *count = strstr(day, "\"contributionCount\": 1");
    assert(count);
    count[strlen("\"contributionCount\": ")] = '2';
    char *total = strstr(body, "\"totalContributions\": 365");
    assert(total);
    total[strlen("\"totalContributions\": 36")] = '6';
    answer(200, length); /* Publish today 2, week 1 + 2 = 3; retain the connected older streak. */
}

static void failed_replacement(void)
{
    for (int32_t failure = 0; failure < 5; failure++) {
        uint64_t previous = complete_streak();
        replacement();
        uint64_t frame = standin_draw();
        assert(frame != previous);
        assert(strstr(standin()->draw_text, "368\n"));
        assert(strstr(standin()->draw_text, "02\n"));
        assert(strstr(standin()->draw_text, "03\n"));
        standin_leave();
        standin_restart();
        standin_load();
        focus();
        assert(standin_draw() == frame); /* Pending history survives a restart too. */
        if (failure == 0) {
            answer(503, 0);
        } else if (failure == 1) {
            standin_data(answer_tag(), -1, 200, "", 0, 7, STANDIN_FAILED, HOST_FAILED_NO_ANSWER);
        } else if (failure == 2) {
            memcpy(body, "{", 1);
            answer(200, 1);
        } else if (failure == 3) {
            /* A current-year answer cannot stand in for the requested older year. */
            answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
        } else {
            answer(429, 0);
        }
        assert(standin_draw() == frame);
        standin_leave();
        standin_restart();
        standin_load();
        focus();
        assert(standin_draw() == frame);
        /* A late success for the failed tag must not change the published calendar. */
        answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
        assert(standin_draw() == frame);
    }
}

static void successful_replacement(void)
{
    uint64_t previous_frame = complete_streak();
    replacement();
    uint64_t frame = standin_draw();
    assert(frame != previous_frame);
    assert(strstr(standin()->draw_text, "368\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    assert(strstr(standin()->draw_text, "03\n"));
    standin_leave();
    standin_load();
    /* A successful history can legitimately shorten the streak: Nov 14 is
     * empty, so Nov 15..16 adds 2 days to the latest 365 = 367. */
    static const char previous[] =
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":2,\"weeks\":[{\"contributionDays\":["
        "{\"date\":\"2025-11-14\",\"contributionCount\":0,\"contributionLevel\":\"NONE\"},"
        "{\"date\":\"2025-11-15\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2025-11-16\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"}]}]}}}}}";
    standin_data(answer_tag(), -1, 200, previous, sizeof previous - 1, 7, STANDIN_WHOLE, 0);
    focus();
    uint64_t replaced = standin_draw();
    assert(replaced != frame);
    assert(strstr(standin()->draw_text, "367\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    assert(strstr(standin()->draw_text, "03\n"));
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == replaced);
}

static void failed_later_year(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-previous.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-oldest.json"));
    uint64_t previous = standin_draw();
    assert(strstr(standin()->draw_text, "1000\n")); /* 365 + 365 + 270. */
    replacement();
    uint64_t frame = standin_draw();
    assert(frame != previous);
    assert(strstr(standin()->draw_text, "1000\n"));
    assert(strstr(standin()->draw_text, "02\n"));
    assert(strstr(standin()->draw_text, "03\n"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-previous.json"));
    /* The 730 freshly confirmed days still connect to the known complete 1000. */
    assert(standin_draw() == frame);
    standin_leave();
    standin_load();
    answer(503, 0);
    focus();
    assert(standin_draw() == frame);
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == frame);
}

int main(void)
{
    handlers();
    failed_replacement();
    successful_replacement();
    failed_later_year();
    puts("Current calendars publish immediately; connected history survives failures and can be revised: ok");
    return 0;
}
