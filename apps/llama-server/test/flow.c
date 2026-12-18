// SPDX-License-Identifier: MIT
/* A cycle against the stand-in host: the requests llama-server stats makes and never makes, the
 * answers in pieces, failures, a new instance in the middle of a cycle, the settings, the keys and
 * every screen drawn. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../llama.c"
#include "../stats.c"
#include "standin.h"

#define SERVER  "http://192.0.2.10:8080"
#define BUSY_ID "unsloth/Qwen4-35B-A3B-GGUF:Q4_K_XL"
#define IDLE_ID "Qwen/Qwen3-0.6B-GGUF:Q8_0"

static char *fixture(const char *name, int32_t *length)
{
    char        path[512];
    const char *file = __FILE__;
    const char *slash = strrchr(file, '/');
    snprintf(path, sizeof path, "%.*s/../../../tests/fixtures/llama-server/%s",
             slash ? (int)(slash - file) : 1, slash ? file : ".", name);
    FILE *in = fopen(path, "rb");
    assert(in);
    static char body[3][16384];
    static int  next;
    char       *buffer = body[next++ % 3];
    size_t      read = fread(buffer, 1, sizeof body[0] - 1, in);
    assert(!ferror(in) && read < sizeof body[0] - 1);
    fclose(in);
    buffer[read] = '\0';
    *length = (int32_t)read;
    return buffer;
}

static void setup(void)
{
    standin_reset();
    standin_handlers = (standin_handlers_t){
        .on_load = app_on_load,
        .on_focus = app_on_focus,
        .on_blur = app_on_blur,
        .on_terminate = app_on_terminate,
        .on_settings = app_on_settings,
        .on_back = app_on_back,
        .on_button = app_on_button,
        .on_draw = app_on_draw,
        .on_data = app_on_data,
    };
    standin_set("server", SERVER);
    standin_set("every", "1 min");
    standin_load();
    standin_focus();
}

static void due(void)
{
    standin_refresh(REFRESH_POLL);
}

/* The requests queued since the last call; every one is checked to be safe for the models. */
static int32_t take(standin_request_t *out, int32_t capacity)
{
    standin_t *host = standin();
    int32_t    count = host->request_count;
    assert(count <= capacity);
    for (int32_t i = 0; i < count; i++) {
        out[i] = host->requests[i];
        const char *url = out[i].url;
        assert(out[i].method == HOST_HTTP_GET);
        assert(!strncmp(url, "http://192.0.2.", strlen("http://192.0.2.")));
        const char *path = strchr(url + strlen("http://"), '/');
        assert(path);
        /* Only the two requests that neither load nor wake a model. */
        bool models = !strcmp(path, "/models");
        bool metrics = !strncmp(path, "/metrics?model=", 15) && strstr(path, "&autoload=false") &&
                       !strcmp(strstr(path, "&autoload=false"), "&autoload=false");
        assert(models || metrics);
    }
    host->request_count = 0;
    return count;
}

static standin_request_t take_one(const char *path)
{
    standin_request_t request[HOST_HTTP_PENDING_MAX];
    assert(take(request, HOST_HTTP_PENDING_MAX) == 1);
    assert(!strcmp(strchr(request[0].url + strlen("http://"), '/'), path));
    return request[0];
}

/* The one request queued, kept where an answer can point at it. */
static const standin_request_t *take_ref(const char *path)
{
    static standin_request_t kept;
    kept = take_one(path);
    return &kept;
}

static void answer(const standin_request_t *request, int32_t status, const char *body, int32_t length,
                   int32_t piece)
{
    standin_data(request->tag, -1, status, body, length, piece, STANDIN_WHOLE, 0);
}

static void answer_file(const standin_request_t *request, const char *name, int32_t piece)
{
    int32_t length;
    char   *body = fixture(name, &length);
    answer(request, 200, body, length, piece);
}

static const char *metrics_path(const char *encoded)
{
    static char path[160];
    snprintf(path, sizeof path, "/metrics?model=%s&autoload=false", encoded);
    return path;
}

