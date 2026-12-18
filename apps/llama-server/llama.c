// SPDX-License-Identifier: MIT
/*
 * llama-server stats: the speed, the load and the models of a llama.cpp server in router mode.
 *
 * The refresh poll paces a cycle: GET /models, then GET /metrics?model=<id>&autoload=false for
 * each loaded model. Nothing here loads, wakes or unloads a model: /models and /metrics are the
 * router's requests that do not, and autoload=false keeps a model unloaded meanwhile so.
 *
 * What is kept between instances is one file, written when an instance ends with something new:
 * an instance off the screen lives for one answer.
 */
#include <stddef.h>

#include "app_draw.h"
#include "app_fixed.h"
#include "app_nav.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "json_pick.h"
#include "stats.h"
#include "strings.h"

#define MARGIN       HOST_UI_MARGIN
#define REFRESH_POLL 0

#define MODELS_MAX    30 /* rows of the list; the loaded models are kept first */
#define LOADED_MAX    8  /* models asked for their metrics in a cycle */
#define HISTORY_MAX   48 /* samples of the chart */
#define CHART_SPAN    45 /* the chart covers this many refresh intervals */
#define CYCLE_SECONDS 15 /* the answers of one refresh come within this */
#define GAP_SPAN      3  /* samples further apart than this many half-intervals are not joined */

#define RETRY_MAX_SECONDS 3600

#define STATE_FILE    "state"
#define STATE_VERSION 2

/* Request tags: /models has the first; a model's metrics have one made of its id, so that an
 * answer finds its model in any instance and after the list has changed. */
#define TAG_MODELS  HOST_REQUEST_FIRST
#define TAG_METRICS (HOST_REQUEST_FIRST + 1)

typedef struct {
    char    id[MODEL_ID_MAX + 1];
    uint8_t state;  /* model_state_t */
    int8_t  loaded; /* index in loaded[], or -1 */
    uint8_t cut;    /* the id may have lost its end: its metrics are not asked */
    uint8_t padding;
} model_t;

typedef struct {
    int16_t   model;                /* index in models[] */
    int16_t   speed;                /* the last speed known, SPEED_DECIMALS; -1: none */
    int32_t   worked;               /* it generated since the reading before */
    int64_t   memory;               /* bytes on the first device; 0: unknown */
    int64_t   base_tokens, base_ms; /* the reading the next speed is measured from */
    metrics_t now;                  /* the last valid reading; now.seen 0: none */
} loaded_t;

typedef struct {
    uint32_t at;    /* Unix time */
    uint16_t speed; /* of the model shown, SPEED_DECIMALS; 0: idle */
    uint16_t padding;
} sample_t;

/* Written whole, and only when its bytes changed: every field is set, padding included. */
typedef struct {
    int32_t  version;
    uint32_t server; /* the server the data belongs to: a hash of the setting */
    int32_t  status; /* of the last /models: HTTP status or HOST_FAILED_*; 0 before any */
    uint32_t retry_boot;
    int64_t  retry_until_ms; /* a server's Retry-After, in uptime of retry_boot */
    int32_t  model_count, loaded_count, history_count, padding;
    model_t  models[MODELS_MAX];
    loaded_t loaded[LOADED_MAX];
    sample_t history[HISTORY_MAX];
} snapshot_t;

/* The screen: kept in the session while the application is in the stack. */
typedef struct {
    app_nav_t nav;
    int32_t   selected, first;
    char      selected_id[MODEL_ID_MAX + 1]; /* the model the user chose; "" before any */
} place_t;
APP_SESSION_FITS(place_t);

enum { SCREEN_NOW, SCREEN_MODELS, SCREEN_TOTALS, SCREENS };
enum { VIEW_MODEL = 1 };
#define LIST_ROWS 4

static snapshot_t data;
static place_t    place;
static uint32_t   saved_hash;     /* of the bytes the file holds */
static bool       restore_failed; /* the file could not be read: it is not overwritten */
static bool       save_failed;    /* the last write was refused: shown until one is taken */
static bool       reading_models; /* a /models answer is being read */

static json_pick_t      pick;
static char             pick_lists[2304];
static metrics_reader_t reader;
static int32_t          reader_tag = -1;

static const char *const MODEL_PATHS[] = {
    "data[*].id",
    "data[*].status.value",
    "data[*].memory.effective.devices[0].model",
    "data[*].memory.effective.devices[0].context",
    "data[*].memory.effective.devices[0].compute",
    "data", /* has a value only when it is not the list */
};
enum { PATH_ID, PATH_STATUS, PATH_MODEL_BYTES, PATH_CONTEXT_BYTES, PATH_COMPUTE_BYTES, PATH_DATA, PATHS };

static const char *word(int32_t id)
{
    return app_string(id);
}

/* ---- Store ---- */

static uint32_t hash_bytes(const void *bytes, size_t size)
{
    const uint8_t *at = bytes;
    uint32_t       hash = 2166136261u;
    for (size_t i = 0; i < size; i++) {
        hash = (hash ^ at[i]) * 16777619u;
    }
    return hash;
}

static uint32_t server_hash(void)
{
    char    server[256];
    int32_t length = app_setting("server", server, sizeof server);
    return hash_bytes(server, (size_t)length);
}

static void reset_data(void)
{
    uint8_t *bytes = (uint8_t *)&data;
    for (size_t i = 0; i < sizeof data; i++) {
        bytes[i] = 0;
    }
    data.version = STATE_VERSION;
    data.server = server_hash();
}

static void load_data(void)
{
    int32_t read = file_read(STATE_FILE, sizeof STATE_FILE - 1, 0, &data, sizeof data);
    restore_failed = read == HOST_ERR_FAILED;
    saved_hash = hash_bytes(&data, sizeof data);
    bool valid = read == (int32_t)sizeof data && data.version == STATE_VERSION &&
                 data.server == server_hash() && data.model_count >= 0 && data.model_count <= MODELS_MAX &&
                 data.loaded_count >= 0 && data.loaded_count <= LOADED_MAX && data.history_count >= 0 &&
                 data.history_count <= HISTORY_MAX;
    for (int32_t i = 0; valid && i < data.model_count; i++) {
        const model_t *m = &data.models[i];
        valid = m->id[MODEL_ID_MAX] == '\0' && m->loaded >= -1 && m->loaded < data.loaded_count;
    }
    for (int32_t i = 0; valid && i < data.loaded_count; i++) {
        valid = data.loaded[i].model >= 0 && data.loaded[i].model < data.model_count;
    }
    if (!valid) {
        reset_data();
    }
}

