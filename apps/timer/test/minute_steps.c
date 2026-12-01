// SPDX-License-Identifier: MIT
// Minute steps are one store write, not one per step.
#include <assert.h>
#include "../timer.c"
#include "standin.h"

int main(void)
{
    standin_reset();
    app_on_load();
    int32_t writes = standin()->store_writes;
    for (int i = 0; i < 40; i++) {
        app_on_button(BTN_UP_LONG_PRESSED);
    }
    assert(state.minutes == MINUTES_MAX);
    assert(standin()->store_writes == writes);
    app_on_terminate();
    assert(standin()->store_writes == writes + 1);
    app_on_load();
    assert(state.minutes == MINUTES_MAX);

    /* Two more steps, one more write when the instance ends. */
    writes = standin()->store_writes;
    app_on_button(BTN_DOWN_PRESSED);
    app_on_button(BTN_DOWN_PRESSED);
    app_on_terminate();
    assert(standin()->store_writes == writes + 1);
    app_on_load();
    assert(state.minutes == MINUTES_MAX - 2);

    /* OK starts the countdown with the minutes shown, in one write. */
    writes = standin()->store_writes;
    app_on_button(BTN_UP_PRESSED);
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->store_writes == writes + 1);
    assert(state.ends_at != 0 && !minutes_unsaved);
    app_on_load();
    assert(state.minutes == MINUTES_MAX - 1 && state.ends_at != 0);

    /* A write refused when the instance ends: the session keeps the minutes shown. */
    standin_handlers = (standin_handlers_t){ .on_load = app_on_load,
                                             .on_focus = app_on_focus,
                                             .on_blur = app_on_blur,
                                             .on_terminate = app_on_terminate };
    app_on_button(BTN_OK_PRESSED); /* stop */
    standin_load();
    standin_focus();
    app_on_button(BTN_DOWN_PRESSED);
    int32_t shown = state.minutes;
    standin()->refuse_writes = HOST_ERR_NO_SPACE;
    standin_leave();
    standin()->refuse_writes = HOST_OK;
    standin_load();
    standin_focus();
    assert(state.minutes == shown && minutes_unsaved);
    standin_leave();
    standin_load();
    assert(state.minutes == shown && !minutes_unsaved);
    return 0;
}
