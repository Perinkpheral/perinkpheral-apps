/* SPDX-License-Identifier: MIT */
#include "support.h"

static void poll(const char *state)
{
    char body[512];
    int  n = snprintf(
        body, sizeof body,
        "[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"A\","
        "\"amount_left\":50,\"size\":100,\"dlspeed\":10,\"upspeed\":0,\"eta\":5,\"state\":\"%s\"}]",
        state);
    standin_data(request_tag(LIST), -1, 200, body, n, 1, STANDIN_WHOLE, 0);
}
int main(void)
{
    setup(QB, false);
    poll("downloading");
    poll("error");
    assert(notices.header.count == 1);
    poll("downloading");
    poll("error");
    app_on_load();
    assert(notices.header.count == 2);
    event_t a, b;
    assert(get_event(0, &a) && get_event(1, &b));
    assert(a.id == 1 && b.id == 3);
    assert(a.kind == STR_ERROR && b.kind == STR_ERROR);
    assert(!strcmp(a.name, "A") && !strcmp(b.name, "A"));
    assert(!strcmp(a.detail, "Client error") && !strcmp(b.detail, "Client error"));
    poll("error");
    app_on_load();
    assert(notices.header.count == 2);
    app_on_back();
    app_on_back();
    poll("error");
    app_on_load();
    assert(notices.header.count == 0);
    return 0;
}