static void save_data(void)
{
    uint32_t hash = hash_bytes(&data, sizeof data);
    if (restore_failed || hash == saved_hash) {
        return;
    }
    save_failed = file_write(STATE_FILE, sizeof STATE_FILE - 1, 0, &data, sizeof data) != HOST_OK;
    if (!save_failed) {
        saved_hash = hash;
    }
}

/* ---- The list ---- */

static int32_t refresh_seconds(void)
{
    return app_setting_seconds("every", 60);
}

static const model_t *shown_model(void)
{
    /* The list leads with a busy loaded model, then an idle one. */
    return data.model_count && data.models[0].loaded >= 0 ? &data.models[0] : NULL;
}

static const loaded_t *loaded_of(const model_t *m)
{
    return m && m->loaded >= 0 ? &data.loaded[m->loaded] : NULL;
}

/* Working on a request now, or generated since the reading before: a poll that falls between
 * two requests of a busy model does not make it idle. */
static bool is_busy(const loaded_t *l)
{
    return l && l->now.seen && (l->now.processing > 0 || l->worked);
}

static model_order_t order_of(const model_t *m, char *name, char *quant)
{
    char owner[MODEL_ID_MAX + 1];
    model_split(m->id, owner, name, quant);
    const loaded_t *l = loaded_of(m);
    return (model_order_t){ (model_state_t)m->state, is_busy(l) ? 1 : 0, name, quant };
}

static void sort_models(void)
{
    char name_a[MODEL_ID_MAX + 1], quant_a[MODEL_ID_MAX + 1], name_b[MODEL_ID_MAX + 1],
        quant_b[MODEL_ID_MAX + 1];
    /* Insertion sort: a few dozen rows, already in order after the first cycle. */
    for (int32_t i = 1; i < data.model_count; i++) {
        model_t       moving = data.models[i];
        model_order_t a = order_of(&moving, name_a, quant_a);
        int32_t       at = i;
        while (at > 0) {
            model_order_t b = order_of(&data.models[at - 1], name_b, quant_b);
            if (model_compare(&b, &a) <= 0) {
                break;
            }
            data.models[at] = data.models[at - 1];
            at--;
        }
        data.models[at] = moving;
    }
    for (int32_t i = 0; i < data.model_count; i++) {
        if (data.models[i].loaded >= 0) {
            data.loaded[data.models[i].loaded].model = (int16_t)i;
        }
    }
}

static int32_t find_model(const char *id)
{
    for (int32_t i = 0; i < data.model_count; i++) {
        if (app_text_equal(data.models[i].id, id)) {
            return i;
        }
    }
    return -1;
}

/* Keeps the selection on the model the user chose when the list changes, and in view. */
static void follow_selection(void)
{
    int32_t found = place.selected_id[0] ? find_model(place.selected_id) : -1;
    if (found >= 0) {
        place.selected = found;
    }
    if (place.selected >= data.model_count) {
        place.selected = data.model_count - 1;
    }
    if (place.selected < 0) {
        place.selected = 0;
    }
    if (place.selected < place.first) {
        place.first = place.selected;
    } else if (place.selected >= place.first + LIST_ROWS) {
        place.first = place.selected - LIST_ROWS + 1;
    }
    int32_t last_first = data.model_count > LIST_ROWS ? data.model_count - LIST_ROWS : 0;
    if (place.first > last_first) {
        place.first = last_first;
    }
    if (place.first < 0) {
        place.first = 0;
    }
}

/* ---- Network ---- */

static int32_t metrics_tag(const char *id)
{
    return TAG_METRICS +
           (int32_t)(hash_bytes(id, (size_t)app_text_length(id)) % (uint32_t)(INT32_MAX - TAG_METRICS));
}

/* The loaded model a metrics answer is for, or -1. */
static int32_t loaded_by_tag(int32_t tag)
{
    for (int32_t i = 0; i < data.loaded_count; i++) {
        if (metrics_tag(data.models[data.loaded[i].model].id) == tag) {
            return i;
        }
    }
    return -1;
}

/* "{{server}}" and the path: the setting may end with a slash. */
static bool url_of(const char *path, char *url, int32_t size)
{
    char    server[256];
    int32_t length = app_setting("server", server, sizeof server);
    if (!length) {
        return false;
    }
    app_text_t text;
    app_text_start(&text, url, size);
    app_text_add(&text, "{{server}}");
    app_text_add(&text, server[length - 1] == '/' ? path + 1 : path);
    return app_text_length(url) < size - 1;
}

static int32_t send_request(int32_t tag, const char *url)
{
    /* Only whether a key is set: a value that does not fit says so as well. */
    char              probe;
    int32_t           token = kv_get("token", 5, &probe, 0);
    bool              has_token = token > 0 || token == HOST_ERR_NO_SPACE;
    static const char AUTHORIZATION[] = "Authorization: Bearer {{token}}";
    return http_send(tag, HOST_HTTP_GET, url, app_text_length(url), has_token ? AUTHORIZATION : "",
                     has_token ? (int32_t)sizeof AUTHORIZATION - 1 : 0, NULL, 0);
}

static void start_cycle(void)
{
    if (data.retry_until_ms && data.retry_boot == time_boot_id() && time_uptime_ms() < data.retry_until_ms) {
        return;
    }
    char url[64];
    if (url_of("/models", url, sizeof url) && send_request(TAG_MODELS, url) != HOST_OK) {
        log_write(HOST_LOG_WARN, "llama-server /models refused", 28);
    }
}

