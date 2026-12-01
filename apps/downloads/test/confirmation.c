/* SPDX-License-Identifier: MIT */
#include "app_draw.h"
static char chosen[16];
static void capture_actions(const char *ok, const char *back);
#define app_draw_actions capture_actions
#include "support.h"
#undef app_draw_actions

static void capture_actions(const char *ok, const char *back)
{
    app_text_copy(chosen, sizeof chosen, ok);
    app_draw_actions(ok, back);
}
static standin_request_t take(int32_t operation)
{
    assert(standin()->request_count == 1);
    standin_request_t request = standin()->requests[0];
    standin()->request_count = 0;
    assert(request.tag == request_tag(operation));
    return request;
}
/* A one-torrent client answers in sequence: initial list, action acknowledgement,
 * stale immediate list, stale/confirmed 2 s list, stale/confirmed 6 s list. */
static void list_answer(int variant, bool complete, bool paused, int piece)
{
    char body[1024];
    if (connection.client == QB) {
        const char *state = paused     ? (complete ? (variant ? "stoppedUP" : "pausedUP")
                                                   : (variant ? "stoppedDL" : "pausedDL"))
                            : complete ? "uploading"
                                       : "downloading";
        snprintf(body, sizeof body,
                 "[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"Tracked\","
                 "\"amount_left\":%d,\"size\":100,\"dlspeed\":10,\"upspeed\":5,\"eta\":-1,"
                 "\"state\":\"%s\"}]",
                 complete ? 0 : 50, state);
    } else if (connection.client == TRANSMISSION) {
        snprintf(body, sizeof body,
                 connection.modern
                     ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"torrents\":[{"
                       "\"hash_string\":\"0000000000000000000000000000000000000001\",\"name\":\"Tracked\","
                       "\"percent_done\":%s,\"left_until_done\":%d,\"size_when_done\":100,"
                       "\"rate_download\":10,\"rate_upload\":5,\"eta\":-1,\"status\":%d,"
                       "\"error\":0,\"error_string\":\"\"}]}}"
                     : "{\"result\":\"success\",\"arguments\":{\"torrents\":[{"
                       "\"hashString\":\"0000000000000000000000000000000000000001\",\"name\":\"Tracked\","
                       "\"percentDone\":%s,\"leftUntilDone\":%d,\"sizeWhenDone\":100,"
                       "\"rateDownload\":10,\"rateUpload\":5,\"eta\":-1,\"status\":%d,"
                       "\"error\":0,\"errorString\":\"\"}]}}",
                 complete ? "1" : "0.5", complete ? 0 : 50,
                 paused     ? 0
                 : complete ? 6
                            : 4);
    } else {
        snprintf(body, sizeof body,
                 "{\"id\":1,\"error\":null,\"result\":{\"connected\":true,\"torrents\":{"
                 "\"0000000000000000000000000000000000000001\":{\"name\":\"Tracked\",\"progress\":%d,"
                 "\"total_remaining\":%d,\"total_wanted\":100,\"download_payload_rate\":10,"
                 "\"upload_payload_rate\":5,\"eta\":-1,\"state\":\"%s\",\"message\":\"\","
                 "\"is_finished\":%s}}}}",
                 complete ? 100 : 50, complete ? 0 : 50,
                 paused     ? "Paused"
                 : complete ? "Seeding"
                            : "Downloading",
                 complete ? "true" : "false");
    }
    standin_data(request_tag(LIST), -1, 200, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
    assert(count == 1 && connection.status == READY && !notices.header.count);
}
static void expect(bool complete, bool paused)
{
    torrent_t t = record(0);
    assert(hash_tail(t.id) == 1 && t.paused == paused && t.complete == complete);
    assert(t.state == (paused ? PAUSED : complete ? SEEDING : DOWNLOADING));
    char label[48];
    left_text(&t, label);
    assert(!strcmp(label, paused ? "Paused" : complete ? "Seeding" : "Downloading"));
    assert(t.percent == (complete ? 10000 : 5000));
    standin_draw();
    assert(!strcmp(chosen, paused ? "Resume" : "Pause"));
    assert(!strstr(standin()->draw_text, "Finished"));
}
static void start(int variant, bool complete, bool paused, int piece)
{
    setup(variant < 2 ? QB : variant < 4 ? TRANSMISSION : DELUGE, variant == 3);
    connection.qb5 = variant == 1;
    save_connection();
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_load();
    standin_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    take(LIST);
    list_answer(variant, complete, paused, piece);
    app_on_button(BTN_OK_PRESSED);
    expect(complete, paused);
}
static void acknowledged(int operation, int piece)
{
    standin_request_t request = take(operation);
    const char       *body = connection.client == QB       ? ""
                             : connection.client == DELUGE ? "{\"id\":1,\"result\":null,\"error\":null}"
                             : connection.modern           ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}"
                                                           : "{\"result\":\"success\"}";
    standin_data(request.tag, -1, 200, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
    assert(!connection.pending);
    take(LIST);
}
static void delayed(int variant, bool complete, bool resume, int piece, int confirmed)
{
    start(variant, complete, resume, piece);
    app_on_button(BTN_OK_PRESSED);
    expect(complete, !resume); /* The record and OK label change before the HTTP answer. */
    assert(standin_timer_left(1) == 2000);
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->request_count == 1); /* No duplicate command while HTTP is pending. */
    acknowledged(resume ? RESUME : PAUSE, piece);
    list_answer(variant, complete, confirmed == 0 ? !resume : resume, piece);
    expect(complete, !resume);
    if (!confirmed) {
        assert(!connection.expected && !standin_timer_left(1));
        return;
    }
    for (int round = 1; round <= 2; round++) {
        app_on_button(BTN_OK_PRESSED);
        assert(!standin()->request_count); /* No command while waiting for client confirmation. */
        standin_pass(round == 1 ? 1999 : 3999);
        app_on_timer(1); /* Early and duplicate callbacks must not add requests. */
        assert(!standin()->request_count);
        standin_pass(1);
        app_on_timer(1);
        assert(standin()->request_count == 1);
        app_on_timer(1);
        assert(standin()->request_count == 1);
        take(LIST);
        list_answer(variant, complete, confirmed == round ? !resume : resume, piece);
        assert(standin()->redraw_flags & HOST_REDRAW_SOON);
        expect(complete, !resume);
        if (confirmed == round) {
            assert(!connection.expected && !standin_timer_left(1));
            /* Once confirmed, a later client change is shown immediately. */
            list_answer(variant, complete, resume, piece);
            expect(complete, resume);
            return;
        }
        assert(standin_timer_left(1) == 4000);
    }
    /* Returning to the card restores the deadline without another action or list read. */
    standin_leave();
    standin_pass(2000);
    standin_load();
    standin_focus();
    assert(!standin()->request_count && standin_timer_left(1) == 2000);
    expect(complete, !resume);
    standin_pass(1999);
    expect(complete, !resume);
    standin_pass(1);
    app_on_timer(1);
    assert(!connection.expected && !standin_timer_left(1) && !standin()->request_count);
    expect(complete, resume); /* At 10 s, show the last actual client state. */
    app_on_button(BTN_OK_PRESSED);
    take(resume ? RESUME : PAUSE); /* The next action is allowed after the deadline. */
}
static void rejected(int variant)
{
    start(variant, true, false, 7);
    app_on_button(BTN_OK_PRESSED);
    standin_request_t request = take(PAUSE);
    const char       *body = "";
    standin_data(request.tag, -1, 503, body, 0, 7, STANDIN_WHOLE, 0);
    assert(!connection.expected && !connection.pending && !standin_timer_left(1));
    torrent_t t = record(0);
    assert(!t.paused && t.state == SEEDING && connection.status == UNREACHABLE);
}
static void cooldown(int variant)
{
    start(variant, true, false, 7);
    app_on_button(BTN_OK_PRESSED);
    standin_request_t request = take(PAUSE);
    standin_data(request.tag, -1, 429, "", 0, 7, STANDIN_WHOLE, 0);
    assert(!connection.pending && !connection.expected && !standin()->request_count);
    app_on_button(BTN_OK_PRESSED);
    assert(!connection.pending && !connection.expected && !standin()->request_count);
    expect(true, false);
    standin_pass(60000);
    app_on_button(BTN_OK_PRESSED);
    take(PAUSE);
    expect(true, true);
}
static void restarted(int variant, bool acknowledged_first)
{
    start(variant, true, false, 7);
    app_on_button(BTN_OK_PRESSED);
    if (acknowledged_first) {
        acknowledged(PAUSE, 7);
        list_answer(variant, true, false, 7);
    } else {
        take(PAUSE);
    }
    standin()->boot_id++;
    standin()->uptime_ms = 0;
    standin_load();
    standin_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    assert(!connection.pending && !connection.expected);
    take(LIST);
    list_answer(variant, true, false, 7);
    app_on_button(BTN_OK_PRESSED);
    expect(true, false);
    app_on_button(BTN_OK_PRESSED);
    take(PAUSE);
}
int main(void)
{
    for (int variant = 0; variant < 5; variant++) {
        for (int complete = 0; complete < 2; complete++) {
            for (int resume = 0; resume < 2; resume++) {
                for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
                    for (int confirmed = 0; confirmed < 4; confirmed++) {
                        delayed(variant, complete, resume, piece, confirmed);
                    }
                }
            }
        }
        rejected(variant);
        cooldown(variant);
        restarted(variant, false);
        restarted(variant, true);
    }
    /* Cached records written by the prior version also display Paused. */
    start(0, true, true, 7);
    torrent_t old = record(0);
    old.state = FINISHED;
    start_stream();
    retain_record(&old);
    assert(accept_records());
    expect(true, true);
    /* An error on a stopped torrent does not change its Paused label. */
    old.state = ERROR;
    char label[48];
    left_text(&old, label);
    assert(!strcmp(label, "Paused"));
    return 0;
}
