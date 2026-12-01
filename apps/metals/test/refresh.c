/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#include "../metals.c"
#include "standin.h"
#define DUE() app_on_data(REFRESH_POLL, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0)

static void answer(void)
{
    const char body[] = "<Metall><Record Date=\"17.11.2026\" Code=\"1\"><Buy>100</Buy></Record>"
                        "<Record Date=\"17.11.2026\" Code=\"2\"><Buy>200</Buy></Record>"
                        "<Record Date=\"17.11.2026\" Code=\"3\"><Buy>300</Buy></Record>"
                        "<Record Date=\"17.11.2026\" Code=\"4\"><Buy>400</Buy></Record></Metall>";
    standin()->request_count = 0;
    app_on_data(REQUEST, (const uint8_t *)body, sizeof body - 1, HOST_DATA_FIRST | HOST_DATA_LAST, 200);
}

int main(void)
{
    standin_reset();
    standin()->is_session_writable = true;
    app_on_load();
    app_on_focus();
    /* Taking the screen asks nothing and sets no alarm: the refresh poll says when. */
    assert(standin()->sends == 0 && standin_alarms() == 0);
    DUE();
    assert(standin()->sends == 1);
    answer();
    month_t prices = month;
    assert(month.count == 1 && !month_unsaved);
    /* Every due refresh asks; unchanged prices write nothing. */
    int writes = standin()->store_changes;
    for (int round = 0; round < 3; round++) {
        standin_pass(60000);
        DUE();
        assert(standin()->sends == round + 2);
        answer();
        assert(!memcmp(&month, &prices, sizeof prices));
        assert(standin()->store_changes == writes);
    }
    /* A failure does not hold the next refresh back. */
    standin()->request_count = 0;
    app_on_data(REQUEST, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_ANSWER);
    DUE();
    assert(standin()->sends == 5);
    return 0;
}
