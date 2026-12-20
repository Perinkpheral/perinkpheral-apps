// SPDX-License-Identifier: MIT
// The simulator waits in wall time. Hold a requested logical frame so
// scheduling jitter cannot change the picture compared by sim-test.
#include "host_api.h"
#define app_on_timer game_timer
#include "production.h"
#undef app_on_timer
#include "pilot.h"

void app_on_timer(int32_t id)
{
    if (id == FRAME_TIMER && screen == SCREEN_RUNNING && flag_setting("pilot")) {
        tap_before_obstacle();
    }
    game_timer(id);
    int32_t stop;
    if (id == FRAME_TIMER && screen == SCREEN_RUNNING && app_setting_number("stop_frame", 0, &stop) &&
        stop > 0 && world.frame == (uint32_t)stop) {
        timer_set(FRAME_TIMER, 0);
    }
}
