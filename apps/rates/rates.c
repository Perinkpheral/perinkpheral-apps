/* SPDX-License-Identifier: MIT */
#include "app_days.h"
#include "history.h"
#include "app_nav.h"
#include "app_state.h"
#include "app_text.h"
#include "app_ui.h"
#include "app_values.h"
#include "host_api.h"
#include "json_pick.h"
#include "strings.h"

#include "chart.h"

#define CURRENCIES_MAX 8
#define PICKERS        3
#define PER_PICKER     3
#define FIELDS         5
#define PATHS          (PER_PICKER * FIELDS + 1)

typedef struct {
    int32_t value;
    int32_t nominal;
    char    code[4], name[64], id[HISTORY_ID_BYTES];
} rate_t;
typedef struct {
    int32_t version, has_data;
    char    date[32];
    rate_t  rates[CURRENCIES_MAX];
} state_t;
_Static_assert(sizeof(state_t) <= HOST_KV_VALUE_MAX, "snapshot fits one store value");
static state_t state, incoming;
static bool    state_ready, status_ready, rotating_ready, requests_ready;
static bool    state_unsaved; /* the store refused the last write */
typedef struct {
    int32_t index;
    int64_t next_rotation_ms;
    int32_t rotating, saved_rotating;
} navigation_t;
APP_SESSION_FITS(navigation_t);
typedef struct {
    int32_t   version;
    char      code[4];
    history_t history;
} cached_history_t;
_Static_assert(sizeof(cached_history_t) * CURRENCIES_MAX <= 4096, "history fits one storage block");
static navigation_t     navigation;
static int32_t          rotating, saved_rotating;
static history_parser_t history_parser;
static bool             history_reading;
static cached_history_t chart;
static const char       HISTORY_FILE[] = "history";
#define HISTORY_FILE_LENGTH 7
#define ROTATE_TIMER        0
#define HISTORY_VERSION     1
#define SNAPSHOT_VERSION    2
#define HISTORY_ALARM       0
#define HISTORY_LEASE_MS    330000
typedef struct {
    uint32_t boot;
    int64_t  retry_at[CURRENCIES_MAX];
} history_requests_t;
static history_requests_t history_requests, saved_history_requests;
static void               request_histories(void);
static void               load_chart(void);

static json_pick_t pickers[PICKERS];
static char        paths[PICKERS][PATHS][40];
static const char *path_refs[PICKERS][PATHS];
static int32_t     count, active_pickers, status, saved_status;
static bool        reading;

/* Buffer initialization is shared, not expanded in each formatter. */
__attribute__((noinline)) static void start_text(app_text_t *text, char *buffer, int32_t size)
{
    app_text_start(text, buffer, size);
}

__attribute__((noinline)) static void add_pair(app_text_t *text, const char *first, const char *second)
{
    app_text_add(text, first);
    app_text_add(text, second);
}

static int32_t currency_count(void)
{
    int32_t n = app_setting_count("codes");
    return n > CURRENCIES_MAX ? CURRENCIES_MAX : n;
}

static bool valid_code(const char *code)
{
    for (int32_t index = 0; index < 3; ++index) {
        if (code[index] < 'A' || code[index] > 'Z') {
            return false;
        }
    }
    return code[3] == 0;
}

static void begin_reading(void)
{
    incoming = (state_t){ .version = SNAPSHOT_VERSION, .has_data = 1 };
    count = currency_count();
    active_pickers = count > 0 ? (count + PER_PICKER - 1) / PER_PICKER : 1;
    for (int32_t group = 0; group < active_pickers; group++) {
        static const char *const fields[] = { ".Value", ".Nominal", ".Name", ".ID", "" };
        path_refs[group][0] = paths[group][0];
        app_text_copy(paths[group][0], sizeof paths[group][0], "Date");
        for (int32_t slot = 0; slot < PER_PICKER; slot++) {
            int32_t i = group * PER_PICKER + slot;
            if (i >= count) {
                break;
            }
            char code[64];
            app_setting_item("codes", i, code, sizeof code);
            app_text_copy(incoming.rates[i].code, sizeof incoming.rates[i].code, code);
            for (int32_t f = 0; f < FIELDS; f++) {
                app_text_t text;
                int32_t    p = 1 + slot * FIELDS + f;
                path_refs[group][p] = paths[group][p];
                start_text(&text, paths[group][p], 40);
                add_pair(&text, "Valute.", valid_code(code) ? code : "INVALID");
                app_text_add(&text, fields[f]);
            }
        }
        int32_t slots = count - group * PER_PICKER;
        if (slots > PER_PICKER) {
            slots = PER_PICKER;
        }
        json_pick_init(&pickers[group], path_refs[group], 1 + slots * FIELDS);
    }
    reading = true;
}

