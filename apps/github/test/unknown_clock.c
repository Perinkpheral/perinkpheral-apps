/* SPDX-License-Identifier: MIT */
#include "helpers.h"

int main(void)
{
    handlers();
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/calendar.json"));
    uint64_t frame = standin_draw();
    /* Nov 5..16 = 12 days; Nov 16 = 3; Sunday Nov 15 + Monday = 15 + 3 = 18. */
    assert(strstr(standin()->draw_text, "12\nMay\nAug\nNov\n"));
    assert(strstr(standin()->draw_text, "03\n"));
    assert(strstr(standin()->draw_text, "18\n"));
    standin_leave();
    standin_restart();
    standin_clock(0); /* Cold boot without network time. */
    standin_load();
    focus();
    assert(standin_draw() == frame);
    assert(!standin()->visible_failure && standin()->sends == 1);
    assert(standin_timer_left(MIDNIGHT_TIMER) == 5000);
    standin_clock((int64_t)app_days_from_date(2026, 11, 17) * 86400);
    standin_intent(HOST_INTENT_TIME_CHANGED);
    standin_draw();
    /* The restored clock moves the date: empty Nov 17 keeps yesterday's 12-day streak. */
    assert(strstr(standin()->draw_text, "00\n"));
    assert(strstr(standin()->draw_text, "18\n"));
    assert(strstr(standin()->draw_text, "12\n"));
    standin_set("token", "different-token");
    standin_clock(0);
    standin_settings();
    /* Unknown time must not expose another account: nothing is known of the new one yet. */
    assert(standin_draw() != frame && !standin()->visible_failure);
    assert(strstr(standin()->draw_text, "Nov") == NULL);
    standin_reset();
    standin_clock(0);
    standin_load();
    focus();
    standin_draw();
    assert(strstr(standin()->draw_text, "Nov") == NULL && standin()->sends == 0);
    puts("Cached UTC snapshot survives a cold boot without clock time: ok");
    return 0;
}