/* /models in pieces, then the metrics of the two loaded models, each in its own pieces. */
static void cycle(int32_t piece, const char *busy_metrics)
{
    due();
    answer_file(take_ref("/models"), "models.json", piece);
    standin_request_t asked[HOST_HTTP_PENDING_MAX];
    assert(take(asked, HOST_HTTP_PENDING_MAX) == 2);
    for (int32_t i = 0; i < 2; i++) {
        bool busy = strstr(asked[i].url, "unsloth%2FQwen4-35B-A3B-GGUF%3AQ4_K_XL") != NULL;
        assert(busy || !strcmp(asked[i].url + strlen(SERVER), metrics_path("Qwen%2FQwen3-0.6B-GGUF%3AQ8_0")));
        assert(asked[i].headers_length == 0);
        if (busy) {
            int32_t length = (int32_t)strlen(busy_metrics);
            answer(&asked[i], 200, busy_metrics, length, piece);
        } else {
            answer_file(&asked[i], "metrics-idle.txt", piece);
        }
    }
}

static const loaded_t *loaded_named(const char *id)
{
    int32_t at = find_model(id);
    assert(at >= 0 && data.models[at].loaded >= 0);
    return &data.loaded[data.models[at].loaded];
}

/* The header's text after the screen count. */
static const char *header(void)
{
    int32_t     icon;
    const char *text = standin_header_text(HOST_HEADER_LEFT, &icon);
    const char *space = strchr(text, ' ');
    return space && space[-1] >= '0' && space[-1] <= '9' ? space + 1 : text;
}

static char *busy_text(int64_t predicted, const char *seconds, int32_t processing)
{
    static char text[1024];
    snprintf(text, sizeof text,
             "llamacpp:prompt_tokens_total 2.0707e+06\nllamacpp:prompt_tokens_cached_total 8.02951e+07\n"
             "llamacpp:tokens_predicted_total %lld\nllamacpp:tokens_predicted_seconds_total %s\n"
             "llamacpp:spec_decode_num_draft_tokens_total 759663\n"
             "llamacpp:spec_decode_num_accepted_tokens_total 442710\n"
             "llamacpp:predicted_tokens_seconds 50.6273\nllamacpp:requests_processing %d\n"
             "llamacpp:requests_deferred 0\n",
             (long long)predicted, seconds, processing);
    return text;
}

static void a_cycle_reads_the_router(void)
{
    for (int32_t piece = 1; piece <= 1024; piece = piece < 8 ? piece + 1 : piece * 3) {
        setup();
        assert(!strcmp(header(), "llama.cpp"));
        cycle(piece, busy_text(696366, "14413.8", 1));
        assert(data.status == 200 && data.model_count == 5 && data.loaded_count == 2);
        /* The busy model leads, the idle loaded one follows, then the rest by name. */
        assert(!strcmp(data.models[0].id, BUSY_ID) && !strcmp(data.models[1].id, IDLE_ID));
        assert(!strcmp(data.models[2].id, "huihui-ai/Huihui-Qwen3.8-27B-abliterated-GGUF:Q4_K_XL"));
        assert(!strcmp(data.models[3].id, "Qwen/Qwen3-8B-GGUF:Q8_0"));
        assert(!strcmp(data.models[4].id, "unsloth/Qwen4-35B-A3B-GGUF:Q8_K_XL"));
        const loaded_t *busy = loaded_named(BUSY_ID), *idle = loaded_named(IDLE_ID);
        assert(busy->memory == 24422034944LL + 26989948928LL + 6312633776LL);
        assert(idle->memory == 633495552LL + 939524096LL + 37828616LL);
        /* No generation ended between two readings yet: the server's own average stands in. */
        assert(busy->speed == 506 && busy->now.processing == 1 && idle->now.processing == 0);
        assert(data.history_count == 1 && data.history[0].speed == 506);
        assert(standin()->stray_draws == 0);
    }
}

static void the_speed_is_measured_between_readings(void)
{
    setup();
    cycle(64, busy_text(696366, "14413.8", 1));
    standin_pass(60000);
    cycle(64, busy_text(696366 + 1506, "14443.8", 1)); /* 1506 tokens in 30 s */
    assert(loaded_named(BUSY_ID)->speed == 502);
    standin_pass(60000);
    cycle(64, busy_text(696366 + 1506, "14443.8", 1)); /* still generating, nothing ended: kept */
    assert(loaded_named(BUSY_ID)->speed == 502);
    standin_pass(60000);
    cycle(64, busy_text(696366 + 1506, "14443.8", 0)); /* done: idle, the last speed kept for later */
    assert(loaded_named(BUSY_ID)->speed == 502 && !is_busy(loaded_named(BUSY_ID)));
    assert(data.history_count == 3 && data.history[2].speed == 502); /* idle is a gap, not a sample */
}