/* The speed of the model shown, once a cycle: answers of one cycle update its sample. */
static void add_sample(void)
{
    int64_t now = time_now();
    if (now <= 0) {
        return;
    }
    const loaded_t *l = loaded_of(shown_model());
    int32_t         speed = is_busy(l) && l->speed > 0 ? l->speed : 0;
    uint16_t        value = (uint16_t)(speed > UINT16_MAX ? UINT16_MAX : speed);
    if (data.history_count) {
        sample_t *last = &data.history[data.history_count - 1];
        if ((int64_t)last->at <= now && (now - last->at) * 2 < refresh_seconds()) {
            if (now - last->at < CYCLE_SECONDS) {
                /* A later answer of the same cycle knows better; idle, the cycle has no sample. */
                last->speed = value;
                data.history_count -= !value;
            } else if (value > last->speed) {
                last->speed = value; /* asked again soon: the busiest reading stands */
            }
            return;
        }
    }
    if (!value) {
        return; /* idle is a gap in the line: nothing to store */
    }
    if (data.history_count == HISTORY_MAX) {
        for (int32_t i = 1; i < HISTORY_MAX; i++) {
            data.history[i - 1] = data.history[i];
        }
        data.history_count--;
    }
    data.history[data.history_count++] = (sample_t){ (uint32_t)now, value, 0 };
}

static void ask_metrics(void)
{
    int32_t asked = 0;
    for (int32_t i = 0; i < data.loaded_count; i++) {
        const model_t *m = &data.models[data.loaded[i].model];
        char           encoded[3 * MODEL_ID_MAX + 1], path[3 * MODEL_ID_MAX + 64], url[3 * MODEL_ID_MAX + 80];
        if (m->cut || !model_encode(m->id, encoded, sizeof encoded)) {
            continue;
        }
        app_text_t text;
        app_text_start(&text, path, sizeof path);
        app_text_add(&text, "/metrics?model=");
        app_text_add(&text, encoded);
        app_text_add(&text, "&autoload=false");
        asked += url_of(path, url, sizeof url) && send_request(metrics_tag(m->id), url) == HOST_OK;
    }
    if (!asked) {
        add_sample();
    }
}

/* No device holds a petabyte: a larger figure is not a size. */
#define MEMORY_BYTES_MAX (1LL << 50)

/* A byte count of a memory list, or -1 when the text is not one. */
static int64_t element_bytes(int32_t path, int32_t element)
{
    const char *text = json_pick_element(&pick, path, element);
    int64_t     value = -1;
    return text && app_fixed_parse(text, 0, &value) && value >= 0 && value <= MEMORY_BYTES_MAX ? value : -1;
}

/* json_pick cuts a value between UTF-8 characters: up to three bytes short of its limit. */
static bool id_may_be_cut(const char *id)
{
    int32_t length = app_text_length(id);
    bool    ascii = true;
    for (int32_t i = 0; i < length; i++) {
        ascii = ascii && (uint8_t)id[i] < 0x80;
    }
    return length >= MODEL_ID_MAX || (!ascii && length >= MODEL_ID_MAX - 3);
}

/* json_pick gives literals as text: an id or a status of null, true or false is not a name. */
static bool is_name(const char *text)
{
    return text && text[0] && !app_text_equal(text, "null") && !app_text_equal(text, "true") &&
           !app_text_equal(text, "false");
}

static model_state_t state_at(int32_t record, bool has_states)
{
    return has_states ? model_state_of(json_pick_element(&pick, PATH_STATUS, record)) : MODEL_LOADED;
}

/* An element kept this far from the end of the list buffer was kept before any was dropped:
 * one needs at most JSON_PICK_VALUE_MAX + 2 bytes, and the space only shrinks. */
#define WHOLE_BEFORE ((const char *)pick_lists + sizeof pick_lists - 2 * (JSON_PICK_VALUE_MAX + 2))

static bool kept_whole(int32_t path, int32_t element)
{
    const char *text = json_pick_element(&pick, path, element);
    return text && text < WHOLE_BEFORE;
}

/* The records of a list that was cut whose id and status are certainly paired: those kept
 * before the first element was dropped. */
static int32_t whole_records(int32_t ids, int32_t states)
{
    int32_t records = 0;
    while (records < ids && records < states && kept_whole(states ? PATH_STATUS : PATH_ID, records)) {
        records++;
    }
    return records;
}

/* Where record `record` ends in the list buffer: at the next record's id, or the buffer's end. */
static const char *record_end(int32_t record)
{
    const char *next = json_pick_element(&pick, PATH_ID, record + 1);
    return next ? next : (const char *)pick_lists + sizeof pick_lists;
}

/* Whether the answer is the router's list as it is documented; nothing is changed before. */
static bool models_valid(int32_t records, bool has_states)
{
    for (int32_t i = 0; i < records; i++) {
        const char *id = json_pick_element(&pick, PATH_ID, i);
        const char *state = has_states ? json_pick_element(&pick, PATH_STATUS, i) : NULL;
        /* A status lies in the record of its id: one record without a status shifts the rest. */
        if (!is_name(id) || (has_states && (!is_name(state) || state < id || state > record_end(i)))) {
            return false;
        }
    }
    return true;
}

/* Bytes on the first device of the record that runs from `start` to `end`, or -1. Sizes lie in
 * the record of their model, in the list buffer's order: the ones before it belong to records
 * that are not loaded and are passed. Memory is optional: a record without three valid sizes
 * keeps what was known. */
static int64_t record_memory(const char *start, const char *end, bool cut, int32_t next[3])
{
    int64_t total = 0;
    bool    found = true;
    for (int32_t path = PATH_MODEL_BYTES; path <= PATH_COMPUTE_BYTES; path++) {
        int32_t    *at = &next[path - PATH_MODEL_BYTES];
        const char *size = json_pick_element(&pick, path, *at);
        while (size && size < start) {
            size = json_pick_element(&pick, path, ++*at);
        }
        int64_t bytes = size && size < end && (!cut || size < WHOLE_BEFORE) ? element_bytes(path, *at) : -1;
        found = found && bytes >= 0;
        total += bytes;
    }
    return found ? total : -1;
}

/* The models answer, whole: the list, the loaded models with what was known of them, and what
 * each takes in memory. */
