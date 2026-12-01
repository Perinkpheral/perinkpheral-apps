/* SPDX-License-Identifier: MIT */
#include "support.h"

static standin_request_t take(const char *url)
{
    assert(standin()->request_count == 1);
    standin_request_t request = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strcmp(request.url, url));
    return request;
}
static void reply(standin_request_t request, int status, const char *body)
{
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), 1, STANDIN_WHOLE, 0);
}
int main(void)
{
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    reply(take("http://torrent.test:8080/api/v2/app/version"), 403, "Forbidden");
    standin_pair_t cookie = { "Set-Cookie", "SID=valid; Path=/" };
    standin_answer_headers(&cookie, 1);
    reply(take("http://torrent.test:8080/api/v2/auth/login"), 200, "Ok.");
    standin_answer_headers(NULL, 0);
    standin_request_t version = take("http://torrent.test:8080/api/v2/app/version");
    app_on_data(version.tag, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_ANSWER);
    assert(connection.qb5 == 2);
    standin_pass(300000);
    due();
    version = take("http://torrent.test:8080/api/v2/app/version");
    reply(version, 200, "v4.6.7");
    take("http://torrent.test:8080/api/v2/torrents/info");
    fixture("qbittorrent", 7);
    torrent_t t = record(0);
    torrent_action(t.id, false);
    standin_request_t pause = take("http://torrent.test:8080/api/v2/torrents/pause");
    assert(!strcmp((char *)pause.body, "hashes=0000000000000000000000000000000000000001"));
    reply(pause, 200, "");
    take("http://torrent.test:8080/api/v2/torrents/info");
    fixture("qbittorrent-paused", 7);
    torrent_action(t.id, true);
    take("http://torrent.test:8080/api/v2/torrents/resume");

    /* A cached list cannot enable either verb while the version remains unknown. */
    setup(QB, false);
    fixture("qbittorrent", 7);
    connection.qb5 = 2;
    t = record(0);
    torrent_action(t.id, false);
    take("http://torrent.test:8080/api/v2/app/version");
    assert(connection.pending == 0 && connection.expected == 0);
    torrent_action(t.id, true);
    take("http://torrent.test:8080/api/v2/app/version");
    assert(connection.pending == 0 && connection.expected == 0);
    return 0;
}