static void the_token_goes_in_a_header(void)
{
    setup();
    standin_set("token", "secret-key");
    due();
    standin_request_t request = take_one("/models");
    assert(!strcmp(request.headers, "Authorization: Bearer {{token}}"));
}

static void failures_keep_what_is_known(void)
{
    setup();
    cycle(100, busy_text(696366, "14413.8", 1));
    due();
    standin_request_t request = take_one("/models");
    answer(&request, 401, "Unauthorized", 12, 5);
    assert(data.status == 401 && data.model_count == 5 && !strcmp(header(), word(STR_DENIED)));
    standin_draw();
    due();
    request = take_one("/models");
    standin_data(request.tag, -1, 200, "{\"data\":[", 9, 4, STANDIN_FAILED, HOST_FAILED_NO_ANSWER);
    assert(data.status == HOST_FAILED_NO_ANSWER && data.model_count == 5 &&
           !strcmp(header(), word(STR_NO_CONTACT)));
    due();
    request = take_one("/models");
    answer(&request, 200, "{\"data\":[{\"id\":", 15, 3); /* cut short: not valid JSON */
    assert(data.status == HOST_FAILED_NO_ANSWER && data.model_count == 5);
    due();
    request = take_one("/models");
    /* A record without a status: the lists cannot be paired, the answer is not understood. */
    const char *unpaired = "{\"data\":[{\"id\":\"a\",\"status\":{\"value\":\"loaded\"}},{\"id\":\"b\"}]}";
    answer(&request, 200, unpaired, (int32_t)strlen(unpaired), 7);
    assert(data.status == HOST_FAILED_NO_ANSWER && data.model_count == 5);
    assert(take(&request, 1) == 0);
    /* A metrics answer that fails leaves the model's last reading. */
    due();
    answer_file(take_ref("/models"), "models.json", 200);
    assert(data.status == 200);
    standin_request_t asked[HOST_HTTP_PENDING_MAX];
    assert(take(asked, HOST_HTTP_PENDING_MAX) == 2);
    for (int32_t i = 0; i < 2; i++) {
        answer(&asked[i], 404, "Not Found", 9, 4);
    }
    /* ... and does not show the model busy on an old reading. */
    assert(loaded_named(BUSY_ID)->speed == 506 && !is_busy(loaded_named(BUSY_ID)));
    assert(!strcmp(header(), "llama.cpp"));
}

static void nothing_known_draws_the_reason(void)
{
    setup();
    standin_draw();
    due();
    standin_request_t request = take_one("/models");
    standin_data(request.tag, -1, HOST_FAILED_NO_NETWORK, NULL, 0, 1, STANDIN_WHOLE, 0);
    assert(data.status == HOST_FAILED_NO_NETWORK && !data.model_count);
    standin_draw();
}

static void a_server_answers_later(void)
{
    setup();
    due();
    standin_request_t request = take_one("/models");
    standin_pair_t    retry = { "Retry-After", "120" };
    standin_answer_headers(&retry, 1);
    answer(&request, 429, "", 0, 1);
    due();
    assert(take(&request, 1) == 0); /* Retry-After is honoured */
    standin_pass(121000);
    due();
    take_one("/models");
}

/* Metrics that come after their model left memory change nothing. */
static void late_metrics_are_ignored(void)
{
    setup();
    due();
    answer_file(take_ref("/models"), "models.json", 300);
    standin_request_t asked[HOST_HTTP_PENDING_MAX];
    assert(take(asked, HOST_HTTP_PENDING_MAX) == 2);
    due();
    const char *after = "{\"data\":[{\"id\":\"" IDLE_ID "\",\"status\":{\"value\":\"loaded\"}},"
                        "{\"id\":\"" BUSY_ID "\",\"status\":{\"value\":\"unloaded\"}}]}";
    answer(take_ref("/models"), 200, after, (int32_t)strlen(after), 64);
    assert(data.model_count == 2 && data.loaded_count == 1);
    standin_request_t again[2];
    assert(take(again, 2) == 1);
    for (int32_t i = 0; i < 2; i++) {
        if (strstr(asked[i].url, "Qwen4")) {
            const char *text = busy_text(696366, "14413.8", 1);
            answer(&asked[i], 200, text, (int32_t)strlen(text), 50);
        }
    }
    /* The unloaded model got no reading and the loaded one is not mixed up with it. */
    assert(data.models[find_model(BUSY_ID)].loaded < 0 && !loaded_named(IDLE_ID)->now.seen);
}

