/* SPDX-License-Identifier: MIT */
#include "support.h"

static standin_request_t take(const char *url)
{
    assert(standin()->request_count == 1);
    standin_request_t sent = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strcmp(sent.url, url));
    return sent;
}
static void answer(standin_request_t sent, int status, const char *body, int piece)
{
    standin_data(sent.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
/* qBittorrent 5 documents stop/start; a persisted candidate cannot imply 4.x.
 * https://github.com/qbittorrent/qBittorrent/wiki/WebUI-API-%28qBittorrent-5.0%29#pause-torrents */
static void interrupted(int interruption, bool protected, bool modern, int piece)
{
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    standin_request_t sent = take("http://torrent.test:8080/api/v2/app/version");
    if (interruption == 1) {
        app_on_data(sent.tag, (const uint8_t *)"v5.", 3, HOST_DATA_FIRST, 200);
        assert(receiving);
    }
    if (interruption == 2) {
        app_on_settings();
        due(); /* Perinkpheral OS asks the refresh poll */
    } else {
        app_on_terminate();
        if (!interruption) {
            standin()->boot_id++;
            standin()->uptime_ms = 0;
        } else {
            standin_pass(300000);
        }
        app_on_load();
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
    }
    sent = take("http://torrent.test:8080/api/v2/app/version");
    assert(connection.pending == 0 && connection.expected == 0);
    answer(sent, protected ? 403 : 200, protected ? "Forbidden" : modern ? "v5.3.1" : "v4.6.7", piece);
    sent = take("http://torrent.test:8080/api/v2/auth/login");
    assert(!strcmp((char *)sent.body, "username=owner&password=pass"));
    standin_pair_t cookie = { "Set-Cookie", "SID=confirmed; Path=/" };
    standin_answer_headers(&cookie, 1);
    answer(sent, 204, "", piece);
    standin_answer_headers(NULL, 0);
    if (protected) {
        sent = take("http://torrent.test:8080/api/v2/app/version");
        assert(strstr(sent.headers, "Cookie: SID=confirmed\n"));
        answer(sent, 200, modern ? "v5.3.1" : "v4.6.7", piece);
    }
    take("http://torrent.test:8080/api/v2/torrents/info");
    fixture("qbittorrent", piece);
    assert(connection.status == READY && count == 6);
    app_on_load();
    open_card();
    app_on_button(BTN_OK_PRESSED);
    sent = take(modern ? "http://torrent.test:8080/api/v2/torrents/stop"
                       : "http://torrent.test:8080/api/v2/torrents/pause");
    assert(sent.method == HOST_HTTP_POST);
    assert(!strcmp((char *)sent.body, "hashes=0000000000000000000000000000000000000001"));
    answer(sent, 204, "", piece);
    take("http://torrent.test:8080/api/v2/torrents/info");
    fixture("qbittorrent-paused", piece);
    connection.expected = 0;
    torrent_t torrent = record(1);
    torrent_action(torrent.id, true);
    sent = take(modern ? "http://torrent.test:8080/api/v2/torrents/start"
                       : "http://torrent.test:8080/api/v2/torrents/resume");
    assert(!strcmp((char *)sent.body, "hashes=0000000000000000000000000000000000000002"));
}
int main(void)
{
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        for (int interruption = 0; interruption < 3; interruption++) {
            for (int protected = 0; protected < 2; protected ++) {
                interrupted(interruption, protected, true, piece);
                interrupted(interruption, protected, false, piece);
            }
        }
    }
    /* A cached card also cannot send actions while the new version is unknown. */
    setup(QB, false);
    fixture("qbittorrent", 7);
    connection.client = -1;
    refresh(true);
    take("http://torrent.test:8080/api/v2/app/version");
    torrent_t torrent = record(0);
    torrent_action(torrent.id, false);
    take("http://torrent.test:8080/api/v2/app/version");
    assert(connection.pending == 0 && connection.expected == 0);
    return 0;
}