static bool same_bytes(const void *first, const void *second, size_t length)
{
    const uint8_t *left = first, *right = second;
    for (size_t byte = 0; byte < length; byte++) {
        if (left[byte] != right[byte]) {
            return false;
        }
    }
    return true;
}

static bool save_history_requests(void)
{
    if (same_bytes(&history_requests, &saved_history_requests, sizeof history_requests)) {
        return true;
    }
    if (!requests_ready || !app_state_save("requests", &history_requests, sizeof history_requests)) {
        return false;
    }
    saved_history_requests = history_requests;
    return true;
}

static const rate_t *rate_for(int32_t index);

static bool take_response(void)
{
    for (int32_t group = 0; group < active_pickers; group++) {
        if (!json_pick_finish(&pickers[group])) {
            return false;
        }
    }
    const char *date = json_pick_value(&pickers[0], 0);
    if (!date || !history_day(date, true)) {
        return false;
    }
    app_text_copy(incoming.date, sizeof incoming.date, date);
    for (int32_t i = 0; i < count; i++) {
        rate_t      *rate = &incoming.rates[i];
        json_pick_t *pick = &pickers[i / PER_PICKER];
        int32_t      p = 1 + (i % PER_PICKER) * FIELDS;
        const char  *value = json_pick_value(pick, p);
        const char  *nominal = json_pick_value(pick, p + 1);
        const char  *name = json_pick_value(pick, p + 2);
        const char  *id = json_pick_value(pick, p + 3);
        /* A code never seen before may be unsupported. A known quote disappearing, a scalar record or a
         * partial record is a bad answer. */
        if (json_pick_value(pick, p + 4)) {
            return false;
        }
        if (!value && !nominal && !name && !id) {
            const rate_t *previous = rate_for(i);
            if (previous && previous->nominal) {
                return false;
            }
            continue;
        }
        if (!value || !nominal || !id || !history_valid_id(id) || !history_amount(value, 4, &rate->value) ||
            rate->value <= 0 || !history_amount(nominal, 0, &rate->nominal) || rate->nominal < 1) {
            return false;
        }
        if (name && !app_text_equal(name, "null") && !app_text_equal(name, "true") &&
            !app_text_equal(name, "false")) {
            app_text_copy(rate->name, sizeof rate->name, name);
        }
        app_text_copy(rate->id, sizeof rate->id, id);
    }
    bool changed = !same_bytes(&state, &incoming, sizeof state);
    state = incoming;
    /* A write the store refused is repeated with the next answer. */
    if (changed || state_unsaved) {
        state_unsaved = !state_ready || !app_state_save("state", &state, sizeof state);
    }
    return true;
}

static const rate_t *rate_for(int32_t index)
{
    char code[64];
    app_setting_item("codes", index, code, sizeof code);
    if (!valid_code(code)) {
        return 0;
    }
    for (int32_t slot = 0; slot < CURRENCIES_MAX; ++slot) {
        if (app_text_equal(state.rates[slot].code, code)) {
            return &state.rates[slot];
        }
    }
    return 0;
}

static bool read_history(int32_t index, cached_history_t *record)
{
    int32_t length = file_read(HISTORY_FILE, HISTORY_FILE_LENGTH, index * (int32_t)sizeof *record, record,
                               sizeof *record);
    if (length < 0 && length != HOST_ERR_NOT_FOUND) {
        *record = (cached_history_t){ 0 };
        return false;
    }
    if (length != sizeof *record || record->version != HISTORY_VERSION || record->history.count < 1 ||
        record->history.count > HISTORY_POINTS) {
        *record = (cached_history_t){ 0 };
    }
    record->code[sizeof record->code - 1] = 0;
    record->history.id[sizeof record->history.id - 1] = 0;
    return true;
}