static bool accept_models(void)
{
    int32_t ids = json_pick_count(&pick, PATH_ID), states = json_pick_count(&pick, PATH_STATUS);
    bool    cut = json_pick_is_cut(&pick);
    /* Every record has an id and a status: the two lists pair up, or the answer is not understood.
     * A single model server has no status: its one model is loaded. Of a list too long for the
     * buffer, the records kept whole are taken. */
    if (json_pick_count(&pick, PATH_DATA) || (!cut && states && ids != states) || (!states && ids > 1)) {
        return false;
    }
    if (cut) {
        ids = whole_records(ids, states);
        states = states ? ids : 0;
    }
    if (!models_valid(ids, states > 0)) {
        return false;
    }
    /* What was known of the loaded models is carried over: the speed needs the last reading. */
    struct {
        char      id[MODEL_ID_MAX + 1];
        int16_t   speed;
        int32_t   worked;
        int64_t   memory, base_tokens, base_ms;
        metrics_t now;
    } before[LOADED_MAX];
    int32_t known = data.loaded_count;
    for (int32_t i = 0; i < known; i++) {
        app_text_copy(before[i].id, sizeof before[i].id, data.models[data.loaded[i].model].id);
        before[i].speed = data.loaded[i].speed;
        before[i].memory = data.loaded[i].memory;
        before[i].worked = data.loaded[i].worked;
        before[i].base_tokens = data.loaded[i].base_tokens;
        before[i].base_ms = data.loaded[i].base_ms;
        before[i].now = data.loaded[i].now;
    }
    data.model_count = data.loaded_count = 0;
    /* Two passes: the loaded models first, so that a long list cannot push them out. */
    for (int32_t pass = 0; pass < 2; pass++) {
        for (int32_t i = 0; i < ids && data.model_count < MODELS_MAX; i++) {
            const char   *id = json_pick_element(&pick, PATH_ID, i);
            model_state_t state = state_at(i, states > 0);
            if ((pass == 0) != (state == MODEL_LOADED)) {
                continue;
            }
            model_t *m = &data.models[data.model_count++];
            *m = (model_t){ .state = (uint8_t)state, .loaded = -1, .cut = id_may_be_cut(id) };
            app_text_copy(m->id, sizeof m->id, id);
            if (state == MODEL_LOADED && data.loaded_count < LOADED_MAX) {
                loaded_t *l = &data.loaded[data.loaded_count];
                *l = (loaded_t){ .model = (int16_t)(data.model_count - 1), .speed = -1 };
                for (int32_t k = 0; k < known; k++) {
                    if (app_text_equal(before[k].id, id)) {
                        l->speed = before[k].speed;
                        l->memory = before[k].memory;
                        l->worked = before[k].worked;
                        l->base_tokens = before[k].base_tokens;
                        l->base_ms = before[k].base_ms;
                        l->now = before[k].now;
                    }
                }
                m->loaded = (int8_t)data.loaded_count++;
            }
        }
    }
    int32_t next[3] = { 0, 0, 0 };
    for (int32_t i = 0; i < ids; i++) {
        int32_t at = state_at(i, states > 0) == MODEL_LOADED
                         ? find_model(json_pick_element(&pick, PATH_ID, i))
                         : -1;
        if (at >= 0 && data.models[at].loaded >= 0) {
            int64_t memory = record_memory(json_pick_element(&pick, PATH_ID, i), record_end(i), cut, next);
            if (memory >= 0) {
                data.loaded[data.models[at].loaded].memory = memory;
            }
        }
    }
    sort_models();
    return true;
}

/* A server's Retry-After holds the next cycle, whichever request it came with. */
static void record_retry(int32_t status)
{
    host_answer_info_t info = { 0 };
    answer_info(&info, sizeof info);
    int32_t delay = info.retry_after > 0 ? info.retry_after : status == 429 ? 60 : 0;
    if (delay > RETRY_MAX_SECONDS) {
        delay = RETRY_MAX_SECONDS; /* a date far ahead must not silence the application for good */
    }
    if (delay) {
        int64_t until = time_uptime_ms() + (int64_t)delay * 1000;
        if (data.retry_boot != time_boot_id() || until > data.retry_until_ms) {
            data.retry_boot = time_boot_id();
            data.retry_until_ms = until;
        }
    }
}

static void models_answer(const uint8_t *bytes, int32_t length, int32_t flags, int32_t status)
{
    if (flags & HOST_DATA_FAILED) {
        reading_models = false;
        data.status = status;
        return;
    }
    if (flags & HOST_DATA_FIRST) {
        data.status = status;
        record_retry(status);
        reading_models = status >= 200 && status < 300;
        if (reading_models) {
            json_pick_init(&pick, MODEL_PATHS, PATHS);
            json_pick_lists(&pick, pick_lists, sizeof pick_lists);
        }
    }
    if (!reading_models) {
        return;
    }
    if (!json_pick_feed(&pick, (const char *)bytes, (size_t)length)) {
        reading_models = false;
        data.status = HOST_FAILED_NO_ANSWER;
        return;
    }
    if (flags & HOST_DATA_LAST) {
        reading_models = false;
        if (!json_pick_finish(&pick) || !accept_models()) {
            data.status = HOST_FAILED_NO_ANSWER;
            return;
        }
        follow_selection();
        ask_metrics();
    }
}

static void metrics_answer(int32_t tag, const uint8_t *bytes, int32_t length, int32_t flags, int32_t status)
{
    if (flags & HOST_DATA_FIRST) {
        record_retry(status);
        metrics_start(&reader);
        reader_tag = status >= 200 && status < 300 ? tag : -1;
    }
    int32_t index = loaded_by_tag(tag);
    bool    read = false;
    if (!(flags & HOST_DATA_FAILED) && reader_tag == tag && index >= 0) {
        metrics_feed(&reader, bytes, length);
        if ((flags & HOST_DATA_LAST) && metrics_finish(&reader)) {
            read = true;
            loaded_t *l = &data.loaded[index];
            metrics_t base = { .predicted_tokens = l->base_tokens, .predicted_ms = l->base_ms };
            int32_t   speed = l->now.seen ? speed_between(&base, &reader.values) : -1;
            /* The base moves on with a measured speed, and when the counters started again. */
            if (!l->now.seen || speed >= 0 || reader.values.predicted_tokens < l->base_tokens ||
                reader.values.predicted_ms < l->base_ms) {
                l->base_tokens = reader.values.predicted_tokens;
                l->base_ms = reader.values.predicted_ms;
            }
            bool worked = l->now.seen && reader.values.predicted_tokens > l->now.predicted_tokens;
            if (speed < 0 && (reader.values.processing > 0 || worked) && l->speed < 0 &&
                reader.values.speed > 0) {
                /* No speed measured between readings yet: the server's own average stands in. */
                speed = reader.values.speed;
            }
            if (speed >= 0) {
                l->speed = (int16_t)(speed > INT16_MAX ? INT16_MAX : speed);
            }
            l->worked = worked;
            l->now = reader.values;
        }
    }
    if (flags & (HOST_DATA_FAILED | HOST_DATA_LAST)) {
        if (index >= 0 && !read) {
            /* No reading, and the model may have left memory: what runs on it is not known. The
             * counters stay for the next speed. */
            data.loaded[index].now.processing = data.loaded[index].now.deferred = 0;
            data.loaded[index].worked = 0;
        }
        reader_tag = -1;
        if (index >= 0) {
            /* The chart follows the model shown, from its own answer: another model's answer
             * would sample the shown one's reading of the cycle before. */
            bool shown = data.models[0].loaded == index;
            sort_models();
            follow_selection();
            if (shown || data.models[0].loaded == index) {
                add_sample();
            }
        }
    }
}

