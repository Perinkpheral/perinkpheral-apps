/* SPDX-License-Identifier: MIT */
#include "app_draw.h"
static char chosen[16];
static void capture_actions(const char *ok, const char *back);
#define app_draw_actions capture_actions
#include "support.h"
#undef app_draw_actions

static void capture_actions(const char *ok, const char *back)
{
    app_text_copy(chosen, sizeof chosen, ok);
    app_draw_actions(ok, back);
}
static void action(int32_t index, bool resume, const char *id)
{
    standin()->request_count = 0;
    active_tag = -1;
    /* Each request-format case starts after the previous action has settled. */
    connection.pending = connection.expected = 0;
    place.selected = index;
    place.card = 0;
    app_on_button(BTN_OK_PRESSED);
    assert(place.card && !standin()->request_count);
    standin_draw();
    assert(!strcmp(chosen, resume ? "Resume" : "Pause"));
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->request_count == 1);
    standin_request_t *request = &standin()->requests[0];
    assert(request->tag == request_tag(resume ? RESUME : PAUSE));
    assert(request->method == HOST_HTTP_POST);
    char body[200];
    if (connection.client == QB) {
        snprintf(body, sizeof body, "hashes=%s", id);
        const char *verb = connection.qb5 ? (resume ? "start" : "stop") : (resume ? "resume" : "pause");
        char        url[128];
        snprintf(url, sizeof url, "http://torrent.test:8080/api/v2/torrents/%s", verb);
        assert(!strcmp(request->url, url));
    } else if (connection.client == TRANSMISSION) {
        snprintf(
            body, sizeof body,
            connection.modern
                ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"torrent_%s\",\"params\":{\"ids\":[\"%s\"]}}"
                : "{\"method\":\"torrent-%s\",\"arguments\":{\"ids\":[\"%s\"]}}",
            resume ? "start" : "stop", id);
    } else {
        snprintf(body, sizeof body, "{\"id\":1,\"method\":\"core.%s_torrent\",\"params\":[[\"%s\"]]}",
                 resume ? "resume" : "pause", id);
    }
    assert(!strcmp((char *)request->body, body));
}
int main(void)
{
    const char *fixtures[] = { "qbittorrent", "qbittorrent", "transmission", "transmission-modern",
                               "deluge" };
    for (int variant = 0; variant < 5; variant++) {
        setup(variant < 2 ? QB : variant < 4 ? TRANSMISSION : DELUGE, variant == 3);
        connection.qb5 = variant == 1;
        fixture(fixtures[variant], 7);
        action(4, true, "0000000000000000000000000000000000000006");
        action(0, false, "0000000000000000000000000000000000000001");
        action(3, false, "0000000000000000000000000000000000000004");
        action(5, false, "0000000000000000000000000000000000000005");
        /* The same client state can carry an error while active or stopped. */
        torrent_t records[LIMIT] = { 0 };
        for (int i = 0; i < count; i++) {
            records[i] = record(i);
        }
        records[4].paused = !records[4].paused;
        records[5].state = FINISHED;
        records[5].paused = true;
        records[1].state = PAUSED;
        records[1].paused = true;
        int32_t items = count;
        start_stream();
        for (int i = 0; i < items; i++) {
            retain_record(&records[i]);
        }
        assert(accept_records());
        action(4, true, "0000000000000000000000000000000000000006");
        action(5, true, "0000000000000000000000000000000000000005");
        action(1, true, "0000000000000000000000000000000000000002");
    }
    return 0;
}