static bool write_history(int32_t index, const cached_history_t *record)
{
    int32_t offset = index * (int32_t)sizeof *record;
    int32_t size = file_size(HISTORY_FILE, HISTORY_FILE_LENGTH);
    if (size == HOST_ERR_NOT_FOUND) {
        size = 0;
    } else if (size < 0) {
        return false;
    }
    static const uint8_t zeros[sizeof(cached_history_t)] = { 0 };
    while (size < offset) {
        int32_t length = offset - size;
        if (length > (int32_t)sizeof zeros) {
            length = sizeof zeros;
        }
        if (file_write(HISTORY_FILE, HISTORY_FILE_LENGTH, size, zeros, length) != HOST_OK) {
            return false;
        }
        size += length;
    }
    return file_write(HISTORY_FILE, HISTORY_FILE_LENGTH, offset, record, sizeof *record) == HOST_OK;
}

/* Cache identity check shared by loading, fetching and accepting history. */
__attribute__((noinline)) static bool history_matches(const cached_history_t *record, const rate_t *rate)
{
    return rate && app_text_equal(record->code, rate->code) && app_text_equal(record->history.id, rate->id);
}

static void load_chart(void)
{
    read_history(navigation.index, &chart);
    const rate_t *rate = rate_for(navigation.index);
    if (!history_matches(&chart, rate)) {
        chart = (cached_history_t){ 0 };
    }
}

static void append_date(app_text_t *text, int32_t day)
{
    int32_t year, month, date;
    app_date_from_days(day, &year, &month, &date);
    app_text_add_number(text, date);
    app_text_add(text, "/");
    app_text_add_number(text, month);
    app_text_add(text, "/");
    app_text_add_number(text, year);
}

static void request_histories(void)
{
    int32_t day = history_day(state.date, true);
    if (!day) {
        return;
    }
    int64_t now = time_uptime_ms(), next = 0;
    for (int32_t index = 0; index < currency_count(); ++index) {
        const rate_t *rate = rate_for(index);
        if (!rate || !rate->nominal || !history_valid_id(rate->id)) {
            continue;
        }
        cached_history_t previous;
        if (!read_history(index, &previous)) {
            continue;
        }
        if (history_matches(&previous, rate) && previous.history.count && previous.history.as_of >= day) {
            continue;
        }
        int64_t *retry_at = &history_requests.retry_at[index];
        if (*retry_at > now) {
            if (!next || *retry_at < next) {
                next = *retry_at;
            }
            continue;
        }
        char       url[192];
        app_text_t text;
        start_text(&text, url, sizeof url);
        app_text_add(&text, "https://www.cbr.ru/scripts/XML_dynamic.asp?date_req1=");
        append_date(&text, day - HISTORY_DAYS + 1);
        app_text_add(&text, "&date_req2=");
        append_date(&text, day);
        add_pair(&text, "&VAL_NM_RQ=", rate->id);
        /* A persisted lease covers queued and interrupted raw GETs across unloads. */
        *retry_at = now + HISTORY_LEASE_MS;
        if (!save_history_requests()) {
            *retry_at = 0; /* No request was queued; a later handler may retry the refused save. */
            if (!next || now + 60000 < next) {
                next = now + 60000;
            }
            continue;
        }
        if (http_send(HOST_REQUEST_FIRST + index, HOST_HTTP_GET, url, app_text_length(url), "", 0, "", 0) !=
            HOST_OK) {
            /* Refused: Perinkpheral OS counts it as a failure and asks the rates poll again, whose
             * answer asks this history again. */
            *retry_at = 0;
            save_history_requests();
            continue;
        }
        if (!next || *retry_at < next) {
            next = *retry_at;
        }
    }
    int32_t seconds = next ? (int32_t)((next - now + 999) / 1000) : 0;
    if (alarm_set(HISTORY_ALARM, seconds) != HOST_OK) {
        static const char message[] = "Could not schedule history retry";
        log_write(HOST_LOG_WARN, message, sizeof message - 1);
    }
}

static void update_header(void)
{
    app_nav_t nav = { .screens = currency_count(), .screen = navigation.index };
    app_nav_set_header(&nav, rotating ? app_string(STR_AUTO) : " ", true);
}

