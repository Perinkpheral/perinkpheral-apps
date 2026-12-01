/* SPDX-License-Identifier: MIT */
#include "helpers.h"

int main(void)
{
    handlers();
    standin_reset();
    /* Saturday Oct 31 23:30 UTC is already Sunday Nov 1 in Moscow. */
    standin_clock((int64_t)app_days_from_date(2026, 10, 31) * 86400 + 23 * 3600 + 30 * 60);
    standin()->zone_offset = 0;
    standin_load();
    focus();
    static const char days[] =
        "{\"data\":{\"viewer\":{\"login\":\"owner\",\"contributionsCollection\":{\"contributionCalendar\":{"
        "\"totalContributions\":10,\"weeks\":[{\"contributionDays\":["
        "{\"date\":\"2026-10-30\",\"contributionCount\":3,\"contributionLevel\":\"SECOND_QUARTILE\"},"
        "{\"date\":\"2026-10-31\",\"contributionCount\":1,\"contributionLevel\":\"FIRST_QUARTILE\"},"
        "{\"date\":\"2026-11-01\",\"contributionCount\":6,\"contributionLevel\":\"THIRD_QUARTILE\"}]}]}}}}}";
    standin_data(answer_tag(), -1, 200, days, sizeof days - 1, 7, STANDIN_WHOLE, 0);
    uint64_t saturday = standin_draw();
    /* Today 1; Sunday-first week 3 + 1 = 4; streak Oct 30..31 = 2.
     * The labelled Sundays are May 3, Aug 2 and Oct 25. */
    assert(strstr(standin()->draw_text, "01\n"));
    assert(strstr(standin()->draw_text, "04\n"));
    assert(strstr(standin()->draw_text, "2+\nMay\nAug\nOct\n"));
    standin()->zone_offset = 3 * 3600;
    focus();
    assert(standin_draw() == saturday);
    assert(standin_timer_left(MIDNIGHT_TIMER) == 30 * 60 * 1000);

    standin_pass(30 * 60 * 1000);
    standin_timer(MIDNIGHT_TIMER);
    uint64_t sunday = standin_draw();
    /* Sunday Nov 1: today and week both 6; streak Oct 30..Nov 1 = 3.
     * The labelled Sundays are May 10, Aug 9 and Nov 1. */
    assert(strstr(standin()->draw_text, "06\n"));
    assert(strstr(standin()->draw_text, "3+\nMay\nAug\nNov\n"));
    assert(sunday != saturday);
    assert(standin_timer_left(MIDNIGHT_TIMER) == 86400 * 1000);
    standin()->zone_offset = -10 * 3600; /* Still Saturday in Honolulu. */
    focus();
    assert(standin_draw() == sunday);
    puts("UTC dates, Sunday boundary, month labels and midnight: ok");
    return 0;
}
