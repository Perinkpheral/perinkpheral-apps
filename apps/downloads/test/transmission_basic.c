/* SPDX-License-Identifier: MIT */
#include "support.h"

#define ORIGIN "http://127.0.0.1:19091"
/* Transmission 4.1.4's live POST answers, before the session handshake. */
static const struct {
    const char *path;
    int         no_auth, auth;
} live[] = { { "/transmission/web/api/v2/app/version", 401, 405 },
             { "/api/v2/app/version", 401, 301 },
             { "/transmission/web/transmission/rpc", 401, 405 },
             { "/transmission/rpc", 401, 409 },
             { "/transmission/web/rpc", 401, 405 } };

static standin_request_t take(const char *path)
{
    assert(standin()->request_count == 1);
    standin_request_t request = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strncmp(request.url, ORIGIN, strlen(ORIGIN)));
    assert(!strcmp(request.url + strlen(ORIGIN), path));
    return request;
}
static void reply(standin_request_t request, int status, const char *body, int piece)
{
    standin_pair_t session = { "X-Transmission-Session-Id", "live-4.1.4" };
    standin_answer_headers(status == 409 ? &session : NULL, status == 409);
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
static void live_reply(standin_request_t request, int status, const char *body, int piece)
{
    if (status != 401) {
        reply(request, status, body, piece);
        return;
    }
    standin_pair_t headers[] = { { "Server", "Transmission" },
                                 { "WWW-Authenticate", "Basic realm=\"Transmission\"" } };
    standin_answer_headers(headers, 2);
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
static void table_reply(int row, int piece)
{
    standin_request_t request = take(live[row].path);
    bool              auth = strstr(request.headers, "Authorization: Basic bGFiOnBhc3M=\n") != NULL;
    if (connection.client == TRANSMISSION) {
        assert(auth && request.method == HOST_HTTP_POST);
    } else {
        assert(!auth);
    }
    live_reply(request, auth ? live[row].auth : live[row].no_auth, "", piece);
    assert(connection.status != REFUSED);
}
static void start(const char *address)
{
    setup(-1, false);
    standin_set("address", address);
    standin_set("login", "lab");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
}
static void post_table(int piece)
{
    for (size_t row = 0; row < sizeof live / sizeof *live; row++) {
        for (int auth = 0; auth < 2; auth++) {
            setup(-1, false);
            standin_set("address", ORIGIN);
            standin_set("login", auth ? "lab" : "");
            standin_set("password", auth ? "pass" : "");
            app_on_load();
            connection.client = TRANSMISSION;
            request(PROBE, HOST_HTTP_POST, live[row].path, "{\"method\":\"session-get\",\"arguments\":{}}",
                    "application/json");
            standin_request_t sent = take(live[row].path);
            assert(sent.method == HOST_HTTP_POST);
            assert((strstr(sent.headers, "Authorization: Basic bGFiOnBhc3M=\n") != NULL) == (auth != 0));
            int status = auth ? live[row].auth : live[row].no_auth;
            reply(sent, status, "", piece);
            assert(connection.status != REFUSED && standin()->request_count == 1);
            assert(standin()->requests[0].tag == request_tag(PROBE));
            assert(connection.route == (status == 409 ? 0 : 1));
        }
    }
}
static void live_browser_address(int piece)
{
    start(ORIGIN "/transmission/web/");
    table_reply(0, piece);
    table_reply(2, piece);
    table_reply(4, piece);
    /* Neither client's unauthenticated probe proves that this is its endpoint. */
    live_reply(take("/transmission/web/json"), 401, "", piece);
    assert(connection.status != REFUSED);
    live_reply(take("/transmission/api/v2/app/version"), 401, "", piece);
    live_reply(take("/transmission/transmission/rpc"), 405, "", piece);
    table_reply(3, piece);
    standin_request_t request = take("/transmission/rpc");
    assert(strstr(request.headers, "Authorization: Basic bGFiOnBhc3M=\n"));
    assert(strstr(request.headers, "X-Transmission-Session-Id: live-4.1.4\n"));
    assert(strstr((char *)request.body, "session-get"));
    live_reply(request, 200, "{\"result\":\"success\",\"arguments\":{\"rpc-version\":18}}", piece);
    request = take("/transmission/rpc");
    assert(strstr((char *)request.body, "torrent-get"));
    fixture("transmission", piece);
    assert(connection.client == TRANSMISSION && connection.route == 3 && connection.status == READY);
    assert(count == 6 && record(0).percent == 6700);
    app_on_load();
    client_request(LIST);
    request = take("/transmission/rpc");
    /* Once the client has really answered, a refusal is a credential error. */
    live_reply(request, 401, "", piece);
    assert(connection.status == REFUSED && !standin()->request_count);
}
static void unidentified_401(int piece, bool credentials)
{
    setup(-1, false);
    standin_set("address", ORIGIN "/transmission/web/");
    standin_set("login", credentials ? "lab" : "");
    standin_set("password", credentials ? "wrong" : "");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    int probes = 0;
    while (standin()->request_count) {
        probes++;
        assert(probes < 20 && connection.status != REFUSED);
        standin_request_t request = standin()->requests[0];
        standin()->request_count = 0;
        assert(request.tag == request_tag(PROBE));
        if (!credentials) {
            assert(!strstr(request.headers, "Authorization:"));
        }
        reply(request, 401, "", piece);
    }
    assert(probes == 12 && connection.client == -1 && connection.status == NOT_FOUND);
}
static void path_misses(int piece)
{
    start(ORIGIN "/custom/web/");
    const char *paths[] = { "/custom/web/api/v2/app/version",
                            "/custom/web/transmission/rpc",
                            "/custom/web/rpc",
                            "/custom/web/json",
                            "/custom/api/v2/app/version",
                            "/custom/transmission/rpc",
                            "/custom/rpc",
                            "/custom/json",
                            "/api/v2/app/version",
                            "/transmission/rpc",
                            "/rpc",
                            "/json" };
    const int   misses[] = { 405, 301, 404 };
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
        reply(take(paths[i]), misses[i % 3], "v5.3.1", piece);
        assert(connection.status != REFUSED);
    }
    assert(connection.client == -1 && connection.status == NOT_FOUND && !standin()->request_count);

    /* Root fallback also applies to prefixes without a browser suffix. */
    start(ORIGIN "/custom");
    const char *custom[] = { "/custom/api/v2/app/version", "/custom/transmission/rpc", "/custom/rpc",
                             "/custom/json" };
    for (size_t i = 0; i < sizeof custom / sizeof *custom; i++) {
        reply(take(custom[i]), 404, "", piece);
    }
    reply(take(live[1].path), 200, "v4.6.7", piece);
    reply(take("/api/v2/auth/login"), 200, "Ok.", piece);
    take("/api/v2/torrents/info");
    fixture("qbittorrent", piece);
    assert(connection.client == QB && connection.route == 4 && connection.status == READY && count == 6);
}
static void login_path_misses(int piece)
{
    const int misses[] = { 301, 404, 405 };
    for (size_t i = 0; i < sizeof misses / sizeof *misses; i++) {
        start(ORIGIN "/web");
        reply(take("/web/api/v2/app/version"), 403, "", piece);
        reply(take("/web/api/v2/auth/login"), misses[i], "Fails.", piece);
        assert(connection.client == TRANSMISSION && connection.status != REFUSED);
        take("/web/transmission/rpc");
    }
}
int main(void)
{
    const int pieces[] = { 1, 7, 1000 };
    for (size_t i = 0; i < sizeof pieces / sizeof *pieces; i++) {
        post_table(pieces[i]);
        live_browser_address(pieces[i]);
        unidentified_401(pieces[i], false);
        unidentified_401(pieces[i], true);
        path_misses(pieces[i]);
        login_path_misses(pieces[i]);
    }
    return 0;
}
