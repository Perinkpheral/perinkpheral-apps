/* SPDX-License-Identifier: MIT */
#include "support.h"

static standin_request_t take(void)
{
    standin_t *host = standin();
    assert(host->request_count > 0);
    standin_request_t request = host->requests[0];
    memmove(host->requests, host->requests + 1, (size_t)(--host->request_count) * sizeof request);
    return request;
}
static void answer(standin_request_t request, int status, const char *body, const char *header,
                   const char *value)
{
    standin_pair_t pair = { header, value };
    standin_answer_headers(header ? &pair : NULL, header ? 1 : 0);
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), 1, STANDIN_WHOLE, 0);
}
static void wrong_login(int32_t client, bool modern, bool protected_probe)
{
    setup(-1, false);
    standin_set("password", "wrong");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    if (client == QB) {
        answer(take(), protected_probe ? 403 : 200, protected_probe ? "Forbidden" : "v5.0.3", NULL, NULL);
    } else {
        answer(take(), 404, "", NULL, NULL);
        if (client == TRANSMISSION) {
            answer(take(), 409, "", "X-Transmission-Session-Id", "csrf-fixture");
            if (modern) {
                answer(take(), 200, "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32601}}", NULL, NULL);
            }
            answer(take(), 200,
                   modern ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}" : "{\"result\":\"success\"}", NULL,
                   NULL);
        } else {
            answer(take(), 404, "", NULL, NULL);
            answer(take(), 404, "", NULL, NULL);
            answer(take(), 200, "{\"id\":1,\"result\":false,\"error\":null}", NULL, NULL);
        }
    }
    for (int retry = 0; retry < 2; retry++) {
        standin_request_t request = take();
        if (client == QB) {
            assert(strstr(request.url, "/api/v2/auth/login"));
            assert(!strcmp((char *)request.body, "username=owner&password=wrong"));
            answer(request, 200, "Fails.", NULL, NULL);
        } else if (client == TRANSMISSION) {
            assert(strstr(request.headers, "Authorization: Basic b3duZXI6d3Jvbmc=\n"));
            assert(strstr((char *)request.body, modern ? "torrent_get" : "torrent-get"));
            answer(request, 401, "", NULL, NULL);
        } else {
            assert(strstr((char *)request.body, "auth.login") && strstr((char *)request.body, "[\"wrong\"]"));
            answer(request, 200, "{\"id\":1,\"result\":false,\"error\":null}", NULL, NULL);
        }
        assert(connection.client == client && connection.status == REFUSED);
        assert(!count && !standin()->request_count);
        standin_draw();
        assert(strstr(standin()->draw_text, "Wrong login\n"));
        assert(!strstr(standin()->draw_text, "Ubuntu"));
        if (!retry) {
            app_on_load();
            standin_pass(300000);
            app_on_focus();
            due(); /* Perinkpheral OS asks the refresh poll */
        }
    }
}
int main(void)
{
    wrong_login(QB, false, false);
    wrong_login(QB, false, true);
    wrong_login(TRANSMISSION, false, false);
    wrong_login(TRANSMISSION, true, false);
    wrong_login(DELUGE, false, false);
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    standin_request_t request = take();
    assert(strstr(request.url, "/api/v2/app/version"));
    answer(request, 200, "v5.0.3", NULL, NULL);
    request = take();
    assert(request.method == HOST_HTTP_POST && strstr(request.url, "/api/v2/auth/login"));
    assert(!strcmp((char *)request.body, "username=owner&password=pass"));
    answer(request, 200, "Ok.", "Set-Cookie", "SID=fixture; HttpOnly; path=/");
    request = take();
    assert(strstr(request.url, "/api/v2/torrents/info") && !strstr(request.url, "limit="));
    assert(strstr(request.headers, "Cookie: SID=fixture\n"));
    assert(strstr(request.headers, "Origin: http://torrent.test:8080\n"));
    fixture("qbittorrent", 7);
    app_on_button(BTN_OK_PRESSED);
    app_on_button(BTN_OK_PRESSED);
    request = take();
    assert(strstr(request.url, "/api/v2/torrents/stop"));
    assert(!strcmp((char *)request.body, "hashes=0000000000000000000000000000000000000001"));
    answer(request, 200, "", NULL, NULL);
    assert(strstr(take().url, "/api/v2/torrents/info"));

    /* A protected version endpoint must be read after login before choosing qBittorrent's verbs. */
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    answer(take(), 403, "Forbidden", NULL, NULL);
    request = take();
    assert(strstr(request.url, "/api/v2/auth/login"));
    answer(request, 200, "Ok.", "Set-Cookie", "SID=fixture; path=/");
    request = take();
    assert(strstr(request.url, "/api/v2/app/version"));
    assert(strstr(request.headers, "Cookie: SID=fixture\n"));
    answer(request, 200, "v5.0.3", NULL, NULL);
    assert(connection.qb5 == 1 && strstr(take().url, "/api/v2/torrents/info"));

    for (int modern = 0; modern < 2; modern++) {
        setup(-1, false);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        answer(take(), 404, "", NULL, NULL);
        request = take();
        assert(strstr(request.url, "/transmission/rpc"));
        assert(strstr(request.headers, "Authorization: Basic b3duZXI6cGFzcw==\n"));
        assert(strstr((char *)request.body, "session-get"));
        answer(request, 409, "", "X-Transmission-Session-Id", "csrf-fixture");
        request = take();
        assert(strstr(request.headers, "X-Transmission-Session-Id: csrf-fixture\n"));
        assert(strstr((char *)request.body, "session-get"));
        if (modern) {
            answer(request, 200, "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32601}}", NULL, NULL);
            request = take();
            assert(!strcmp((char *)request.body,
                           "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session_get\",\"params\":{}}"));
        }
        answer(request, 200,
               modern ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}" : "{\"result\":\"success\"}", NULL,
               NULL);
        request = take();
        assert(strstr((char *)request.body, modern ? "torrent_get" : "torrent-get"));
        assert(strstr((char *)request.body, modern ? "left_until_done" : "leftUntilDone"));
        fixture(modern ? "transmission-modern" : "transmission", 7);
        assert(count == 6 && connection.modern == modern);
        app_on_button(BTN_OK_PRESSED);
        app_on_button(BTN_OK_PRESSED);
        request = take();
        assert(strstr((char *)request.body, modern ? "torrent_stop" : "torrent-stop"));
        assert(strstr((char *)request.body, "\"ids\":[\"0000000000000000000000000000000000000001\"]"));
        answer(request, 200,
               modern ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}" : "{\"result\":\"success\"}", NULL,
               NULL);
        assert(strstr((char *)take().body, modern ? "torrent_get" : "torrent-get"));
    }

    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    answer(take(), 404, "", NULL, NULL);
    answer(take(), 404, "", NULL, NULL);
    request = take();
    assert(strstr(request.url, ":8080/rpc"));
    answer(request, 404, "", NULL, NULL);
    request = take();
    assert(strstr(request.url, "/json") && strstr((char *)request.body, "auth.check_session"));
    answer(request, 200, "{\"id\":1,\"result\":false,\"error\":null}", NULL, NULL);
    request = take();
    assert(strstr((char *)request.body, "auth.login") && strstr((char *)request.body, "[\"pass\"]"));
    answer(request, 200, "{\"id\":1,\"result\":true,\"error\":null}", "Set-Cookie",
           "_session_id=fixture; path=/");
    request = take();
    assert(strstr(request.headers, "Cookie: _session_id=fixture\n"));
    assert(!strcmp((char *)request.body, "{\"id\":1,\"method\":\"web.connected\",\"params\":[]}"));
    answer(request, 200, "{\"id\":1,\"result\":true,\"error\":null}", NULL, NULL);
    request = take();
    assert(strstr((char *)request.body, "web.update_ui"));
    fixture("deluge", 1);
    app_on_button(BTN_OK_PRESSED);
    app_on_button(BTN_OK_PRESSED);
    request = take();
    assert(strstr((char *)request.body, "core.pause_torrent"));
    assert(strstr((char *)request.body, "[[\"0000000000000000000000000000000000000001\"]]"));
    answer(request, 200, "{\"id\":1,\"result\":null,\"error\":null}", NULL, NULL);
    assert(strstr((char *)take().body, "web.update_ui"));
    return 0;
}