static void update_rotation(bool restart)
{
    char setting[16];
    app_setting("rotate", setting, sizeof setting);
    static const char *const choices[] = { "10 min", "5 min", "2 min" };
    static const uint8_t     intervals[] = { 10, 5, 2, 1 };
    int32_t                  choice;
    for (choice = 0; choice < 3; ++choice) {
        if (app_text_equal(setting, choices[choice])) {
            break;
        }
    }
    int32_t minutes = intervals[choice];
    if (!rotating || currency_count() < 2) {
        navigation.next_rotation_ms = 0;
        timer_set(ROTATE_TIMER, 0);
        return;
    }
    int64_t now = time_uptime_ms();
    if (restart || !navigation.next_rotation_ms) {
        navigation.next_rotation_ms = now + minutes * 60000;
    }
    /* Background deliveries must not restart the whole interval. */
    int64_t remaining = navigation.next_rotation_ms - now;
    timer_set(ROTATE_TIMER, remaining > 0 ? (int32_t)remaining : 1);
}

static void select_currency(int32_t step)
{
    /* A currency is a screen: the SDK screens count and step them. */
    app_nav_t nav = { .screens = currency_count(), .screen = navigation.index };
    if (!nav.screens) {
        return;
    }
    app_nav_step(&nav, step);
    navigation.index = nav.screen;
    load_chart();
    update_header();
}

void app_on_load(void)
{
    int32_t restored = app_state_load("state", &state, sizeof state, SNAPSHOT_VERSION);
    state_ready = restored == HOST_OK || restored == HOST_ERR_NOT_FOUND;
    if (restored != HOST_OK) {
        state = (state_t){ .version = SNAPSHOT_VERSION };
    }
    restored = kv_get("status", 6, &status, sizeof status);
    status_ready = restored >= 0 || restored == HOST_ERR_NOT_FOUND || restored == HOST_ERR_NO_SPACE;
    if (restored != sizeof status) {
        status = 0;
    }
    saved_status = status;
    state_unsaved = false;
    navigation = (navigation_t){ 0 };
    restored = kv_get("rotating", 8, &rotating, sizeof rotating);
    rotating_ready = restored >= 0 || restored == HOST_ERR_NOT_FOUND || restored == HOST_ERR_NO_SPACE;
    if (restored != sizeof rotating) {
        rotating = 0;
    }
    saved_rotating = rotating;
    restored = kv_get("requests", 8, &history_requests, sizeof history_requests);
    requests_ready = restored >= 0 || restored == HOST_ERR_NOT_FOUND || restored == HOST_ERR_NO_SPACE;
    if (restored != sizeof history_requests || history_requests.boot != time_boot_id()) {
        history_requests = (history_requests_t){ .boot = time_boot_id() };
    }
    saved_history_requests = history_requests;
    history_reading = false;
}

void app_on_terminate(void)
{
    save_history_requests();
    if (rotating_ready && rotating != saved_rotating &&
        app_state_save("rotating", &rotating, sizeof rotating)) {
        saved_rotating = rotating;
    }
    if (state_unsaved) {
        state_unsaved = !state_ready || !app_state_save("state", &state, sizeof state);
    }
}

void app_on_updated(void)
{
    kv_set("navigation", 10, NULL, 0);
    request_histories();
}

void app_on_intent(int32_t intent)
{
    if (intent == HOST_INTENT_STARTED || intent == HOST_INTENT_NETWORK_UP) {
        request_histories();
    }
}

void app_on_alarm(int32_t id)
{
    if (id == HISTORY_ALARM) {
        request_histories();
    }
}

void app_on_focus(void)
{
    if (!app_session_load(&navigation, sizeof navigation)) {
        navigation = (navigation_t){ 0 };
    } else if (rotating == navigation.saved_rotating) {
        rotating = navigation.rotating; /* A refused preference save stays visible and retryable. */
    }
    if (navigation.index < 0 || navigation.index >= currency_count()) {
        navigation.index = 0;
    }
    load_chart();
    update_header();
    update_rotation(false);
    request_histories();
}

void app_on_blur(void)
{
    navigation.rotating = rotating;
    navigation.saved_rotating = saved_rotating;
    if (!app_session_save(&navigation, sizeof navigation)) {
        static const char message[] = "Could not save resume state; returning may reset this screen.";
        log_write(HOST_LOG_WARN, message, sizeof message - 1);
    }
}

