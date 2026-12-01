/* SPDX-License-Identifier: MIT */
#include "support.h"

static void poll(const char *a, const char *b, bool close_during)
{
    char body[1024];
    int  n = snprintf(
        body, sizeof body,
        "[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"A\","
        "\"amount_left\":50,\"size\":100,\"dlspeed\":10,\"upspeed\":0,\"eta\":5,\"state\":\"%s\"},"
        "{\"hash\":\"0000000000000000000000000000000000000002\",\"name\":\"B\","
        "\"amount_left\":50,\"size\":100,\"dlspeed\":10,\"upspeed\":0,\"eta\":5,\"state\":\"%s\"}]",
        a, b);
    if (close_during) {
        app_on_data(request_tag(LIST), (const uint8_t *)body, n - 1, HOST_DATA_FIRST, 200);
        assert(receiving && events_staged);
        app_on_back();
        assert(notices.header.count == 0);
        app_on_data(request_tag(LIST), (const uint8_t *)body + n - 1, 1, HOST_DATA_LAST, 200);
    } else {
        standin_data(request_tag(LIST), -1, 200, body, n, 7, STANDIN_WHOLE, 0);
    }
}
int main(void)
{
    setup(QB, false);
    poll("downloading", "downloading", false);
    poll("error", "downloading", false);
    assert(notices.header.count == 1);
    event_t event;
    assert(get_event(0, &event) && !strcmp(event.name, "A"));
    poll("error", "error", true);
    app_on_load();
    assert(notices.header.count == 1);
    assert(get_event(0, &event) && !strcmp(event.name, "B"));
    assert(event.kind == STR_ERROR && !strcmp(event.detail, "Client error"));
    app_on_back();
    poll("error", "error", false);
    app_on_load();
    assert(notices.header.count == 0);
    return 0;
}
