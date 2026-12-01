/* SPDX-License-Identifier: MIT */
#include "support.h"

static void poll(bool changed)
{
    char body[4096];
    int  n = snprintf(body, sizeof body, "[");
    for (int i = 1; i <= 11; i++) {
        n += snprintf(body + n, sizeof body - (size_t)n,
                      "%s{\"hash\":\"%040x\",\"name\":\"Torrent %d\",\"amount_left\":%d,\"size\":100,"
                      "\"dlspeed\":10,\"upspeed\":0,\"eta\":10,\"state\":\"%s\"}",
                      i == 1 ? "" : ",", i, i, changed ? 0 : 50, changed ? "error" : "downloading");
    }
    snprintf(body + n, sizeof body - (size_t)n, "]");
    standin_data(request_tag(LIST), -1, 200, body, (int32_t)strlen(body), 7, STANDIN_WHOLE, 0);
}
int main(void)
{
    setup(QB, false);
    poll(false);
    poll(true);
    assert(count == 11 && notices.header.count == 22);
    for (int i = 0; i < 20; i++) {
        app_on_load();
        event_t event;
        assert(get_event(0, &event));
        assert(event.kind == (i % 2 ? STR_DOWNLOADED : STR_ERROR));
        app_on_back();
    }
    app_on_load();
    poll(false); /* The observed tail survives even after the errors recover. */
    assert(notices.header.count == 2);
    event_t event;
    assert(get_event(0, &event) && event.kind == STR_ERROR);
    assert(!strcmp(event.name, "Torrent 11") && !strcmp(event.detail, "Client error"));
    app_on_back();
    assert(get_event(0, &event) && event.kind == STR_DOWNLOADED);
    assert(!strcmp(event.name, "Torrent 11") && !strcmp(event.detail, "100 B"));
    app_on_back();
    app_on_load();
    poll(false);
    assert(notices.header.count == 0 && !record(10).complete && record(10).state == DOWNLOADING);
    poll(true);
    assert(notices.header.count == 22);
    return 0;
}
