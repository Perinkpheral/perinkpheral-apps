/* SPDX-License-Identifier: MIT */
#include "helpers.h"

int main(void)
{
    handlers();
    standin_reset();
    standin_load();
    focus();
    assert(standin()->sends == 1);
    uint32_t token = pace.token;
    /* An unreadable token asks nothing and is not a changed token. */
    standin()->refuse_restore_reads = HOST_ERR_FAILED;
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 1);
    standin_settings();
    assert(pace.token == token);
    standin()->refuse_restore_reads = 0;
    /* The next due refresh asks: Perinkpheral OS repeats it, no alarm of the application's. */
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 2 && standin_alarms() == 0);
    standin_set("token", "");
    standin_settings();
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 2);
    puts("Token read failure asks nothing; the next refresh asks; no token asks nothing: ok");
    return 0;
}