/* An instance off the screen lives for one answer: the cycle goes on in the next one. */
static void a_cycle_spans_instances(void)
{
    setup();
    due();
    answer_file(take_ref("/models"), "models.json", 300);
    standin_request_t asked[HOST_HTTP_PENDING_MAX];
    assert(take(asked, HOST_HTTP_PENDING_MAX) == 2);
    standin_leave();
    assert(standin()->file_writes > 0);
    for (int32_t i = 0; i < 2; i++) {
        reset_data(); /* a new instance starts with nothing in memory */
        standin_load();
        bool busy = strstr(asked[i].url, "Qwen4") != NULL;
        if (busy) {
            const char *text = busy_text(696366, "14413.8", 1);
            answer(&asked[i], 200, text, (int32_t)strlen(text), 33);
        } else {
            answer_file(&asked[i], "metrics-idle.txt", 33);
        }
        standin_terminate();
    }
    standin_load();
    assert(data.model_count == 5 && loaded_named(BUSY_ID)->speed == 506);
    assert(data.history_count == 1);
    /* An unchanged instance writes nothing. */
    int32_t writes = standin()->file_writes;
    standin_terminate();
    assert(standin()->file_writes == writes);
}

static void another_server_starts_afresh(void)
{
    setup();
    cycle(500, busy_text(696366, "14413.8", 1));
    standin_set("server", "http://192.0.2.11:8080/");
    app_on_settings();
    assert(data.model_count == 0 && data.history_count == 0 && data.status == 0);
    due();
    take_one("/models");
    standin_load();
    assert(data.model_count == 0);
}

static void a_slash_ends_the_address(void)
{
    setup();
    standin_set("server", SERVER "/");
    due();
    take_one("/models");
}

static void a_single_model_server_has_no_status(void)
{
    setup();
    due();
    const char *body = "{\"object\":\"list\",\"data\":[{\"id\":\"model.gguf\",\"object\":\"model\"}]}";
    answer(take_ref("/models"), 200, body, (int32_t)strlen(body), 9);
    assert(data.model_count == 1 && data.loaded_count == 1);
    take_one(metrics_path("model.gguf"));
}

static void keys_and_screens(void)
{
    setup();
    cycle(256, busy_text(696366, "14413.8", 1));
    standin_draw(); /* Now */
    standin_press(BTN_DOWN);
    assert(place.nav.screen == SCREEN_MODELS);
    standin_draw();
    standin_press(BTN_DOWN);
    standin_press(BTN_DOWN);
    assert(place.selected == 2 && !strcmp(place.selected_id, data.models[2].id));
    standin_press(BTN_OK);
    assert(app_nav_view(&place.nav) == VIEW_MODEL);
    standin_draw(); /* an unloaded model */
    standin_press(BTN_UP);
    standin_press(BTN_UP);
    assert(place.selected == 0);
    standin_draw(); /* the busy model */
    standin_press(BTN_DOWN);
    standin_draw(); /* the idle model */
    /* The list changes order: the selection stays on its model. */
    standin_pass(60000);
    cycle(256, busy_text(696366, "14413.8", 0));
    assert(!strcmp(data.models[place.selected].id, IDLE_ID));
    standin_press(BTN_BACK);
    assert(app_nav_view(&place.nav) != VIEW_MODEL && place.nav.screen == SCREEN_MODELS);
    standin_long_press(BTN_DOWN);
    assert(place.nav.screen == SCREEN_TOTALS);
    standin_draw();
    standin_press(BTN_OK); /* asks again */
    assert(standin()->polls_run[REFRESH_POLL] == 1);
    /* The screen and the selection come back with the session. */
    standin_leave();
    standin_load();
    standin_focus();
    assert(place.nav.screen == SCREEN_TOTALS);
    standin_press(BTN_BACK);
    assert(standin()->stray_draws == 0 && standin()->refused_draws == 0);
}