/* ---- Drawing ---- */

static int32_t small_height(void)
{
    return gfx_font_height(HOST_FONT_SMALL);
}

static int32_t text_height(void)
{
    return gfx_font_height(HOST_FONT_TEXT);
}

static int32_t width_of(int32_t style, const char *text)
{
    return ui_text_width(style, text, app_text_length(text));
}

static void text_at(int32_t x, int32_t y, int32_t style, const char *text, int32_t max_width)
{
    ui_draw_text(x, y, style, text, app_text_length(text), max_width);
}

static void text_right(int32_t right, int32_t y, int32_t style, const char *text)
{
    text_at(right - width_of(style, text), y, style, text, 0);
}

static void text_centered(int32_t center, int32_t y, int32_t style, const char *text)
{
    text_at(center - width_of(style, text) / 2, y, style, text, 0);
}

static int32_t value_width(int32_t font, const char *value, const char *unit)
{
    return ui_value_width(font, value, app_text_length(value), unit, app_text_length(unit));
}

static void value_at(int32_t x, int32_t y, int32_t font, const char *value, const char *unit)
{
    ui_draw_value(x, y, font, value, app_text_length(value), unit, app_text_length(unit));
}

static void rule(int32_t y)
{
    gfx_draw_rect(MARGIN, y, gfx_width() - 2 * MARGIN, 1, HOST_RECT_FILLED);
}

/* An icon, a value and a short word after it. */
#define ICON_CELL 2
#define ICON_SIZE (HOST_ICON_CELLS * ICON_CELL)
#define ICON_GAP  8
static int32_t side_width(const char *value, const char *unit)
{
    return ICON_SIZE + ICON_GAP + value_width(HOST_FONT_TEXT, value, unit);
}

static void side_at(int32_t x, int32_t y, int32_t icon, const char *value, const char *unit)
{
    gfx_draw_icon(x, y + (text_height() - ICON_SIZE) / 2, icon, ICON_CELL);
    value_at(x + ICON_SIZE + ICON_GAP, y, HOST_FONT_TEXT, value, unit);
}

static void number_text(int32_t number, char *out, int32_t size)
{
    app_text_t text;
    app_text_start(&text, out, size);
    app_text_add_number(&text, number);
}

static void percent_text(int32_t percent, char *out, int32_t size)
{
    app_text_t text;
    app_text_start(&text, out, size);
    if (percent < 0) {
        app_text_add(&text, "-");
        return;
    }
    app_text_add_number(&text, percent);
    app_text_add(&text, "%");
}

/* "unsloth  Q4_K_XL  57.7 GB": the owner when asked, the quantization, the memory when known. */
static void describe(const model_t *m, bool with_owner, char *out, int32_t size)
{
    char owner[MODEL_ID_MAX + 1], name[MODEL_ID_MAX + 1], quant[MODEL_ID_MAX + 1], gigabytes[16];
    model_split(m->id, owner, name, quant);
    app_text_t text;
    app_text_start(&text, out, size);
    const char     *parts[3] = { with_owner ? owner : "", quant, "" };
    const loaded_t *l = loaded_of(m);
    if (l && l->memory > 0) {
        format_gigabytes(l->memory, gigabytes, sizeof gigabytes);
        parts[2] = gigabytes;
    }
    for (int32_t i = 0; i < 3; i++) {
        if (!parts[i][0]) {
            continue;
        }
        if (out[0]) {
            app_text_add(&text, "  ");
        }
        app_text_add(&text, parts[i]);
        if (i == 2) {
            app_text_add(&text, " GB");
        }
    }
}

static void name_of(const model_t *m, char *out)
{
    char owner[MODEL_ID_MAX + 1], quant[MODEL_ID_MAX + 1];
    model_split(m->id, owner, out, quant);
    if (!out[0]) {
        app_text_copy(out, MODEL_ID_MAX + 1, m->id);
    }
}

/* The speed of a busy model; "-" while no generation has ended to measure it. */
static void speed_text(const loaded_t *l, char *out, int32_t size)
{
    if (l->speed > 0) {
        format_speed(l->speed, out, size);
    } else {
        app_text_copy(out, size, "-");
    }
}

/* A loaded model that is not busy: Idle when read, "-" when its metrics are not known or no
 * model is loaded. */
static const char *rest_word(const loaded_t *l)
{
    return l && l->now.seen ? word(STR_IDLE) : "-";
}

static const char *state_word(const model_t *m)
{
    switch ((model_state_t)m->state) {
    case MODEL_LOADED:
        return rest_word(loaded_of(m));
    case MODEL_LOADING:
        return word(STR_LOADING);
    case MODEL_SLEEPING:
        return word(STR_SLEEPING);
    case MODEL_DOWNLOADING:
        return word(STR_DOWNLOADING);
    default:
        return word(STR_UNLOADED);
    }
}

/* Generation speed over the chart's span: shaded under the line, the scale at the right and the
 * span's ends below. Idle is not sampled: a gap, like samples far apart, breaks the line. */