void app_on_settings(void)
{
    reading = history_reading = false;
    if (navigation.index >= currency_count()) {
        navigation.index = 0;
    }
    load_chart();
    update_header();
    update_rotation(true);
    request_histories();
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_button(int32_t event)
{
    /* Short and held presses alike: a currency is a screen, and held UP/DOWN switch screens everywhere. */
    if (event == BTN_UP_PRESSED || event == BTN_UP_LONG_PRESSED) {
        select_currency(-1);
    } else if (event == BTN_DOWN_PRESSED || event == BTN_DOWN_LONG_PRESSED) {
        select_currency(1);
    } else if (event == BTN_OK_PRESSED) {
        rotating = !rotating;
        if (rotating_ready && app_state_save("rotating", &rotating, sizeof rotating)) {
            saved_rotating = rotating;
        }
        update_header();
    } else {
        return;
    }
    update_rotation(true);
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_timer(int32_t id)
{
    if (id != ROTATE_TIMER || !rotating) {
        return;
    }
    if (time_uptime_ms() < navigation.next_rotation_ms) {
        update_rotation(false);
        return;
    }
    select_currency(1);
    update_rotation(true);
    screen_redraw(HOST_REDRAW_NORMAL);
}

static void history_answer(const uint8_t *data, int32_t length, int32_t flags, int32_t http_status)
{
    if (flags & HOST_DATA_FIRST) {
        history_start(&history_parser);
        history_reading = http_status >= 200 && http_status < 300;
    }
    if (flags & HOST_DATA_FAILED) {
        history_reading = false;
    }
    if (history_reading && length > 0) {
        history_reading = history_feed(&history_parser, data, (size_t)length);
    }
    if ((flags & HOST_DATA_LAST) && history_reading && history_finish(&history_parser)) {
        const history_t *fresh = &history_parser.result;
        int32_t          current_day = history_day(state.date, true);
        for (int32_t index = 0; index < currency_count(); ++index) {
            const rate_t *rate = rate_for(index);
            if (!rate || !app_text_equal(rate->id, fresh->id) || fresh->as_of > current_day) {
                continue;
            }
            cached_history_t previous;
            if (!read_history(index, &previous)) {
                continue;
            }
            bool same_currency = history_matches(&previous, rate);
            if (same_currency && previous.history.count && previous.history.as_of > fresh->as_of) {
                continue;
            }
            cached_history_t record = { .version = HISTORY_VERSION, .history = *fresh };
            app_text_copy(record.code, sizeof record.code, rate->code);
            bool changed = !same_bytes(&previous, &record, sizeof record);
            if (changed && !write_history(index, &record)) {
                continue;
            }
            if (index == navigation.index) {
                chart = record;
                screen_redraw(HOST_REDRAW_NORMAL);
            }
        }
    }
    if (flags & (HOST_DATA_LAST | HOST_DATA_FAILED)) {
        history_reading = false;
    }
}

void app_on_data(int32_t request, const uint8_t *data, int32_t length, int32_t flags, int32_t http_status)
{
    if (request >= HOST_REQUEST_FIRST && request < HOST_REQUEST_FIRST + CURRENCIES_MAX) {
        history_answer(data, length, flags, http_status);
        if (flags & (HOST_DATA_LAST | HOST_DATA_FAILED)) {
            int32_t delay = 60;
            if (http_status == 429) {
                host_answer_info_t info = { 0 };
                answer_info(&info, sizeof info);
                if (info.retry_after > 0) {
                    delay = info.retry_after;
                }
            }
            history_requests.retry_at[request - HOST_REQUEST_FIRST] = time_uptime_ms() +
                                                                      (int64_t)delay * 1000;
            save_history_requests();
            request_histories();
        }
        return;
    }
    if (request != 0) {
        return;
    }
    if (flags & HOST_DATA_FAILED) {
        status = http_status;
        reading = false;
    } else {
        if (flags & HOST_DATA_FIRST) {
            status = http_status;
            begin_reading();
        }
        if (reading && status >= 200 && status < 300) {
            for (int32_t group = 0; group < active_pickers; ++group) {
                json_pick_feed(&pickers[group], (const char *)data, length);
            }
            if (flags & HOST_DATA_LAST) {
                if (!take_response()) {
                    status = HOST_FAILED_NO_ANSWER;
                } else {
                    load_chart();
                    request_histories();
                }
            }
        }
    }
    if (flags & (HOST_DATA_LAST | HOST_DATA_FAILED)) {
        reading = false;
        if (status_ready && status != saved_status &&
            kv_set("status", 6, &status, sizeof status) == HOST_OK) {
            saved_status = status;
        }
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

static void draw_centered(int32_t center, int32_t y, int32_t font, const char *text)
{
    int32_t length = app_text_length(text);
    gfx_draw_text(center - gfx_text_width(font, text, length) / 2, y, font, text, length);
}

void app_on_draw(void)
{
    int32_t width = gfx_width(), height = gfx_height();
    if (state_unsaved || status != saved_status || rotating != saved_rotating) {
        draw_centered(width / 2, height / 2, HOST_FONT_TEXT, app_string(STR_SAVE_FAILED));
        return;
    }
    if (!currency_count()) {
        ui_draw_reason(HOST_FAILED_NOT_READY);
        return;
    }
    const rate_t *rate = rate_for(navigation.index);
    if (!rate || rate->nominal < 1) {
        if (!ui_draw_reason(status)) {
            draw_centered(width / 2, height / 2, HOST_FONT_TEXT, app_string(STR_NO_DATA));
        }
        return;
    }
    char       title[96], fitted[96], price[32];
    app_text_t text;
    bool       named = app_string(STR_CURRENCY_NAME)[0] && rate->name[0];
    start_text(&text, fitted, sizeof fitted);
    if (named) {
        const char *name = app_text_equal(rate->code, "JPY") ? app_string(STR_YEN) : rate->name;
        add_pair(&text, name, " (");
    }
    add_pair(&text, rate->code, named ? ")" : " / RUB");
    int32_t length = gfx_fit_text(HOST_FONT_TEXT, fitted, app_text_length(fitted), width - 2 * HOST_UI_MARGIN,
                                  title, sizeof title);
    gfx_draw_text(HOST_UI_MARGIN, HOST_UI_MARGIN, HOST_FONT_TEXT, title, length);
    start_text(&text, price, sizeof price);
    int32_t normalized = (int32_t)(rate->value / rate->nominal);
    app_text_add_number(&text, normalized / 10000);
    char fraction[6] = { app_string(STR_DECIMAL_POINT)[0], 0, 0, 0, 0, 0 };
    for (int32_t index = 4; index > 0; --index) {
        fraction[index] = (char)('0' + normalized % 10);
        normalized /= 10;
    }
    app_text_add(&text, fraction);
    int32_t row = HOST_UI_MARGIN + gfx_font_height(HOST_FONT_TEXT) + 4;
    ui_draw_value(HOST_UI_MARGIN, row, HOST_FONT_MEDIUM, price, app_text_length(price), "RUB", 3);
    int32_t chart_top = row + gfx_font_height(HOST_FONT_MEDIUM) + 8;
    int32_t caption_height = gfx_font_height(HOST_FONT_SMALL);
    if (chart.history.count > 1) {
        host_chart_t plot = { .x = HOST_UI_MARGIN,
                              .y = chart_top,
                              .width = width - 2 * HOST_UI_MARGIN,
                              .height = height - chart_top - caption_height - 8,
                              .kind = HOST_CHART_AREA,
                              .flags = HOST_CHART_RANGE_RIGHT | HOST_CHART_MARK_LAST,
                              .decimals = 4,
                              .count = chart.history.count };
        draw_market_chart(&plot, chart.history.values);
    } else {
        draw_centered(width / 2, chart_top + 30, HOST_FONT_SMALL, app_string(STR_NO_HISTORY));
    }
    char caption[64];
    start_text(&text, caption, sizeof caption);
    add_pair(&text, app_string(STR_PERIOD), " · ");
    append_date(&text, chart.history.count ? chart.history.days[chart.history.count - 1]
                                           : history_day(state.date, true));
    draw_centered(width / 2, height - caption_height - 4, HOST_FONT_SMALL, caption);
}
