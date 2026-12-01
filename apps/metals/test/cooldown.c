// SPDX-License-Identifier: MIT
#include <assert.h>
#define answer_info retry_info
#include "../metals.c"
#undef answer_info
#include "standin.h"
#define DUE() app_on_data(REFRESH_POLL, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0)
int32_t retry_info(host_answer_info_t *info, int32_t capacity)
{
    assert(capacity == sizeof *info);
    *info = (host_answer_info_t){ .retry_after = 600 };
    return sizeof *info;
}
int main(void)
{
    standin_reset();
    standin()->is_session_writable = true;
    app_on_load();
    app_on_focus();
    DUE();
    int sends = standin()->sends;
    assert(sends == 1);
    standin()->request_count = 0;
    standin()->refuse_writes = HOST_ERR_FAILED;
    app_on_data(REQUEST, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 429);
    app_on_blur();
    app_on_terminate();
    standin_pass(331000);
    app_on_load();
    app_on_focus();
    DUE(); /* The server's delay holds the due refresh back. */
    assert(standin()->sends == sends);
    standin()->refuse_writes = HOST_OK;
    app_on_terminate();
    standin_forget_session();
    app_on_load();
    app_on_focus();
    DUE();
    assert(standin()->sends == sends);
    standin_pass(269000);
    DUE();
    assert(standin()->sends == sends + 1);
}