static void draw_chart(int32_t top, int32_t bottom)
{
    int32_t right = gfx_width() - MARGIN;
    int32_t axis = bottom - small_height() - 4;
    int32_t span = refresh_seconds() * CHART_SPAN;
    int64_t end = time_now();
    int64_t start = end - span;
    int32_t peak = 0;
    for (int32_t i = 0; i < data.history_count; i++) {
        if (data.history[i].at >= start && data.history[i].at <= end && data.history[i].speed > peak) {
            peak = data.history[i].speed;
        }
    }
    int32_t top_value = scale_top((peak + 9) / 10);
    char    scale[16];
    number_text(top_value, scale, sizeof scale);
    int32_t plot_right = right - width_of(HOST_UI_CAPTION, scale) - 8;
    text_right(right, top - small_height() / 2, HOST_UI_CAPTION, scale);
    int32_t width = plot_right - MARGIN;
    int32_t limit = top_value * 10;
    for (int32_t pass = 0; pass < 2 && end > 0; pass++) {
        gfx_set_color(pass ? HOST_INK : 5);
        int32_t  px = -1, py = 0;
        uint32_t previous_at = 0;
        for (int32_t i = 0; i < data.history_count; i++) {
            const sample_t *sample = &data.history[i];
            if (sample->at < start || sample->at > end) {
                continue;
            }
            bool joined = px >= 0 &&
                          (int64_t)(sample->at - previous_at) * 2 <= (int64_t)refresh_seconds() * GAP_SPAN;
            previous_at = sample->at;
            if (!sample->speed) {
                px = -1;
                continue;
            }
            int32_t x = MARGIN + (int32_t)((int64_t)(sample->at - start) * (width - 1) / span);
            int32_t value = sample->speed > limit ? limit : sample->speed;
            int32_t y = axis - 1 - (int32_t)((int64_t)value * (axis - top - 2) / limit);
            if (joined && x > px) {
                if (!pass) {
                    for (int32_t at = px; at <= x; at++) {
                        gfx_draw_line(at, py + (y - py) * (at - px) / (x - px), at, axis - 1);
                    }
                } else {
                    gfx_draw_line(px, py, x, y);
                }
            } else if (pass) {
                gfx_draw_rect(x - 1, y - 1, 3, 3, HOST_RECT_FILLED);
            }
            px = x;
            py = y;
        }
    }
    gfx_set_color(HOST_INK);
    gfx_draw_line(MARGIN, axis, plot_right, axis);
    if (end <= 0) {
        return;
    }
    for (int32_t i = 0; i < 4; i++) {
        int32_t x = MARGIN + i * (width - 1) / 3;
        gfx_draw_line(x, axis, x, axis + 2);
    }
    char from[16], to[16];
    app_time_text(start, HOST_TIME_CLOCK, from, sizeof from);
    app_time_text(end, HOST_TIME_CLOCK, to, sizeof to);
    text_at(MARGIN, axis + 4, HOST_UI_CAPTION, from, 0);
    text_right(plot_right, axis + 4, HOST_UI_CAPTION, to);
}

static void draw_now(void)
{
    int32_t         width = gfx_width();
    const model_t  *m = shown_model();
    const loaded_t *l = loaded_of(m);
    char            name[MODEL_ID_MAX + 1] = "", speed[16], running[12], queued[12];
    int32_t         y = 12;
    if (m) {
        name_of(m, name);
    }
    text_at(MARGIN, y, HOST_UI_CAPTION, m ? name : word(STR_NO_MODEL), width - 2 * MARGIN);
    y += small_height() + 4;
    number_text(l && l->now.seen ? l->now.processing : 0, running, sizeof running);
    number_text(l && l->now.seen ? l->now.deferred : 0, queued, sizeof queued);
    int32_t hero = gfx_font_height(HOST_FONT_DISPLAY);
    int32_t gap = 8, block = 2 * text_height() + gap;
    int32_t column = width - MARGIN - side_width(queued, word(STR_QUEUED));
    int32_t other = width - MARGIN - side_width(running, word(STR_RUNNING));
    if (other < column) {
        column = other;
    }
    /* The digits and the unit stand on the line the hourglass stands on. */
    int32_t side_y = y + (hero - block) / 2;
    int32_t ground = side_y + text_height() + gap + (text_height() - ICON_SIZE) / 2 + ICON_SIZE;
    if (is_busy(l)) {
        speed_text(l, speed, sizeof speed);
        value_at(MARGIN, ground - gfx_font_ascent(HOST_FONT_DISPLAY), HOST_FONT_DISPLAY, speed,
                 word(STR_TOK_S));
    } else {
        /* A long word takes the smaller face rather than the side column. */
        const char *rest = rest_word(l);
        int32_t font = value_width(HOST_FONT_DISPLAY, rest, "") <= column - MARGIN - gap ? HOST_FONT_DISPLAY
                                                                                         : HOST_FONT_LARGE;
        value_at(MARGIN, y + (hero - gfx_font_height(font)) / 2, font, rest, "");
    }
    side_at(column, side_y, HOST_ICON_PLAY, running, word(STR_RUNNING));
    side_at(column, side_y + text_height() + gap, HOST_ICON_HOURGLASS, queued, word(STR_QUEUED));
    y += hero + 14;
    draw_chart(y + small_height() / 2, gfx_height() - 8);
}

#define BAR_INSET   8
#define SCROLL_ROOM 12
static void draw_row(int32_t index, int32_t top, int32_t height, int32_t right)
{
    const model_t  *m = &data.models[index];
    const loaded_t *l = loaded_of(m);
    int32_t         text_y = top + (height - text_height() - small_height()) / 2;
    if (index == place.selected) {
        gfx_draw_rect(BAR_INSET, top + 2, right - 2 * BAR_INSET, height - 4, HOST_RECT_FILLED);
        gfx_set_color(HOST_PAPER);
    }
    int32_t value_right = right - MARGIN, status_width = 0;
    char    speed[16], name[MODEL_ID_MAX + 1], caption[96];
    if (is_busy(l)) {
        speed_text(l, speed, sizeof speed);
        status_width = value_width(HOST_FONT_TEXT, speed, word(STR_TOK_S));
        value_at(value_right - status_width, text_y, HOST_FONT_TEXT, speed, word(STR_TOK_S));
    } else if (m->state != MODEL_UNLOADED && m->state != MODEL_OTHER) {
        const char *state = state_word(m);
        status_width = width_of(HOST_UI_TEXT, state);
        text_right(value_right, text_y, HOST_UI_TEXT, state);
    }
    name_of(m, name);
    text_at(MARGIN, text_y, HOST_UI_TEXT, name,
            value_right - MARGIN - status_width - (status_width ? 14 : 0));
    describe(m, false, caption, sizeof caption);
    text_at(MARGIN, text_y + text_height(), HOST_UI_CAPTION, caption, value_right - MARGIN);
    gfx_set_color(HOST_INK);
}