static void a_full_list_keeps_the_loaded(void)
{
    setup();
    due();
    static char body[16384];
    int32_t     at = snprintf(body, sizeof body, "{\"data\":[");
    for (int32_t i = 0; i < MODELS_MAX + 10; i++) {
        at += snprintf(body + at, sizeof body - (size_t)at,
                       "%s{\"id\":\"org/m%02d:Q4\",\"status\":{\"value\":\"%s\"}}", i ? "," : "", i,
                       i == MODELS_MAX + 9 ? "loaded" : "unloaded");
    }
    at += snprintf(body + at, sizeof body - (size_t)at, "]}");
    answer(take_ref("/models"), 200, body, at, 128);
    assert(data.model_count == MODELS_MAX && data.loaded_count == 1);
    char id[32], path[32];
    snprintf(id, sizeof id, "org/m%02d:Q4", MODELS_MAX + 9);
    snprintf(path, sizeof path, "org%%2Fm%02d%%3AQ4", MODELS_MAX + 9);
    assert(!strcmp(data.models[0].id, id));
    take_one(metrics_path(path));
}

/* The same answers at the same time draw the same picture, on every screen. */
static void identical_answers_draw_the_same(void)
{
    setup();
    cycle(1024, busy_text(696366, "14413.8", 1));
    uint64_t pictures[4];
    for (int32_t screen = 0; screen < 4; screen++) {
        pictures[screen] = standin_draw();
        standin_press(screen == 1 ? BTN_OK : BTN_DOWN);
    }
    standin_press(BTN_UP);
    standin_draw();
    standin_press(BTN_UP);
    standin_draw();
    standin_press(BTN_BACK);
    standin_draw();
    standin_long_press(BTN_UP);
    assert(place.nav.screen == SCREEN_NOW && place.selected == 0);
    cycle(1024, busy_text(696366, "14413.8", 1));
    for (int32_t screen = 0; screen < 4; screen++) {
        uint64_t picture = standin_draw();
        if (picture != pictures[screen]) {
            fprintf(stderr, "screen %d differs\n", screen);
        }
        assert(picture == pictures[screen]);
        standin_press(screen == 1 ? BTN_OK : BTN_DOWN);
    }
}

/* A list longer than the buffer: the records kept whole are taken, the loaded ones first. */
static void a_long_list_is_taken_in_part(void)
{
    setup();
    due();
    static char body[16384];
    int32_t     at = snprintf(body, sizeof body, "{\"data\":[");
    for (int32_t i = 0; i < 60; i++) {
        bool loaded = i == 3;
        at += snprintf(
            body + at, sizeof body - (size_t)at,
            "%s{\"id\":\"organization-with-a-long-name/model-%02d-GGUF:Q4_K_XL\",\"status\":{\"value\":"
            "\"%s\"}%s}",
            i ? "," : "", i, loaded ? "loaded" : "unloaded",
            loaded ? ",\"memory\":{\"effective\":{\"devices\":[{\"model\":1000000000,\"context\":"
                     "100000000,\"compute\":50000000}]}}"
                   : "");
    }
    at += snprintf(body + at, sizeof body - (size_t)at, "]}");
    answer(take_ref("/models"), 200, body, at, 256);
    assert(data.status == 200 && data.model_count > 10 && data.model_count < 60 && data.loaded_count == 1);
    assert(!strcmp(data.models[0].id, "organization-with-a-long-name/model-03-GGUF:Q4_K_XL"));
    assert(data.loaded[0].memory == 1150000000);
    for (int32_t i = 1; i < data.model_count; i++) {
        assert(data.models[i].state == MODEL_UNLOADED);
    }
    take_one(metrics_path("organization-with-a-long-name%2Fmodel-03-GGUF%3AQ4_K_XL"));
}

/* Without a status only a single model server is understood: its one model is loaded. */
static void several_models_need_a_status(void)
{
    setup();
    due();
    const char *body = "{\"data\":[{\"id\":\"a\"},{\"id\":\"b\"}]}";
    answer(take_ref("/models"), 200, body, (int32_t)strlen(body), 9);
    standin_request_t none[1];
    assert(data.model_count == 0 && data.status == HOST_FAILED_NO_ANSWER && take(none, 1) == 0);
}

