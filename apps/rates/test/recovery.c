// SPDX-License-Identifier: MIT
#define answer_info mock_info
#include "fixture.h"
#undef answer_info

static int retry_after;
int32_t    mock_info(host_answer_info_t *info, int32_t capacity)
{
    assert(capacity == sizeof *info);
    *info = (host_answer_info_t){ .retry_after = retry_after };
    return capacity;
}

int main(void)
{
    standin_reset();
    standin_set("codes", "USD/EUR");
    app_on_load();
    int       id = pairs[0].id;
    const int delays[] = { 0, 630 };
    for (unsigned i = 0; i < sizeof delays / sizeof delays[0]; i++) {
        retry_after = delays[i];
        deliver(id, "", 429);
        app_on_load();
        standin_pass((retry_after ? retry_after : 60) * 1000 - 1);
        refresh(0);
        assert(standin()->request_count == 0);
        standin_pass(1);
        refresh(0);
        assert(standin()->request_count == 1);
        standin()->request_count = 0;
    }
    retry_after = 0;
    deliver(id, "", 429);
    standin_restart();
    standin_clock(0);
    app_on_load();
    refresh(0);
    assert(standin()->request_count == 1 && standin()->requests[0].tag == id + 1);
    assert(!strstr(standin()->requests[0].url, "from="));
    deliver(id + 1, CSV_HEADER "2026-12-02,USD,EUR,0.9212", 200);
    assert(find_quote(id)->history.count == 1);
    assert(standin()->request_count == 2 && standin()->requests[1].tag == id);
    assert(strstr(standin()->requests[1].url, "from=2026-11-03&to=2026-12-02"));
    deliver(id, usd, 200);
    deliver(id + 1, CSV_HEADER "2026-12-02,USD,EUR,0.9212", 200);
    assert(find_quote(id)->history.count == 2);
}
