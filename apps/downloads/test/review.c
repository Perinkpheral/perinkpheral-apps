/* SPDX-License-Identifier: MIT */
#include "host_api.h"
#include <stdbool.h>
static int32_t screen_attempts;
static bool    deny_screen;
static void    review_screen_request(void);
#define screen_request review_screen_request
#include "support.h"
#undef screen_request

static void review_screen_request(void)
{
    screen_attempts++;
    if (!deny_screen) {
        screen_request();
    }
}
static standin_request_t take(void)
{
    standin_t *host = standin();
    assert(host->request_count > 0);
    standin_request_t request = host->requests[0];
    memmove(host->requests, host->requests + 1, (size_t)(--host->request_count) * sizeof request);
    return request;
}
static void answer(int32_t tag, int32_t status, const char *body)
{
    standin_data(tag, -1, status, body, (int32_t)strlen(body), 1, STANDIN_WHOLE, 0);
}
static void reply(int32_t status, const char *body)
{
    answer(take().tag, status, body);
}
static void header(const char *name, const char *value)
{
    static standin_pair_t pair;
    pair = (standin_pair_t){ name, value };
    standin_answer_headers(&pair, 1);
}
static void feed(const char *body)
{
    standin_answer_headers(NULL, 0);
    answer(request_tag(LIST), 200, body);
}
/* Inputs below use the clients' documented wire fields. Expected hashes, bytes,
 * labels and event counts are literal; no production encoder constructs an oracle. */
