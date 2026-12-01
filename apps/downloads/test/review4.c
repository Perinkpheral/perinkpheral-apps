/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include "support.h"

static standin_request_t take(int operation)
{
    assert(standin()->request_count == 1);
    standin_request_t sent = standin()->requests[0];
    standin()->request_count = 0;
    assert(sent.tag == request_tag(operation));
    return sent;
}
static void answer(int operation, int status, const char *body, int piece)
{
    standin_data(request_tag(operation), -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
static void renewal(void)
{
    for (int client = QB; client <= DELUGE; client += 2) {
        setup(client, false);
        fixture(client == QB ? "qbittorrent" : "deluge", 7);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        take(LIST);
        answer(LIST, client == QB ? 403 : 200,
               client == QB ? "Forbidden" : "{\"id\":1,\"error\":{\"code\":1}}", 7);
        standin_request_t login = take(LOGIN);
        app_on_data(login.tag, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_ANSWER);
        assert(connection.status == UNREACHABLE && connection.reauth == 1);
        app_on_load();
        standin_pass(300000);
        due();
        take(LIST);
        answer(LIST, client == QB ? 403 : 200,
               client == QB ? "Forbidden" : "{\"id\":1,\"error\":{\"code\":1}}", 1);
        login = take(LOGIN);
        assert(!strcmp((char *)login.body,
                       client == QB ? "username=owner&password=pass"
                                    : "{\"id\":1,\"method\":\"auth.login\",\"params\":[\"pass\"]}"));
        standin_pair_t cookie = { "Set-Cookie", client == QB ? "SID=fresh" : "_session_id=fresh" };
        standin_answer_headers(&cookie, 1);
        answer(LOGIN, 200, client == QB ? "Ok." : "{\"id\":1,\"result\":true,\"error\":null}", 7);
        standin_answer_headers(NULL, 0);
        if (client == DELUGE) {
            take(CONNECTED);
            answer(CONNECTED, 200, "{\"id\":1,\"result\":true,\"error\":null}", 7);
        }
        take(LIST);
        /* Renewal remains bounded inside this refresh. */
        answer(LIST, client == QB ? 403 : 200,
               client == QB ? "Forbidden" : "{\"id\":1,\"error\":{\"code\":1}}", 7);
        assert(connection.status == UNREACHABLE && standin()->request_count == 0);
        standin_pass(300000);
        due();
        take(LIST);
        answer(LIST, client == QB ? 403 : 200,
               client == QB ? "Forbidden" : "{\"id\":1,\"error\":{\"code\":1}}", 7);
        take(LOGIN);
        standin_answer_headers(&cookie, 1);
        answer(LOGIN, 200, client == QB ? "Ok." : "{\"id\":1,\"result\":true,\"error\":null}", 7);
        standin_answer_headers(NULL, 0);
        if (client == DELUGE) {
            take(CONNECTED);
            answer(CONNECTED, 200, "{\"id\":1,\"result\":true,\"error\":null}", 7);
        }
        take(LIST);
        fixture(client == QB ? "qbittorrent" : "deluge", 1);
        assert(count == 6 && connection.status == READY && connection.reauth == 0);
    }
}
static void spelling(void)
{
    setup(TRANSMISSION, false);
    answer(LIST, 200,
           "{\"result\":\"success\",\"arguments\":{\"torrents\":[{"
           "\"hashString\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\",\"name\":\"Uppercase\","
           "\"leftUntilDone\":50,\"sizeWhenDone\":100,\"rateDownload\":10,\"rateUpload\":0,"
           "\"eta\":5,\"status\":4,\"error\":0,\"errorString\":\"\"}]}}",
           1);
    save_connection();
    app_on_load();
    torrent_t t = record(0);
    torrent_action(t.id, false);
    standin_request_t sent = take(PAUSE);
    assert(!strcmp((char *)sent.body, "{\"method\":\"torrent-stop\",\"arguments\":{\"ids\":["
                                      "\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"]}}"));
    app_on_load();
    standin_pair_t csrf = { "X-Transmission-Session-Id", "renewed" };
    standin_answer_headers(&csrf, 1);
    answer(PAUSE, 409, "", 7);
    sent = take(PAUSE);
    assert(!strcmp((char *)sent.body, "{\"method\":\"torrent-stop\",\"arguments\":{\"ids\":["
                                      "\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"]}}"));
    standin_answer_headers(NULL, 0);
    answer(PAUSE, 200, "{\"result\":\"success\"}", 7);
    take(LIST);
    connection.pending = connection.expected = 0;
    torrent_action(t.id, true);
    sent = take(RESUME);
    assert(!strcmp((char *)sent.body, "{\"method\":\"torrent-start\",\"arguments\":{\"ids\":["
                                      "\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"]}}"));
}
static void one(const char *hash, const char *name)
{
    char body[512];
    snprintf(body, sizeof body,
             "[{\"hash\":\"%s\",\"name\":\"%s\",\"amount_left\":50,\"size\":100,"
             "\"dlspeed\":10,\"upspeed\":0,\"eta\":5,\"state\":\"downloading\"}]",
             hash, name);
    answer(LIST, 200, body, 7);
}
static void card(void)
{
    for (int unloaded = 0; unloaded < 2; unloaded++) {
        setup(QB, false);
        one("0000000000000000000000000000000000000001", "A");
        app_on_button(BTN_OK_PRESSED);
        assert(place.card == 1);
        if (unloaded) {
            app_on_blur();
            app_on_load();
        }
        one("0000000000000000000000000000000000000002", "B");
        if (unloaded) {
            /* Restoring the old card must also verify its identity. */
            connection.boot = time_boot_id();
            place.boot = time_boot_id();
            place.fresh_until = 300000;
            app_on_focus();
        }
        app_on_button(BTN_OK_PRESSED);
        assert(standin()->request_count == 0);
        assert(connection.pending == 0 && connection.expected == 0);
        assert(!strcmp(record(0).name, "B"));
    }
}
static void refusal(void)
{
    const char *addresses[] = { "http://torrent.test:8080", "http://torrent.test:8080/transmission/web/" };
    for (int i = 0; i < 2; i++) {
        setup(-1, false);
        standin_set("address", addresses[i]);
        standin_set("password", "wrong");
        app_on_load();
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        standin_pair_t headers[] = { { "Server", "Transmission" },
                                     { "WWW-Authenticate", "Basic realm=\"Transmission\"" } };
        standin_answer_headers(headers, 2);
        take(PROBE); /* The qBittorrent request has no Basic credentials. */
        answer(PROBE, 401, "Unauthorized", 1);
        standin_request_t sent = take(PROBE);
        assert(strstr(sent.headers, "Authorization: Basic b3duZXI6d3Jvbmc=\n"));
        standin_answer_headers(headers, 2);
        answer(PROBE, 401, "Unauthorized", 7);
        assert(connection.client == TRANSMISSION && connection.status == REFUSED);
        assert(standin()->request_count == 0);
        standin_draw();
        assert(!strcmp(standin()->draw_text, "Wrong login\n"));
        app_on_load();
        standin_pass(300000);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        take(LIST);
        standin_answer_headers(headers, 2);
        answer(LIST, 401, "Unauthorized", 1000);
        assert(connection.status == REFUSED && standin()->request_count == 0);
    }
}
static void batch(int total, int remaining, const char *state)
{
    char body[8192];
    int  n = snprintf(body, sizeof body, "[");
    for (int i = 1; i <= total; i++) {
        n += snprintf(body + n, sizeof body - (size_t)n,
                      "%s{\"hash\":\"%040x\",\"name\":\"Torrent %d\",\"amount_left\":%d,\"size\":100,"
                      "\"dlspeed\":10,\"upspeed\":0,\"eta\":5,\"state\":\"%s\"}",
                      i == 1 ? "" : ",", i, i, remaining, state);
    }
    snprintf(body + n, sizeof body - (size_t)n, "]");
    answer(LIST, 200, body, 1);
}
static void many(bool changed)
{
    batch(11, changed ? 0 : 50, changed ? "error" : "downloading");
}
static void overflow(void)
{
    setup(QB, false);
    many(false);
    many(true);
    assert(notices.header.count == 22);
    app_on_load();
    due();
    assert(standin()->request_count == 0); /* Reserve room for the next whole observed batch. */
    for (int i = 0; i < 20; i++) {
        app_on_back();
        app_on_load();
    }
    many(false); /* Recovery cannot erase the already observed tail. */
    app_on_load();
    event_t event;
    assert(notices.header.count == 2);
    assert(get_event(0, &event) && event.kind == STR_ERROR);
    assert(!strcmp(event.name, "Torrent 11") && !strcmp(event.detail, "Client error"));
    app_on_back();
    app_on_load();
    assert(get_event(0, &event) && event.kind == STR_DOWNLOADED);
    assert(!strcmp(event.name, "Torrent 11") && !strcmp(event.detail, "100 B"));
    setup(QB, false);
    batch(20, 50, "downloading");
    batch(20, 50, "error");
    assert(notices.header.count == 20);
    batch(20, 50, "downloading");
    batch(20, 0, "error");
    app_on_load();
    assert(notices.header.count == 60 && count == 20);
    app_on_back();
    app_on_load();
    assert(notices.header.count == 59);
    assert(file_size("notices-stage", 13) == HOST_ERR_NOT_FOUND);
    const char *files[] = { "downloads-a", "downloads-b", "notices-a", "notices-b" };
    int         blocks = 0;
    for (int i = 0; i < 4; i++) {
        int bytes = file_size(files[i], (int32_t)strlen(files[i]));
        assert(bytes > 0);
        blocks += (bytes + 4095) / 4096;
    }
    /* Leave two blocks for strings.ru and manifest.ru within the same 32 KiB quota. */
    assert(blocks * 4096 == 24576);
    /* Repeat after both queue files have grown: overwrites alone retain their tails. */
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < 39; i++) {
            app_on_back();
            app_on_load();
        }
        assert(notices.header.count == 20 && !storage_failed);
        batch(20, 50, "downloading");
        batch(20, 0, "error");
        app_on_load();
        assert(notices.header.count == 60 && count == 20 && !storage_failed);
        app_on_back();
        app_on_load();
        assert(notices.header.count == 59 && !storage_failed);
    }
    connection.boot = time_boot_id();
    connection.action_at = time_uptime_ms();
    connection.expected = PAUSE;
    standin_pass(2000);
    app_on_timer(1);
    assert(standin()->request_count == 0);
}
int main(int argc, char **argv)
{
    void (*tests[])(void) = { renewal, spelling, card, refusal, overflow };
    for (int i = 0; i < 5; i++) {
        if (argc == 1 || atoi(argv[1]) == i + 1) {
            tests[i]();
        }
    }
    return 0;
}
