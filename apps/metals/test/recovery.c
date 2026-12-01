// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../metals.c"
#include "standin.h"

#define DUE() app_on_data(REFRESH_POLL, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0)

static void reload(void)
{
    app_on_blur();
    status = 0;
    session = (session_t){ 0 };
    month = incoming = (month_t){ 0 };
    scan = (scanner_t){ 0 };
    app_on_load();
    app_on_focus();
}

static void fail(void)
{
    standin()->request_count = 0;
    app_on_data(REQUEST, 0, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
}

int main(void)
{
    standin_reset();
    standin()->is_session_writable = true;
    assert(standin_subject.intents & (1u << HOST_INTENT_TIME_CHANGED));
    standin_clock(0);
    app_on_load();
    app_on_focus();
    DUE();
    /* Without the clock there is no date to ask for. */
    assert(status == HOST_FAILED_NO_NETWORK && standin()->sends == 0);
    standin_clock(standin_subject.at);
    /* The clock became known: Perinkpheral OS is asked for the refresh poll. */
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    assert(standin()->polls_run[REFRESH_POLL] == 1 && standin()->sends == 0);
    DUE();
    assert(status == 0 && standin()->sends == 1);
    fail();
    app_on_button(BTN_DOWN_PRESSED);
    standin_handlers.on_draw = app_on_draw;
    standin_draw();
    uint64_t failure_picture = standin()->picture;
    int      writes = standin()->store_writes;
    reload();
    assert(session.metal == 1 && status == HOST_FAILED_NO_NETWORK);
    standin_draw();
    assert(standin()->picture == failure_picture && standin()->sends == 1);
    /* The next due refresh asks at once, whatever failed before. */
    DUE();
    assert(status == 0 && standin()->sends == 2);
    /* The queued request survives an unload; focus does not duplicate it. */
    standin()->request_count = 0;
    reload();
    assert(status == 0 && standin()->sends == 2);
    fail();
    reload();
    assert(status == HOST_FAILED_NO_NETWORK && standin()->sends == 2);
    assert(standin()->store_writes >= writes);
    assert(standin_alarms() == 0);
    puts("Metals: clock recovery, failure display and empty restored scene passed");
    return 0;
}
