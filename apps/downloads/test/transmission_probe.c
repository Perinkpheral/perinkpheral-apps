/* SPDX-License-Identifier: MIT */
#include "support.h"

#define ORIGIN "http://127.0.0.1:19092"

static standin_request_t take(const char *path, int operation, const char *session)
{
    assert(standin()->request_count == 1);
    standin_request_t request = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strncmp(request.url, ORIGIN, strlen(ORIGIN)));
    assert(!strcmp(request.url + strlen(ORIGIN), path));
    assert(request.tag == request_tag(operation));
    bool transmission = connection.client == TRANSMISSION;
    assert(request.method == (connection.client == QB ? HOST_HTTP_GET : HOST_HTTP_POST));
    assert((strstr(request.headers, "Authorization: Basic bGFiOnBhc3M=\n") != NULL) == transmission);
    assert((strstr(request.headers, "X-Transmission-Session-Id:") != NULL) == (session != NULL));
    if (session) {
        assert(strstr(request.headers, session));
    }
    if (transmission && operation == PROBE) {
        assert(!strcmp((char *)request.body,
                       connection.modern
                           ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session_get\",\"params\":{}}"
                           : "{\"method\":\"session-get\",\"arguments\":{}}"));
    }
    return request;
}
static void reply(standin_request_t request, int status, const char *body, const char *session, int piece)
{
    standin_pair_t header = { "X-Transmission-Session-Id", session };
    standin_answer_headers(session ? &header : NULL, session ? 1 : 0);
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
static void start(void)
{
    setup(-1, false);
    standin_set("address", ORIGIN "/transmission/web/");
    standin_set("login", "lab");
    app_on_load();
    due();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    due();
    assert(standin()->request_count == 1);
}
static void false_session(int piece, int miss, bool modern, bool unloaded)
{
    start();
    reply(take("/transmission/web/api/v2/app/version", PROBE, NULL), 401, "", NULL, piece);
    /* A failed qBittorrent version probe goes straight to Transmission: no info GETs. */
    reply(take("/transmission/web/transmission/rpc", PROBE, NULL), 405, "", NULL, piece);
    reply(take("/transmission/web/rpc", PROBE, NULL), 405, "", NULL, piece);
    reply(take("/transmission/web/json", PROBE, NULL), 401, "", NULL, piece);
    reply(take("/transmission/api/v2/app/version", PROBE, NULL), 401, "", NULL, piece);
    reply(take("/transmission/transmission/rpc", PROBE, NULL), 409, "", "false-path", piece);
    standin_request_t request = take("/transmission/transmission/rpc", PROBE, "false-path");
    if (unloaded) {
        app_on_terminate();
        app_on_load();
    }
    reply(request, miss, "", NULL, piece);
    reply(take("/transmission/rpc", PROBE, NULL), 409, "", "live-4.1.4", piece);
    request = take("/transmission/rpc", PROBE, "live-4.1.4");
    if (unloaded) {
        app_on_terminate();
        app_on_load();
    }
    reply(request, 200,
          modern ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"rpc_version_semver\":\"6.0.0\"}}"
                 : "{\"result\":\"success\",\"arguments\":{\"rpc-version\":18}}",
          NULL, piece);
    request = take("/transmission/rpc", LIST, "live-4.1.4");
    assert(strstr((char *)request.body, modern ? "torrent_get" : "torrent-get"));
    fixture(modern ? "transmission-modern" : "transmission", piece);
    assert(connection.client == TRANSMISSION && connection.route == 3 && connection.modern == modern);
    assert(connection.status == READY && count == 6 && record(0).percent == 6700);
    assert(!standin()->request_count);
}
static void invalid_probe(int piece, int status, const char *body)
{
    start();
    reply(take("/transmission/web/api/v2/app/version", PROBE, NULL), 401, "", NULL, piece);
    reply(take("/transmission/web/transmission/rpc", PROBE, NULL), 409, "", "false-path", piece);
    reply(take("/transmission/web/transmission/rpc", PROBE, "false-path"), status, body, NULL, piece);
    take("/transmission/web/rpc", PROBE, NULL);
    assert(!connection.modern && !connection.reauth && !count && snapshot.slot < 0);
}
int main(void)
{
    const char *invalid[] = { "",
                              "{}",
                              "{\"result\":\"failure\",\"arguments\":{\"rpc-version\":18}}",
                              "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32600}}",
                              "{\"jsonrpc\":\"2.0\",\"result\":{}}",
                              "{\"jsonrpc\":\"2.0\",\"id\":1}",
                              "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":false}",
                              "{\"result\":\"success\"} trailing" };
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        for (int modern = 0; modern < 2; modern++) {
            for (int unloaded = 0; unloaded < 2; unloaded++) {
                false_session(piece, 404, modern, unloaded);
                false_session(piece, 405, modern, unloaded);
            }
        }
        for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
            invalid_probe(piece, 200, invalid[i]);
        }
        invalid_probe(piece, 201, "{\"result\":\"success\"}");
        invalid_probe(piece, 503, "{\"result\":\"success\"}");
        invalid_probe(piece, 409, ""); /* A repeated challenge cannot loop. */
    }
    return 0;
}