static void qb(const char *progress, const char *remaining, const char *state)
{
    char body[512];
    snprintf(body, sizeof body,
             "[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"Tracked\","
             "\"progress\":%s,\"amount_left\":%s,\"size\":6000000000,\"dlspeed\":4200000,"
             "\"upspeed\":200000,\"eta\":240,\"state\":\"%s\"}]",
             progress, remaining, state);
    feed(body);
}
static void transmission(bool swapped, bool modern)
{
    char body[1600];
    snprintf(
        body, sizeof body,
        modern
            ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"torrents\":["
              "{\"id\":%d,\"hash_string\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\","
              "\"name\":\"A\",\"percent_done\":0.5,\"size_when_done\":100,\"left_until_done\":50,"
              "\"rate_download\":10,\"rate_upload\":0,\"eta\":5,\"status\":4,\"error\":0,\"error_string\":"
              "\"\"},"
              "{\"id\":%d,\"hash_string\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\","
              "\"name\":\"B\",\"percent_done\":1,\"size_when_done\":100,\"left_until_done\":0,"
              "\"rate_download\":0,\"rate_upload\":10,\"eta\":-1,\"status\":6,\"error\":0,\"error_string\":"
              "\"\"}]}}"
            : "{\"result\":\"success\",\"arguments\":{\"torrents\":["
              "{\"id\":%d,\"hashString\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\","
              "\"name\":\"A\",\"percentDone\":0.5,\"sizeWhenDone\":100,\"leftUntilDone\":50,"
              "\"rateDownload\":10,\"rateUpload\":0,\"eta\":5,\"status\":4,\"error\":0,\"errorString\":\"\"},"
              "{\"id\":%d,\"hashString\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\","
              "\"name\":\"B\",\"percentDone\":1,\"sizeWhenDone\":100,\"leftUntilDone\":0,"
              "\"rateDownload\":0,\"rateUpload\":10,\"eta\":-1,\"status\":6,\"error\":0,\"errorString\":\"\"}"
              "]}}",
        swapped ? 2 : 1, swapped ? 1 : 2);
    feed(body);
}
static void deluge(const char *state, const char *progress, const char *remaining, bool finished)
{
    char body[800];
    snprintf(body, sizeof body,
             "{\"id\":1,\"error\":null,\"result\":{\"connected\":true,\"torrents\":{"
             "\"0000000000000000000000000000000000000001\":{\"name\":\"Tracked\",\"progress\":%s,"
             "\"total_size\":100,\"total_wanted\":100,\"total_remaining\":%s,\"is_finished\":%s,"
             "\"download_payload_rate\":10,\"upload_payload_rate\":0,\"eta\":10,\"state\":\"%s\","
             "\"message\":\"Disk full\"}}}}",
             progress, remaining, finished ? "true" : "false", state);
    feed(body);
}
static void finding01(void)
{
    for (int protected = 0; protected < 2; protected ++) {
        setup(-1, false);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        if (protected) {
            reply(403, "Forbidden");
            header("Set-Cookie", "SID=valid; path=/");
            reply(200, "Ok.");
        }
        standin_answer_headers(NULL, 0);
        reply(200, "v5.0.3");
        assert(connection.client == QB && connection.qb5 == 1);
        if (!protected) {
            assert(strstr(take().url, "/api/v2/auth/login"));
            header("Set-Cookie", "SID=valid; path=/");
            answer(request_tag(LOGIN), 200, "Ok.");
        }
        assert(!strcmp(take().url, "http://torrent.test:8080/api/v2/torrents/info"));
        fixture("qbittorrent", 1);
        app_on_button(BTN_OK_PRESSED);
        app_on_button(BTN_OK_PRESSED);
        assert(!strcmp(take().url, "http://torrent.test:8080/api/v2/torrents/stop"));
    }
}
static void finding02(void)
{
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    reply(401, "Unauthorized");
    assert(connection.client == TRANSMISSION);
    standin_request_t request = take();
    assert(!strcmp(request.url, "http://torrent.test:8080/transmission/rpc"));
    assert(strstr(request.headers, "Authorization: Basic b3duZXI6cGFzcw==\n"));
    assert(!strcmp((char *)request.body, "{\"method\":\"session-get\",\"arguments\":{}}"));
    header("X-Transmission-Session-Id", "csrf");
    answer(request.tag, 409, "");
    request = take();
    assert(strstr(request.headers, "X-Transmission-Session-Id: csrf\n"));
    assert(strstr((char *)request.body, "session-get"));
    standin_answer_headers(NULL, 0);
    answer(request.tag, 200, "{\"result\":\"success\"}");
    assert(strstr((char *)take().body, "torrent-get"));
    fixture("transmission", 1);
    assert(count == 6 && connection.status == READY);
    setup(-1, false);
    standin_set("password", "wrong");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    reply(401, "Unauthorized");
    request = take();
    assert(strstr(request.headers, "Authorization: Basic b3duZXI6d3Jvbmc=\n"));
    answer(request.tag, 401, "Unauthorized");
    assert(connection.client == TRANSMISSION && connection.status != REFUSED);
    request = take();
    assert(!strcmp(request.url, "http://torrent.test:8080/rpc"));
    header("X-Transmission-Session-Id", "csrf");
    answer(request.tag, 409, "");
    request = take();
    standin_answer_headers(NULL, 0);
    answer(request.tag, 200, "{\"result\":\"success\"}");
    request = take();
    answer(request.tag, 401, "Unauthorized");
    assert(connection.client == TRANSMISSION && connection.status == REFUSED);
    assert(!standin()->request_count);
}
static void finding03(void)
{
    for (int modern = 0; modern < 2; modern++) {
        setup(TRANSMISSION, modern);
        client_request(LIST);
        standin_request_t request = take();
        assert(strstr((char *)request.body, modern ? "hash_string" : "hashString"));
        transmission(false, modern);
        app_on_load();
        place.selected = 1;
        transmission(true, modern);
        assert(!notices.header.count && place.selected == 1);
        torrent_t t = record(1);
        torrent_action(t.id, false);
        request = take();
        assert(!strcmp((char *)request.body,
                       modern ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"torrent_stop\",\"params\":{"
                                "\"ids\":[\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"]}}"
                              : "{\"method\":\"torrent-stop\",\"arguments\":{\"ids\":["
                                "\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"]}}"));
    }
}
static void finding04(void)
{
    static const char *const fixtures[] = { "qbittorrent", "transmission", "transmission-modern", "deluge" };
    static const char *const bodies[4][2] = {
        { "hashes=0000000000000000000000000000000000000001",
          "hashes=0000000000000000000000000000000000000001" },
        { "{\"method\":\"torrent-stop\",\"arguments\":{\"ids\":[\"0000000000000000000000000000000000000001\"]"
          "}}",
          "{\"method\":\"torrent-start\",\"arguments\":{\"ids\":["
          "\"0000000000000000000000000000000000000001\"]}}" },
        { "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"torrent_stop\",\"params\":{\"ids\":["
          "\"0000000000000000000000000000000000000001\"]}}",
          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"torrent_start\",\"params\":{\"ids\":["
          "\"0000000000000000000000000000000000000001\"]}}" },
        { "{\"id\":1,\"method\":\"core.pause_torrent\",\"params\":[["
          "\"0000000000000000000000000000000000000001\"]]}",
          "{\"id\":1,\"method\":\"core.resume_torrent\",\"params\":[["
          "\"0000000000000000000000000000000000000001\"]]}" }
    };
    static const char *const urls[4][2] = {
        { "http://torrent.test:8080/api/v2/torrents/pause",
          "http://torrent.test:8080/api/v2/torrents/resume" },
        { "http://torrent.test:8080/transmission/rpc", "http://torrent.test:8080/transmission/rpc" },
        { "http://torrent.test:8080/transmission/rpc", "http://torrent.test:8080/transmission/rpc" },
        { "http://torrent.test:8080/json", "http://torrent.test:8080/json" }
    };
    const char
        *expired = "{\"id\":1,\"result\":null,\"error\":{\"code\":1,\"message\":\"Not authenticated\"}}";
    for (int variant = 0; variant < 4; variant++) {
        int client = variant == 0 ? QB : variant == 3 ? DELUGE : TRANSMISSION;
        for (int resume = 0; resume < 2; resume++) {
            setup(client, variant == 2);
            fixture(fixtures[variant], 1);
            torrent_t t = record(0);
            torrent_action(t.id, resume);
            standin_request_t original = take();
            assert(!strcmp(original.url, urls[variant][resume]));
            assert(!strcmp((char *)original.body, bodies[variant][resume]));
            /* Persist the target even if the selected row changes or the instance unloads. */
            app_on_load();
            place.selected = 1;
            if (client == TRANSMISSION) {
                header("X-Transmission-Session-Id", "replacement");
                answer(original.tag, 409, "");
            } else {
                answer(original.tag, client == DELUGE ? 200 : 403, client == DELUGE ? expired : "Forbidden");
                assert(strstr((char *)take().body, client == QB ? "username=" : "auth.login"));
                header("Set-Cookie", client == QB ? "SID=renewed; path=/" : "_session_id=renewed; path=/");
                answer(request_tag(LOGIN), 200,
                       client == QB ? "Ok." : "{\"id\":1,\"result\":true,\"error\":null}");
            }
            standin_request_t replay = take();
            assert(!strcmp(replay.url, urls[variant][resume]));
            assert(!strcmp((char *)replay.body, bodies[variant][resume]));
            assert(strstr(replay.headers, client == TRANSMISSION ? "X-Transmission-Session-Id: replacement\n"
                                          : client == QB         ? "Cookie: SID=renewed\n"
                                                                 : "Cookie: _session_id=renewed\n"));
            /* A second expiry must stop, rather than replay indefinitely. */
            answer(replay.tag,
                   client == DELUGE         ? 200
                   : client == TRANSMISSION ? 409
                                            : 403,
                   client == DELUGE ? expired : "");
            assert(!standin()->request_count);
        }
    }
}
static void finding05(void)
{
    setup(DELUGE, false);
    header("Set-Cookie", "_session_id=valid; path=/");
    answer(request_tag(LOGIN), 200, "{\"id\":1,\"result\":true,\"error\":null}");
    reply(200, "{\"id\":1,\"result\":false,\"error\":null}");
    standin_request_t request = take();
    assert(!strcmp((char *)request.body, "{\"id\":1,\"method\":\"web.get_hosts\",\"params\":[]}"));
    assert(strstr(request.headers, "Cookie: _session_id=valid\n"));
    answer(request.tag, 200,
           "{\"id\":1,\"result\":[[\"home\",\"127.0.0.1\",58846,\"localclient\"]],\"error\":null}");
    request = take();
    assert(!strcmp((char *)request.body, "{\"id\":1,\"method\":\"web.connect\",\"params\":[\"home\"]}"));
    answer(request.tag, 200, "{\"id\":1,\"result\":[\"core.get_torrents_status\"],\"error\":null}");
    assert(strstr((char *)take().body, "web.update_ui"));
    fixture("deluge", 1);
    assert(connection.status == READY && count == 6);
    /* An ambiguous host list or failed connection must remain offline without looping. */
    feed("{\"id\":1,\"result\":{\"connected\":false,\"torrents\":null},\"error\":null}");
    reply(200, "{\"id\":1,\"result\":[[\"one\",\"nas\",58846,\"user\"],[\"two\",\"nas2\",58846,\"user\"]],"
               "\"error\":null}");
    assert(connection.status == DAEMON_OFFLINE && !standin()->request_count);
}
static void finding06(void)
{
    setup(QB, false);
    qb("0", "6000000000", "forcedMetaDL");
    assert(count == 1 && connection.client == QB && record(0).state == DOWNLOADING);
    qb("0", "6000000000", "futureState");
    char      label[48];
    torrent_t t = record(0);
    left_text(&t, label);
    assert(count == 1 && connection.client == QB && !strcmp(label, "Unknown"));
    setup(DELUGE, false);
    deluge("Moving", "100", "68", false);
    assert(count == 1 && record(0).state == CHECKING);
    deluge("futureState", "32", "68", false);
    t = record(0);
    left_text(&t, label);
    assert(count == 1 && connection.client == DELUGE && !strcmp(label, "Unknown"));
}
static void finding07(void)
{
    setup(TRANSMISSION, false);
    feed("{\"result\":\"success\",\"arguments\":{\"torrents\":[{\"id\":1,"
         "\"hashString\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\"name\":\"Metadata\","
         "\"percentDone\":0,\"sizeWhenDone\":-1,\"leftUntilDone\":-1,\"rateDownload\":0,"
         "\"rateUpload\":0,\"eta\":-1,\"status\":4,\"error\":0,\"errorString\":\"\"}]}}");
    assert(count == 1 && connection.client == TRANSMISSION && connection.status == READY);
    assert(record(0).size == UINT64_MAX && record(0).percent == 0 && !notices.header.count);
    char size[48];
    size_text(record(0).size, size, sizeof size);
    assert(!strcmp(size, "Unknown"));
}
static void finding08(void)
{
    setup(DELUGE, false);
    deluge("Downloading", "32", "68", false);
    deluge("Error", "100", "68", false);
    assert(count == 1 && record(0).percent == 3200 && notices.header.count == 1);
    event_t event;
    assert(get_event(0, &event) && event.kind == STR_ERROR);
    assert(!strcmp(event.name, "Tracked") && !strcmp(event.detail, "Disk full"));
    setup(QB, false);
    qb("0.67", "1980000000", "downloading");
    qb("0.99999", "60000", "downloading");
    assert(record(0).percent == 9999 && !notices.header.count);
    qb("1", "0", "uploading");
    assert(notices.header.count == 1 && get_event(0, &event) && event.kind == STR_DOWNLOADED);
    assert(!strcmp(event.detail, "6.0 GB"));
    setup(QB, false);
    feed("[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"Large\","
         "\"progress\":0.99999,\"amount_left\":1,\"size\":9007199254740991,\"dlspeed\":10,"
         "\"upspeed\":0,\"eta\":1,\"state\":\"downloading\"}]");
    assert(record(0).percent == 9999 && !notices.header.count);
}
static void tracked(int32_t state, int32_t n)
{
    start_stream();
    for (int32_t i = 0; i < n; i++) {
        torrent_t t = { .state = (uint8_t)state, .percent = 5000 };
        set_hash(t.id, (i + 1));
        app_text_copy(t.name, sizeof t.name, "Tracked");
        retain_record(&t);
    }
}
static void many(bool finished, bool valid)
{
    char   body[8000];
    size_t at = 0;
    body[at++] = '[';
    for (int32_t i = 1; i <= 21; i++) {
        at += (size_t)snprintf(
            body + at, sizeof body - at,
            "%s{\"hash\":\"%040x\",\"name\":\"Tracked\",\"progress\":%s,\"amount_left\":%s,"
            "\"size\":100,\"dlspeed\":10,\"upspeed\":0,\"eta\":10,\"state\":\"%s\"}",
            i == 1 ? "" : ",", i, finished && i == 1 ? "1" : "0.5", finished && i == 1 ? "0" : "50",
            finished && i == 1 ? "uploading" : "downloading");
    }
    snprintf(body + at, sizeof body - at, valid ? "]" : ",null]");
    feed(body);
}
static void finding09(void)
{
    setup(QB, false);
    many(false, true);
    assert(count == 20 && hash_tail(record(0).id) == 1);
    many(true, false);
    assert(count == 20 && !notices.header.count && hash_tail(record(0).id) == 1);
    connection.client = QB;
    many(true, true);
    assert(count == 20 && hash_tail(record(0).id) == 2 && hash_tail(record(19).id) == 21);
    event_t event;
    assert(notices.header.count == 1 && get_event(0, &event) && event.kind == STR_DOWNLOADED);
    assert(!strcmp(event.name, "Tracked") && !strcmp(event.detail, "100 B"));
}
static void finding10(void)
{
    setup(QB, false);
    tracked(DOWNLOADING, 20);
    assert(accept_records());
    tracked(ERROR, 20);
    assert(accept_records() && notices.header.count == 20);
    torrent_t other = { .state = DOWNLOADING, .percent = 5000 };
    set_hash(other.id, 64);
    app_text_copy(other.name, sizeof other.name, "Another torrent");
    start_stream();
    retain_record(&other);
    assert(accept_records());
    other.state = ERROR;
    start_stream();
    retain_record(&other);
    assert(accept_records());
    assert(count == 1 && record(0).state == ERROR && notices.header.count == 21);
    for (int i = 0; i < 20; i++) {
        app_on_back();
    }
    start_stream();
    retain_record(&other);
    assert(accept_records());
    event_t event;
    assert(count == 1 && notices.header.count == 1 && get_event(0, &event));
    assert(event.kind == STR_ERROR && !strcmp(event.name, "Another torrent"));
    assert(!strcmp(event.detail, "Client error"));
}
static void finding11(void)
{
    setup(QB, false);
    screen_attempts = 0;
    deny_screen = true;
    fixture("qbittorrent", 1);
    fixture("qbittorrent-changed", 1);
    assert(notices.header.count == 2 && screen_attempts == 1 && !standin()->wants_screen);
    app_on_load();
    standin()->refuse_requests = HOST_ERR_FAILED;
    deny_screen = false;
    due();
    assert(screen_attempts == 2 && standin()->wants_screen && notices.header.count == 2);
}
static void finding12(void)
{
    setup(QB, false);
    standin_set("every", "15 min");
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    take();
    fixture("qbittorrent", 1);
    app_on_blur();
    standin_pass(1000);
    app_on_load();
    /* Taking the screen asks nothing, also after the pace: the refresh poll asks the list. */
    app_on_focus();
    app_on_focus();
    assert(!standin()->request_count);
    standin_pass(900000);
    app_on_focus();
    assert(!standin()->request_count);
    due();
    assert(standin()->request_count == 1);
    take();
    fixture("qbittorrent", 1);
    standin()->boot_id = 456;
    standin()->uptime_ms = 0;
    app_on_load();
    app_on_focus();
    assert(!standin()->request_count);
    due();
    assert(standin()->request_count == 1);
    /* A refused request is asked again by the next refresh. */
    setup(QB, false);
    standin()->refuse_requests = HOST_ERR_NO_SPACE;
    due();
    assert(!standin()->request_count);
    standin()->refuse_requests = HOST_OK;
    due();
    assert(standin()->request_count == 1);
}
static void finding13(void)
{
    for (int modern = 0; modern < 2; modern++) {
        setup(QB, false);
        standin_pair_t pairs[] = { { "Set-Cookie",
                                     modern ? "QBT_SID_8080=valid; path=/" : "SID=valid; path=/" },
                                   { "Set-Cookie", "preference=dark; path=/" } };
        standin_answer_headers(pairs, 2);
        answer(request_tag(LOGIN), 200, "Ok.");
        standin_request_t request = take();
        assert(strstr(request.headers, modern ? "Cookie: QBT_SID_8080=valid; preference=dark\n"
                                              : "Cookie: SID=valid; preference=dark\n"));
    }
}
static void finding14(void)
{
    for (int refused = 0; refused < 2; refused++) {
        setup(QB, false);
        fixture("qbittorrent", 1);
        answer(request_tag(LIST), refused ? 401 : 503, "");
        if (refused) {
            assert(strstr(take().url, "/api/v2/auth/login"));
            answer(request_tag(LOGIN), 401, "");
        }
        assert(count == 6);
        standin_draw();
        assert(strstr(standin()->draw_text, refused ? "Wrong login\n" : "Client offline\n"));
    }
}
static void finding15(void)
{
    const char *addresses[] = { "http://nas:9091/custom/web/", "http://nas:9091/custom/web/index.html" };
    for (int i = 0; i < 2; i++) {
        setup(-1, false);
        standin_set("address", addresses[i]);
        app_on_load();
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        reply(404, "");
        reply(404, "");
        reply(404, "");
        reply(404, "");
        reply(404, "");
        reply(404, "");
        if (i == 1) {
            /* index.html alone is tried before the full web/index.html suffix. */
            reply(404, "");
            reply(404, "");
            reply(404, "");
            reply(404, "");
        }
        assert(!strcmp(take().url, "http://nas:9091/custom/rpc"));
    }
}
int main(int argc, char **argv)
{
    static void (*const tests[])(void) = { finding01, finding02, finding03, finding04, finding05,
                                           finding06, finding07, finding08, finding09, finding10,
                                           finding11, finding12, finding13, finding14, finding15 };
    for (int i = 0; i < 15; i++) {
        if (argc == 1 || argv[1][0] == 'A' + i) {
            tests[i]();
        }
    }
    return 0;
}