static void draw_models(void)
{
    if (!data.model_count) {
        host_notice_t notice = { .icon = HOST_ICON_INFO };
        app_text_copy(notice.first, sizeof notice.first, word(STR_NO_MODELS));
        ui_draw_notice(&notice);
        return;
    }
    int32_t pitch = gfx_height() / LIST_ROWS;
    bool    scrolls = data.model_count > LIST_ROWS;
    int32_t right = gfx_width() - (scrolls ? SCROLL_ROOM : 0);
    for (int32_t i = place.first; i < place.first + LIST_ROWS && i < data.model_count; i++) {
        draw_row(i, (i - place.first) * pitch, pitch, right);
    }
    if (scrolls) {
        int32_t track_top = 10, track = LIST_ROWS * pitch - 20;
        int32_t thumb = track * LIST_ROWS / data.model_count;
        int32_t thumb_top = (track - thumb) * place.first / (data.model_count - LIST_ROWS);
        int32_t left = gfx_width() - 4 - 5;
        gfx_draw_rect(left + 2, track_top, 1, track, HOST_RECT_FILLED);
        gfx_draw_rect(left, track_top + thumb_top, 5, thumb, HOST_RECT_FILLED);
    }
}

/* The BACK key alone, centred in the row of actions: its action is its name. */
static void draw_back_key(void)
{
    int32_t height = gfx_height(), width = gfx_width();
    int32_t row = height - HOST_UI_ACTIONS_HEIGHT;
    gfx_draw_rect(0, row, width, 1, HOST_RECT_FILLED);
    int32_t y = height - HOST_UI_ACTIONS_HEIGHT / 2 + gfx_font_cap_height(HOST_FONT_TEXT) / 2 -
                gfx_font_ascent(HOST_FONT_TEXT);
    /* A key's width is known by drawing it: once outside the surface, then in place. */
    int32_t key = ui_draw_button(-4 * width, y, "BACK", 4, "", 0, 0);
    ui_draw_button((width - key) / 2, y, "BACK", 4, "", 0, 0);
}

/* A caption over a value, centred in a column of the band. */
static void band_item(int32_t x, int32_t width, int32_t y, const char *label, const char *value)
{
    int32_t center = x + width / 2;
    text_centered(center, y, HOST_UI_CAPTION, label);
    value_at(center - value_width(HOST_FONT_TEXT, value, "") / 2, y + small_height() + 2, HOST_FONT_TEXT,
             value, "");
}

static void draw_model(void)
{
    if (place.selected >= data.model_count) {
        draw_back_key();
        return;
    }
    const model_t  *m = &data.models[place.selected];
    const loaded_t *l = loaded_of(m);
    int32_t         width = gfx_width();
    char            name[MODEL_ID_MAX + 1], caption[96];
    int32_t         y = 8;
    name_of(m, name);
    text_at(MARGIN, y, HOST_UI_TEXT, name, width - 2 * MARGIN);
    y += text_height();
    describe(m, true, caption, sizeof caption);
    text_at(MARGIN, y, HOST_UI_CAPTION, caption, width - 2 * MARGIN);
    y += small_height() + 12;
    if (!l || !l->now.seen) {
        value_at(MARGIN, y, HOST_FONT_LARGE, state_word(m), "");
        draw_back_key();
        return;
    }
    char    speed[16], running[12], cache[12], generated[16], prompt[16], drafts[12];
    int32_t hero = gfx_font_height(HOST_FONT_LARGE);
    int32_t gap = 8, block = 2 * text_height() + gap;
    int32_t zone = block > hero ? block : hero;
    if (is_busy(l)) {
        speed_text(l, speed, sizeof speed);
        value_at(MARGIN, y + (zone - hero) / 2, HOST_FONT_LARGE, speed, word(STR_TOK_S));
    } else {
        value_at(MARGIN, y + (zone - hero) / 2, HOST_FONT_LARGE, rest_word(l), "");
    }
    number_text(l->now.processing, running, sizeof running);
    percent_text(cache_percent(l->now.cached_tokens, l->now.prompt_tokens), cache, sizeof cache);
    int32_t column = width - MARGIN - side_width("100%", word(STR_CACHE));
    int32_t other = width - MARGIN - side_width(running, word(STR_RUNNING));
    if (other < column) {
        column = other;
    }
    int32_t side_y = y + (zone - block) / 2;
    side_at(column, side_y, HOST_ICON_PLAY, running, word(STR_RUNNING));
    side_at(column, side_y + text_height() + gap, HOST_ICON_LAYERS, cache, word(STR_CACHE));

    int32_t bottom = gfx_height() - HOST_UI_ACTIONS_HEIGHT;
    int32_t band_y = bottom - 10 - (small_height() + 2 + text_height());
    int32_t dots_y = (y + zone + band_y) / 2;
    for (int32_t x = MARGIN; x < width - MARGIN; x += 4) {
        gfx_draw_rect(x, dots_y, 1, 1, HOST_RECT_FILLED);
    }
    format_count(l->now.predicted_tokens, generated, sizeof generated);
    format_count(l->now.prompt_tokens, prompt, sizeof prompt);
    percent_text(percent_of(l->now.accepted_tokens, l->now.draft_tokens), drafts, sizeof drafts);
    int32_t column_width = (width - 2 * MARGIN) / 3;
    band_item(MARGIN, column_width, band_y, word(STR_GENERATED), generated);
    band_item(MARGIN + column_width, column_width, band_y, word(STR_PROMPT), prompt);
    band_item(MARGIN + 2 * column_width, column_width, band_y, word(STR_DRAFTS), drafts);
    draw_back_key();
}

