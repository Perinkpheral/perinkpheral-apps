/* SPDX-License-Identifier: MIT */
#include "support.h"

/* host/app.h and standin_prepare_update(): updates keep KV/files but drop the
 * old package's requests. VERSION=6 must not make a dropped command live forever. */
static void updated(int variant, bool resume, int piece)
{
    static const char *const initial[] = { "qbittorrent", "qbittorrent", "transmission",
                                           "transmission-modern", "deluge" };
    static const char *const paused[] = { "qbittorrent-paused", "qbittorrent-paused", "transmission-paused",
                                          "transmission-modern-paused", "deluge-paused" };
    static const char *const resumed[] = { "qbittorrent-resumed", "qbittorrent-resumed",
                                           "transmission-resumed", "transmission-modern-resumed",
                                           "deluge-resumed" };
    static const char *const lists[] = {
        "", "",
        "{\"method\":\"torrent-get\",\"arguments\":{\"fields\":[\"name\",\"leftUntilDone\","
        "\"sizeWhenDone\",\"rateDownload\",\"rateUpload\",\"eta\",\"status\",\"hashString\","
        "\"error\",\"errorString\"]}}",
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"torrent_get\",\"params\":{\"fields\":[\"name\","
        "\"left_until_done\",\"size_when_done\",\"rate_download\",\"rate_upload\",\"eta\",\"status\","
        "\"hash_string\",\"error\",\"error_string\"]}}",
        "{\"id\":1,\"method\":\"web.update_ui\",\"params\":[[\"name\",\"total_remaining\","
        "\"total_wanted\",\"download_payload_rate\",\"upload_payload_rate\",\"eta\",\"state\","
        "\"message\",\"is_finished\"],{}]}"
    };
    setup(variant < 2 ? QB : variant < 4 ? TRANSMISSION : DELUGE, variant == 3);
    connection.qb5 = variant == 1;
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_handlers.on_updated = app_on_updated;
    fixture(resume ? paused[variant] : initial[variant], piece);
    standin_load();
    standin_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    assert(standin()->request_count == 1);
    standin()->request_count = 0;
    fixture(resume ? paused[variant] : initial[variant], piece);
    place.selected = 1;
    open_card();
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->request_count == 1 && !receiving);
    assert(!strcmp(connection.target, "0000000000000000000000000000000000000002"));
    if (resume) {
        assert(connection.pending == RESUME && connection.expected == RESUME);
    } else {
        assert(connection.pending == PAUSE && connection.expected == PAUSE);
    }
    standin_prepare_update();
    connection_t saved;
    assert(read_store("connection", &saved, sizeof saved) == sizeof saved);
    assert(saved.version == 6 && saved.pending != 0 && saved.expected != 0);
    assert(standin()->request_count == 0);
    standin_load(); /* Calls the replacement's on_load, then on_updated off screen. */
    assert(connection.pending == 0 && connection.expected == 0);
    assert(read_store("connection", &saved, sizeof saved) == sizeof saved);
    assert(saved.version == 6 && saved.pending == 0 && saved.expected == 0);
    assert(standin()->request_count == 1);
    standin_request_t sent = standin()->requests[0];
    assert(sent.tag == request_tag(LIST));
    assert(!strcmp(sent.url, variant < 2   ? "http://torrent.test:8080/api/v2/torrents/info"
                             : variant < 4 ? "http://torrent.test:8080/transmission/rpc"
                                           : "http://torrent.test:8080/json"));
    assert(!strcmp((char *)sent.body, lists[variant]));
    assert(standin_timer_left(1) == 0);
    /* Reload before reconciliation also sees the saved clear, without a replay. */
    standin_terminate();
    standin_load();
    standin_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    assert(connection.pending == 0 && connection.expected == 0);
    /* The visit may ask its own list beside the one still queued; none of them is the action. */
    assert(standin()->request_count >= 1 && standin_timer_left(1) == 0);
    for (int32_t i = 0; i < standin()->request_count; i++) {
        assert(standin()->requests[i].tag == request_tag(LIST));
    }
    standin()->request_count = 0;
    fixture(resume ? resumed[variant] : paused[variant], piece);
    assert(count == 6 && connection.status == READY);
    if (resume) {
        assert(record(1).paused == 0 && record(1).state == DOWNLOADING);
    } else {
        assert(record(1).paused == 1 && record(1).state == PAUSED);
    }
    standin_pass(300000);
    due();
    assert(standin()->request_count == 1);
    assert(standin()->requests[0].tag == request_tag(LIST));
    assert(!strcmp((char *)standin()->requests[0].body, lists[variant]));
}
int main(void)
{
    for (int variant = 0; variant < 5; variant++) {
        for (int resume = 0; resume < 2; resume++) {
            updated(variant, resume, 1);
            updated(variant, resume, 7);
            updated(variant, resume, 1000);
        }
    }
    return 0;
}
