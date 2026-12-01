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
static void miss(const char *url, int piece)
{
    answer(take(url), 404, "", piece);
}
/* The documented subpath can itself be named /web. Dropping index.html must
 * precede dropping /web/index.html: every other candidate below returns 404.
 * https://github.com/qbittorrent/qBittorrent/wiki/NGINX-Reverse-Proxy-for-Web-UI */
static void subpath(int piece, bool protected)
{
    setup(-1, false);
    standin_set("address",
                protected ? "http://nas/web/index.html?view=all#top" : "http://nas/web/index.html");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    miss("http://nas/web/index.html/api/v2/app/version", piece);
    miss("http://nas/web/index.html/transmission/rpc", piece);
    miss("http://nas/web/index.html/rpc", piece);
    miss("http://nas/web/index.html/json", piece);
    answer(take("http://nas/web/api/v2/app/version"), protected ? 403 : 200,
           protected ? "Forbidden" : "v5.3.1", piece);
    standin_request_t sent = take("http://nas/web/api/v2/auth/login");
    assert(sent.method == HOST_HTTP_POST);
    assert(!strcmp((char *)sent.body, "username=owner&password=pass"));
    standin_pair_t cookie = { "Set-Cookie", "SID=prefix; Path=/web" };
    standin_answer_headers(&cookie, 1);
    answer(sent, 200, "Ok.", piece);
    standin_answer_headers(NULL, 0);
    if (protected) {
        sent = take("http://nas/web/api/v2/app/version");
        assert(strstr(sent.headers, "Cookie: SID=prefix\n"));
        answer(sent, 200, "v5.3.1", piece);
    }
    sent = take("http://nas/web/api/v2/torrents/info");
    assert(sent.method == HOST_HTTP_GET);
    assert(strstr(sent.headers, "Origin: http://nas\n"));
    assert(strstr(sent.headers, "Cookie: SID=prefix\n"));
    fixture("qbittorrent", piece);
    assert(connection.client == QB && connection.qb5 == 1 && connection.status == READY);
    assert(count == 6 && record(0).percent == 6700 && record(0).size == 6000000000ULL);
    assert(notices.header.count == 0);
    app_on_load();
    standin_pass(300000);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    take("http://nas/web/api/v2/torrents/info");
    fixture("qbittorrent", piece);
    torrent_t t = record(0);
    torrent_action(t.id, false);
    sent = take("http://nas/web/api/v2/torrents/stop");
    assert(!strcmp((char *)sent.body, "hashes=0000000000000000000000000000000000000001"));
}
static void fallbacks(int piece)
{
    setup(-1, false);
    standin_set("address", "http://nas/custom/web/index.html/");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    static const char *const paths[] = { "http://nas/custom/web/index.html/api/v2/app/version",
                                         "http://nas/custom/web/index.html/transmission/rpc",
                                         "http://nas/custom/web/index.html/rpc",
                                         "http://nas/custom/web/index.html/json",
                                         "http://nas/custom/web/api/v2/app/version",
                                         "http://nas/custom/web/transmission/rpc",
                                         "http://nas/custom/web/rpc",
                                         "http://nas/custom/web/json",
                                         "http://nas/custom/api/v2/app/version",
                                         "http://nas/custom/transmission/rpc",
                                         "http://nas/custom/rpc",
                                         "http://nas/custom/json",
                                         "http://nas/api/v2/app/version",
                                         "http://nas/transmission/rpc",
                                         "http://nas/rpc",
                                         "http://nas/json" };
    for (int i = 0; i < 16; i++) {
        /* Every candidate survives an instance reload before its reply. */
        standin_request_t sent = take(paths[i]);
        app_on_terminate();
        app_on_load();
        answer(sent, 404, "", piece);
    }
    assert(connection.client == -1 && connection.status == NOT_FOUND);
    assert(standin()->request_count == 0 && count == 0);
}
int main(void)
{
    const int pieces[] = { 1, 7, 1000 };
    for (int i = 0; i < 3; i++) {
        subpath(pieces[i], false);
        subpath(pieces[i], true);
        fallbacks(pieces[i]);
    }
    return 0;
}