static void totals_cell(int32_t x, int32_t y, int32_t width, const char *label, const char *value)
{
    int32_t center = x + width / 2;
    text_centered(center, y, HOST_UI_CAPTION, label);
    int32_t value_width_px = app_text_width(HOST_FONT_LARGE, value);
    gfx_draw_text(center - value_width_px / 2, y + small_height() + 6, HOST_FONT_LARGE, value,
                  app_text_length(value));
}

/* The sum over the loaded models, each counted since it was loaded. */
static void draw_totals(void)
{
    int64_t generated = 0, prompt = 0, cached = 0, drafted = 0, accepted = 0;
    for (int32_t i = 0; i < data.loaded_count; i++) {
        const metrics_t *now = &data.loaded[i].now;
        if (now->seen) {
            generated += now->predicted_tokens;
            prompt += now->prompt_tokens;
            cached += now->cached_tokens;
            drafted += now->draft_tokens;
            accepted += now->accepted_tokens;
        }
    }
    char    texts[4][16];
    int32_t width = gfx_width(), height = gfx_height();
    format_count(generated, texts[0], sizeof texts[0]);
    format_count(prompt, texts[1], sizeof texts[1]);
    percent_text(cache_percent(cached, prompt), texts[2], sizeof texts[2]);
    percent_text(percent_of(accepted, drafted), texts[3], sizeof texts[3]);
    int32_t half_width = width / 2, half_height = height / 2;
    int32_t inset = (half_height - (small_height() + 6 + gfx_font_height(HOST_FONT_LARGE))) / 2;
    gfx_draw_rect(half_width, MARGIN, 1, height - 2 * MARGIN, HOST_RECT_FILLED);
    rule(half_height);
    totals_cell(0, inset, half_width, word(STR_GENERATED), texts[0]);
    totals_cell(half_width, inset, half_width, word(STR_PROMPT), texts[1]);
    totals_cell(0, half_height + inset, half_width, word(STR_PROMPT_CACHE), texts[2]);
    totals_cell(half_width, half_height + inset, half_width, word(STR_DRAFTS), texts[3]);
}

/* ---- Lifecycle ---- */

static void set_header(void)
{
    /* With nothing to show, the notice below says what is wrong: the header does not repeat it. */
    int32_t     status = data.model_count ? data.status : 200;
    const char *text = save_failed || restore_failed                    ? word(STR_STORAGE_ERROR)
                       : status == 401 || status == 403                 ? word(STR_DENIED)
                       : status != 0 && (status < 200 || status >= 300) ? word(STR_NO_CONTACT)
                                                                        : "llama.cpp";
    app_nav_set_header(&place.nav, text, false);
}

void app_on_load(void)
{
    save_failed = reading_models = false;
    reader_tag = -1;
    place = (place_t){ 0 };
    load_data();
}

void app_on_focus(void)
{
    place_t restored;
    if (app_session_load(&restored, sizeof restored)) {
        place = restored;
        place.selected_id[MODEL_ID_MAX] = '\0';
    } else {
        place = (place_t){ 0 };
    }
    app_nav_check(&place.nav, SCREENS);
    follow_selection();
    set_header();
}

void app_on_blur(void)
{
    if (!app_session_save(&place, sizeof place)) {
        log_write(HOST_LOG_WARN, "llama-server session save failed", 32);
    }
}

void app_on_terminate(void)
{
    save_data();
}

void app_on_settings(void)
{
    if (data.server != server_hash()) {
        reset_data();
        place.selected = place.first = 0;
        place.selected_id[0] = '\0';
        app_nav_go(&place.nav, SCREEN_NOW);
    }
    set_header();
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_data(int32_t request, const uint8_t *bytes, int32_t length, int32_t flags, int32_t status)
{
    if (request == REFRESH_POLL) {
        start_cycle();
        return;
    }
    if (request == TAG_MODELS) {
        models_answer(bytes, length, flags, status);
    } else if (request >= TAG_METRICS) {
        metrics_answer(request, bytes, length, flags, status);
    } else {
        return;
    }
    if (flags & (HOST_DATA_LAST | HOST_DATA_FAILED)) {
        /* Saved at once: an instance may end without app_on_terminate when power goes. */
        save_data();
        set_header();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

static void select_model(int32_t index)
{
    if (!data.model_count) {
        return;
    }
    place.selected = index < 0 ? 0 : index >= data.model_count ? data.model_count - 1 : index;
    app_text_copy(place.selected_id, sizeof place.selected_id, data.models[place.selected].id);
    follow_selection();
}

void app_on_button(int32_t event)
{
    int32_t step = event == BTN_DOWN_PRESSED ? 1 : event == BTN_UP_PRESSED ? -1 : 0;
    if (app_nav_view(&place.nav) == VIEW_MODEL) {
        if (step) {
            select_model(place.selected + step);
        }
    } else if (app_nav_button(&place.nav, event) == APP_NAV_IGNORED) {
        if (place.nav.screen == SCREEN_MODELS) {
            if (step) {
                select_model(place.selected + step);
            } else if (event == BTN_OK_PRESSED && data.model_count) {
                app_nav_open(&place.nav, VIEW_MODEL);
            }
        } else if (step) {
            app_nav_step(&place.nav, step);
        } else if (event == BTN_OK_PRESSED) {
            poll_run(REFRESH_POLL);
        }
    }
    set_header();
    screen_redraw(HOST_REDRAW_SOON);
}

void app_on_back(void)
{
    if (app_nav_button(&place.nav, BTN_BACK_PRESSED) == APP_NAV_IGNORED) {
        screen_leave();
        return;
    }
    set_header();
    screen_redraw(HOST_REDRAW_SOON);
}

void app_on_draw(void)
{
    if (!data.model_count && (data.status < 200 || data.status >= 300)) {
        /* Nothing known yet: what keeps it, Loading before the first answer. */
        ui_draw_reason(data.status);
        return;
    }
    if (app_nav_view(&place.nav) == VIEW_MODEL) {
        draw_model();
    } else if (place.nav.screen == SCREEN_MODELS) {
        draw_models();
    } else if (place.nav.screen == SCREEN_TOTALS) {
        draw_totals();
    } else {
        draw_now();
    }
}
