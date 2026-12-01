/* SPDX-License-Identifier: MIT */
#include "host_api.h"
#include <stdbool.h>
#include <stdlib.h>
static bool    unreadable_body;
static int32_t journal_read(const char *, int32_t, int32_t, void *, int32_t);
#define file_read journal_read
#include "support.h"
#undef file_read

static int32_t journal_read(const char *name, int32_t length, int32_t offset, void *bytes, int32_t size)
{
    if (unreadable_body && !strcmp(name, "notices-b") && offset >= HEADER_SIZE) {
        /* The contract permits a copied prefix before a read/close failure. */
        file_read(name, length, offset, bytes, size < 8 ? size : 8);
        return HOST_ERR_FAILED;
    }
    return file_read(name, length, offset, bytes, size);
}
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
static void eta(void)
{
    static const struct {
        const char *wire;
        int32_t     expected;
    } cases[] = {
        { "3000000000", -1 }, /* above UINT32_MAX the record is malformed (adapters.h) */
        { "-9223372036854775807", -1 }, { "8640000", -1 }, { "8639999", 8639999 }, { "240", 240 }, { "0", 0 }
    };
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        setup(QB, false);
        for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
            char body[512];
            snprintf(body, sizeof body,
                     "[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"Large\","
                     "\"size\":300000000000,\"amount_left\":300000000000,\"dlspeed\":100,"
                     "\"upspeed\":0,\"eta\":%s,\"state\":\"downloading\"}]",
                     cases[i].wire);
            answer(LIST, 200, body, piece);
            assert(connection.client == QB && connection.status == READY && count == 1);
            torrent_t t = record(0);
            assert(t.size == 300000000000ULL && t.percent == 0 && t.down == 100);
            assert(t.eta == cases[i].expected && t.state == DOWNLOADING);
            assert(notices.header.count == 0 && standin()->request_count == 0);
        }
    }
}
static void late_action(void)
{
    for (int client = QB; client <= DELUGE; client++) {
        for (int unloaded = 0; unloaded < 2; unloaded++) {
            for (int partial = 0; partial < 2; partial++) {
                setup(client, false);
                fixture(client == QB ? "qbittorrent" : client == DELUGE ? "deluge" : "transmission", 7);
                save_connection();
                open_card();
                app_on_button(BTN_OK_PRESSED);
                standin_request_t original = take(PAUSE);
                if (partial) {
                    app_on_data(original.tag, NULL, 0, HOST_DATA_FIRST, 200);
                }
                standin_pass(10000);
                if (unloaded) {
                    app_on_terminate();
                    app_on_load();
                    app_on_focus();
                    due(); /* Perinkpheral OS asks the refresh poll */
                } else {
                    app_on_timer(1);
                }
                if (unloaded && partial) {
                    /* The host drops the interrupted response at unload. */
                    assert(connection.expected == 0 && connection.pending == 0 && !receiving);
                    take(LIST);
                    fixture(client == QB ? "qbittorrent" : client == DELUGE ? "deluge" : "transmission", 7);
                    assert(connection.status == READY && count == 6);
                    continue;
                }
                assert(connection.expected == 0 && connection.pending == PAUSE);
                assert(!strcmp(connection.target, "0000000000000000000000000000000000000001"));
                assert(standin_timer_left(1) == 0 && standin()->request_count == 0);
                assert(record(0).state == DOWNLOADING && !record(0).paused);
                /* Refresh and button handling cannot replace the outstanding action. */
                standin_pass(1000);
                due();
                app_on_button(BTN_OK_PRESSED);
                assert(standin()->request_count == 0);
                if (partial) {
                    app_on_data(original.tag, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_ANSWER);
                    assert(connection.pending == 0 && connection.expected == 0 && !receiving);
                    continue;
                }
                if (client == TRANSMISSION) {
                    standin_pair_t header = { "X-Transmission-Session-Id", "late-session" };
                    standin_answer_headers(&header, 1);
                    answer(PAUSE, 409, "", 7);
                } else {
                    answer(PAUSE, client == QB ? 403 : 200,
                           client == QB ? "Forbidden" : "{\"id\":1,\"error\":{\"code\":1}}", 7);
                    take(LOGIN);
                    standin_pair_t header = { "Set-Cookie", client == QB ? "SID=late" : "_session_id=late" };
                    standin_answer_headers(&header, 1);
                    answer(LOGIN, 200, client == QB ? "Ok." : "{\"id\":1,\"result\":true,\"error\":null}", 1);
                }
                standin_request_t replay = take(PAUSE);
                assert(!strcmp(replay.url, original.url));
                assert(!strcmp((char *)replay.body, (char *)original.body));
                if (client == TRANSMISSION) {
                    assert(!strcmp((char *)replay.body,
                                   "{\"method\":\"torrent-stop\",\"arguments\":{\"ids\":["
                                   "\"0000000000000000000000000000000000000001\"]}}"));
                    assert(strstr(replay.headers, "X-Transmission-Session-Id: late-session\n"));
                }
                standin_answer_headers(NULL, 0);
                answer(PAUSE, 200,
                       client == QB       ? ""
                       : client == DELUGE ? "{\"id\":1,\"result\":null,\"error\":null}"
                                          : "{\"result\":\"success\"}",
                       7);
                take(LIST);
                assert(connection.pending == 0 && connection.expected == 0);
            }
        }
    }
}
static void journal(void)
{
    setup(QB, false);
    event_t       a = { .id = 1, .kind = STR_ERROR, .name = "A", .detail = "Disk full" };
    event_t       b = { .id = 2, .kind = STR_ERROR, .name = "B", .detail = "Disk full" };
    disk_header_t h;
    assert(disk_begin(&notices, &h));
    assert(disk_append(&notices, &h, &a, sizeof a));
    assert(disk_commit(&notices, &h));
    assert(copy_events(&h, 0));
    assert(disk_append(&notices, &h, &b, sizeof b));
    assert(disk_commit(&notices, &h));
    assert(notices.slot == 1 && notices.header.count == 2);
    unreadable_body = true;
    app_on_load();
    standin()->file_writes = 0;
    app_on_back();
    app_on_terminate();
    assert(standin()->file_writes == 0);
    assert(restore_failed && storage_failed);
    standin_draw();
    assert(!strcmp(standin()->draw_text, "Storage error.\n"));
    unreadable_body = false;
    app_on_back(); /* Read availability alone does not establish which state is newest. */
    assert(standin()->file_writes == 0);
    app_on_load();
    assert(!restore_failed && !storage_failed && notices.header.count == 2);
    event_t event;
    assert(get_event(0, &event) && !strcmp(event.name, "A"));
    assert(get_event(1, &event) && !strcmp(event.name, "B"));
    app_on_back();
    app_on_load();
    assert(notices.header.count == 1 && get_event(0, &event));
    assert(!strcmp(event.name, "B") && !strcmp(event.detail, "Disk full"));
    /* A fully readable checksum mismatch still permits recovery from the older slot. */
    unsigned char corrupt = 0;
    assert(file_write("notices-a", 9, HEADER_SIZE, &corrupt, 1) == HOST_OK);
    app_on_load();
    assert(!restore_failed && !storage_failed && notices.header.count == 2);
    app_on_back();
    app_on_load();
    assert(notices.header.count == 1 && get_event(0, &event) && !strcmp(event.name, "B"));
}
static void challenge(void)
{
    static const standin_pair_t headers[] = { { "WWW-Authenticate", "Basic realm=\"Transmission\"" },
                                              { "Server", "nginx" },
                                              { "Server", "Transmission" } };
    for (int count_headers = 1; count_headers <= 3; count_headers++) {
        for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
            setup(-1, false);
            standin_set("address", "http://torrent.test:8080/transmission/web/");
            standin_set("password", "wrong");
            app_on_load();
            app_on_focus();
            due(); /* Perinkpheral OS asks the refresh poll */
            take(PROBE);
            standin_answer_headers(headers, count_headers);
            answer(PROBE, 401, "Unauthorized", piece);
            standin_request_t sent = take(PROBE);
            assert(!strcmp(sent.url, "http://torrent.test:8080/transmission/web/transmission/rpc"));
            assert(strstr(sent.headers, "Authorization: Basic b3duZXI6d3Jvbmc=\n"));
            standin_answer_headers(headers, count_headers);
            answer(PROBE, 401, "Unauthorized", piece);
            assert(connection.client == TRANSMISSION && connection.status == REFUSED);
            assert(standin()->request_count == 0);
            standin_draw();
            assert(!strcmp(standin()->draw_text, "Wrong login\n"));
        }
    }
}
int main(int argc, char **argv)
{
    static void (*const tests[])(void) = { eta, late_action, journal, challenge };
    for (int i = 0; i < 4; i++) {
        if (argc == 1 || atoi(argv[1]) == i + 1) {
            tests[i]();
        }
    }
    return 0;
}
