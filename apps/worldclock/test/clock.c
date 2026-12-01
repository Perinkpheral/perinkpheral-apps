/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#include "../worldclock.c"
#include "../zones.c"
#include "standin.h"

int main(void)
{
    standin_reset();
    standin_handlers.on_draw = app_on_draw;
    standin()->now = 1795968030; /* 2026-11-29 16:00:30 UTC. */
    standin()->zone_offset = 0;
    standin_set("cities", "London\nTokyo\nKathmandu\nAtlantis\nMoscow");
    app_on_focus();
    assert(standin_timer_left(MINUTE_TIMER) == 30000);
    standin_draw();
    assert(strstr(standin()->draw_text, "16:00") != NULL);
    assert(strstr(standin()->draw_text, "01:00") != NULL);
    assert(strstr(standin()->draw_text, "21:45") != NULL);
    assert(strstr(standin()->draw_text, "Monday +1") != NULL);
    assert(strstr(standin()->draw_text, "Atlantis") != NULL);
    assert(strstr(standin()->draw_text, "?") != NULL);
    assert(strstr(standin()->draw_text, "Moscow") == NULL);
    standin()->zone_offset = 14 * 3600;
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    standin_draw();
    assert(strstr(standin()->draw_text, "Sunday -1") != NULL);
    standin_set("cities", "mOsCoW");
    app_on_settings();
    standin_draw();
    assert(strstr(standin()->draw_text, "19:00") != NULL);
    standin()->now = 0;
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    assert(standin_timer_left(MINUTE_TIMER) == RETRY_MS);
    standin_draw();
    assert(standin()->visible_failure);
    return 0;
}