/* Sizes that cannot be paired leave the memory that was known. */
static void unpaired_sizes_keep_the_memory(void)
{
    setup();
    cycle(512, busy_text(696366, "14413.8", 1));
    int64_t memory = loaded_named(IDLE_ID)->memory;
    due();
    const char *body = "{\"data\":[{\"id\":\"" IDLE_ID "\",\"status\":{\"value\":\"loaded\"},\"memory\":"
                       "{\"effective\":{\"devices\":[{\"model\":\"x\",\"context\":1,\"compute\":1}]}}}]}";
    answer(take_ref("/models"), 200, body, (int32_t)strlen(body), 30);
    assert(data.status == 200 && data.model_count == 1 && loaded_named(IDLE_ID)->memory == memory);
    standin()->request_count = 0;
}

/* Sizes of a model that is not loaded are passed; a loaded one without sizes keeps its own. */
static void sizes_belong_to_their_record(void)
{
    setup();
    due();
    const char *body =
        "{\"data\":[{\"id\":\"a\",\"status\":{\"value\":\"sleeping\"},\"memory\":{\"effective\":{\"devices\":"
        "[{\"model\":7,\"context\":7,\"compute\":7}]}}},{\"id\":\"b\",\"status\":{\"value\":\"loaded\"}},"
        "{\"id\":\"c\",\"status\":{\"value\":\"loaded\"},\"memory\":{\"effective\":{\"devices\":"
        "[{\"model\":1,\"context\":2,\"compute\":3}]}}}]}";
    answer(take_ref("/models"), 200, body, (int32_t)strlen(body), 17);
    assert(data.status == 200 && data.model_count == 3);
    assert(loaded_named("b")->memory == 0 && loaded_named("c")->memory == 6);
    standin()->request_count = 0;
}

/* A Retry-After far ahead holds the refresh for an hour at most. */
static void a_long_retry_is_capped(void)
{
    setup();
    due();
    standin_pair_t retry = { "Retry-After", "86400" };
    standin_answer_headers(&retry, 1);
    answer(take_ref("/models"), 503, "", 0, 1);
    standin_request_t none[1];
    standin_pass(1800000);
    due();
    assert(take(none, 1) == 0);
    standin_pass(1801000);
    due();
    take_one("/models");
}

/* With nothing loaded, Now shows no speed it has not read. */
static void nothing_loaded_is_not_idle(void)
{
    setup();
    due();
    const char *body = "{\"data\":[{\"id\":\"a\",\"status\":{\"value\":\"unloaded\"}}]}";
    answer(take_ref("/models"), 200, body, (int32_t)strlen(body), 17);
    assert(!shown_model() && !is_read(NULL));
    standin_draw();
}

/* A poll between two requests of a busy model: it generated since the reading before, so it
 * stays shown, busy and on the chart; a minute with nothing generated adds no sample. */
static void a_pause_between_requests_is_not_idle(void)
{
    setup();
    cycle(128, busy_text(696366, "14413.8", 1));
    standin_pass(60000);
    cycle(128, busy_text(696366 + 3000, "14473.8", 0)); /* between requests, 3000 tokens in 60 s */
    const loaded_t *busy = loaded_named(BUSY_ID);
    assert(is_busy(busy) && busy->speed == 500 && !strcmp(data.models[0].id, BUSY_ID));
    assert(data.history_count == 2 && data.history[1].speed == 500);
    standin_pass(60000);
    cycle(128, busy_text(696366 + 3000, "14473.8", 0)); /* nothing generated: idle */
    const loaded_t *rested = loaded_named(BUSY_ID);
    char            shown[16];
    speed_text(rested, shown, sizeof shown);
    assert(!is_busy(rested) && is_read(rested) && !strcmp(shown, "0") && data.history_count == 2);
    standin_draw();
}

int main(void)
{
    a_pause_between_requests_is_not_idle();
    sizes_belong_to_their_record();
    a_long_retry_is_capped();
    nothing_loaded_is_not_idle();
    several_models_need_a_status();
    unpaired_sizes_keep_the_memory();
    a_long_list_is_taken_in_part();
    identical_answers_draw_the_same();
    a_cycle_reads_the_router();
    the_speed_is_measured_between_readings();
    the_token_goes_in_a_header();
    failures_keep_what_is_known();
    nothing_known_draws_the_reason();
    a_server_answers_later();
    late_metrics_are_ignored();
    a_cycle_spans_instances();
    another_server_starts_afresh();
    a_slash_ends_the_address();
    a_single_model_server_has_no_status();
    keys_and_screens();
    a_full_list_keeps_the_loaded();
    puts("llama-server flow: ok");
    return 0;
}
