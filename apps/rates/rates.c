/* SPDX-License-Identifier: MIT */
#include "app_nav.h"
#include "app_state.h"
#include "app_ui.h"
#include "history.h"
#include "crypto.h"
#include <stddef.h>
#include "strings.h"
#include "chart.h"

#define PAIRS_MAX    8
#define ROTATE_TIMER 0

typedef struct {
    pair_t  pair;
    int32_t id;
    bool    crypto;
    int32_t base_leg, quote_leg;
} configured_pair_t;
static configured_pair_t pairs[PAIRS_MAX];
static int32_t           pair_count;

typedef struct {
    int32_t   id, status;
    history_t history;
} quote_t;

/* Four charts fit in one atomic KV value. Saving a quote touches only its group. */
typedef struct {
    int32_t version;
    quote_t quotes[PAIRS_MAX / 2];
} quotes_t;
_Static_assert(sizeof(quotes_t) <= HOST_KV_VALUE_MAX, "quote group must fit in KV");
static quotes_t          cache[2];
static const char *const cache_keys[] = { "state", "quotes2" };
#define QUOTES_VERSION 3
static bool cache_ready, dirty[2];

typedef struct {
    int32_t index;
    int64_t next_rotation_ms;
    int32_t rotating, saved_rotating;
} navigation_t;
APP_SESSION_FITS(navigation_t);
static navigation_t navigation;
static int32_t      rotating, saved_rotating;
static bool         rotating_ready;

/* What must outlive an instance beside the charts: the server's cooldown,
 * the rotation preference, and the base leg of the one two-leg crypto pair
 * in flight. Any delivery to another application unloads this one, on the
 * screen too, so the first leg cannot wait for the second in memory. One
 * value holds all three: a key for each would not fit the store beside
 * eight saved charts and the settings at their longest. */
typedef struct {
    int32_t   version;
    uint32_t  boot;
    int64_t   until;
    int32_t   rotating;
    int32_t   leg_id; /* the pair whose base leg is kept; 0 for none */
    history_t leg;
} cooldown_t;
#define COOLDOWN_VERSION 2
static cooldown_t cooldown;
static bool       cooldown_ready, cooldown_dirty;

/* One response has a header and at most 30 short daily observations: a CSV
 * line or a candles candle. A real 30-candle candles answer is about 5.6 KB,
 * so the room above it covers longer quotes; an answer too large for the
 * buffer is refused whole, never read truncated. The OS delivers one stream
 * at a time. Only LAST can commit it. */
static char    body[8192];
static int32_t body_length = -1, body_status, body_request;

static int32_t pair_index(int32_t id)
{
    for (int32_t i = 0; i < pair_count; i++) {
        if (pairs[i].id == id) {
            return i;
        }
    }
    return -1;
}

static void load_pairs(void)
{
    pair_count = 0;
    int32_t count = app_setting_count("codes");
    for (int32_t i = 0; i < count && pair_count < PAIRS_MAX; i++) {
        char item[64];
        app_setting_item("codes", i, item, sizeof item);
        configured_pair_t next = { 0 };
        if (pair_parse(item, &next.pair)) {
            next.id = pair_request_id(&next.pair);
            if (pair_index(next.id) >= 0) {
                /* Two lines ending at one request id are one pair; the
                 * second line loses its screen. */
                continue;
            }
            if (pair_is_crypto(&next.pair)) {
                next.crypto = true;
                next.base_leg = crypto_leg(next.pair.base);
                next.quote_leg = crypto_leg(next.pair.quote);
            }
        }
        pairs[pair_count++] = next;
    }
}

static quote_t *cached_slot(int slot)
{
    return &cache[slot / (PAIRS_MAX / 2)].quotes[slot % (PAIRS_MAX / 2)];
}

static const quote_t *find_quote(int32_t id)
{
    for (int i = 0; i < PAIRS_MAX; i++) {
        const quote_t *quote = cached_slot(i);
        if (quote->id == id) {
            return quote;
        }
    }
    return NULL;
}

static void save_quotes(void)
{
    for (int i = 0; i < 2; i++) {
        if (dirty[i] && cache_ready) {
            dirty[i] = !app_state_save(cache_keys[i], &cache[i], sizeof cache[i]);
        }
    }
}

static bool same_quote(const quote_t *left, const quote_t *right)
{
    if (left->id != right->id || left->status != right->status || left->history.day != right->history.day ||
        left->history.count != right->history.count || left->history.decimals != right->history.decimals) {
        return false;
    }
    for (int i = 0; i < HISTORY_DAYS; i++) {
        if (left->history.values[i] != right->history.values[i]) {
            return false;
        }
    }
    return true;
}

static void store_quote(const quote_t *fresh)
{
    const quote_t *previous = find_quote(fresh->id);
    if (previous && (previous->history.day > fresh->history.day || same_quote(previous, fresh))) {
        save_quotes();
        return;
    }
    for (int i = 0; i < PAIRS_MAX; i++) {
        quote_t *slot = cached_slot(i);
        /* Reuse a removed pair's slot only when this pair has no slot yet. */
        if (slot == previous || (!previous && (!slot->id || pair_index(slot->id) < 0))) {
            *slot = *fresh;
            dirty[i / (PAIRS_MAX / 2)] = true;
            save_quotes();
            return;
        }
    }
}

static void save_cooldown(void)
{
    if (cooldown_dirty && cooldown_ready) {
        cooldown_dirty = !app_state_save("cooldown", &cooldown, sizeof cooldown);
        if (!cooldown_dirty) {
            saved_rotating = cooldown.rotating;
        }
    }
}

static void save_rotating(void)
{
    if (rotating_ready && rotating != saved_rotating) {
        cooldown.rotating = rotating;
        cooldown_dirty = true;
        save_cooldown();
    }
}

static bool cooling_down(void)
{
    return !cooldown_ready || (cooldown.boot == time_boot_id() && cooldown.until > time_uptime_ms());
}

static void note_cooldown(int32_t status)
{
    host_answer_info_t info = { 0 };
    answer_info(&info, sizeof info);
    int32_t delay = info.retry_after > 0 ? info.retry_after : status == 429 ? 60 : 0;
    if (delay > 0) {
        int64_t until = time_uptime_ms() + (int64_t)delay * 1000;
        if (cooldown.boot != time_boot_id() || until > cooldown.until) {
            cooldown.boot = time_boot_id();
            cooldown.until = until;
            cooldown_dirty = true;
            save_cooldown();
        }
    }
}

/* Each side of a crypto pair is a candles answer against the USD anchor, and
 * the anchor itself is the constant 1 with nothing to ask for. A pair with
 * one leg is whole in its one answer. A pair with two asks for the base leg,
 * keeps it in the store, then asks for the quote leg; such pairs go one
 * after another, so one kept leg is enough. Every answer is read with what
 * the store holds: the instance that asked may be gone by then. */
static bool two_legs(const configured_pair_t *selected)
{
    return selected->crypto && selected->base_leg > 0 && selected->quote_leg > 0;
}

static bool send_leg(const configured_pair_t *selected, int32_t leg)
{
    char url[96];
    crypto_leg_url(url, sizeof url, leg == 0 ? selected->base_leg : selected->quote_leg);
    return http_send(selected->id + leg, HOST_HTTP_GET, url, app_text_length(url), "", 0, "", 0) == HOST_OK;
}

static void fail_pair(int32_t index, int32_t status)
{
    store_quote(&(quote_t){ .id = pairs[index].id, .status = status });
}

static void store_combined(int32_t index, const history_t *base, const history_t *quote)
{
    quote_t fresh = { .id = pairs[index].id };
    int32_t combined = crypto_combine(base, quote, &fresh.history);
    if (combined < 0) {
        /* No candles can change the size of this rate: a permanent no-rate. */
        fresh.status = 404;
    } else if (combined == 0) {
        fresh.status = HOST_FAILED_NO_ANSWER;
    }
    store_quote(&fresh);
}

/* Asks for the base leg of the first two-leg pair from `from` on. A pair
 * whose request cannot be queued fails and the next one takes its turn. */
static void start_two_legs(int32_t from)
{
    for (int32_t i = from; i < pair_count; i++) {
        if (!pairs[i].id || !two_legs(&pairs[i])) {
            continue;
        }
        if (cooling_down() || send_leg(&pairs[i], 0)) {
            return;
        }
        fail_pair(i, HOST_FAILED_NO_ANSWER);
    }
}

static void refresh_crypto(int32_t index)
{
    const configured_pair_t *selected = &pairs[index];
    if (selected->base_leg < 0 || selected->quote_leg < 0 ||
        (selected->base_leg == 0 && selected->quote_leg == 0)) {
        /* The source knows no candles of this combination, and two anchors
         * share one: there is nothing to ask for. */
        fail_pair(index, 404);
        return;
    }
    /* Two-leg pairs wait for their turn in start_two_legs(). */
    if (!two_legs(selected) && !send_leg(selected, selected->base_leg == 0)) {
        fail_pair(index, HOST_FAILED_NO_ANSWER);
    }
}

/* One whole candles answer of a crypto pair, or its failure. */
static void crypto_answer(int32_t index, int32_t leg, const history_t *parsed, int32_t failure)
{
    const configured_pair_t *selected = &pairs[index];
    if ((leg == 0 ? selected->base_leg : selected->quote_leg) <= 0) {
        return; /* no request goes out under this tag */
    }
    if (!two_legs(selected)) {
        if (failure) {
            fail_pair(index, failure);
            return;
        }
        history_t anchor;
        crypto_leg_constant(&anchor, parsed);
        store_combined(index, leg == 0 ? parsed : &anchor, leg == 0 ? &anchor : parsed);
        return;
    }
    if (failure) {
        fail_pair(index, failure);
    } else if (leg == 0) {
        cooldown.leg_id = selected->id;
        cooldown.leg = *parsed;
        cooldown_dirty = true;
        save_cooldown();
        if (!cooling_down() && send_leg(selected, 1)) {
            return; /* the pair ends with its quote leg */
        }
        fail_pair(index, HOST_FAILED_NO_ANSWER);
    } else if (cooldown.leg_id == selected->id) {
        store_combined(index, &cooldown.leg, parsed);
    } else {
        /* The kept leg is another pair's or was never saved. */
        fail_pair(index, HOST_FAILED_NO_ANSWER);
    }
    start_two_legs(index + 1);
}

static void request_pair(const configured_pair_t *selected, int32_t day)
{
    char url[128];
    history_url(url, sizeof url, &selected->pair, day);
    /* An odd tag asks for the latest publication to anchor an unknown clock. */
    if (http_send(selected->id + (day == 0), HOST_HTTP_GET, url, app_text_length(url), "", 0, "", 0) !=
        HOST_OK) {
        store_quote(&(quote_t){ .id = selected->id, .status = HOST_FAILED_NO_ANSWER });
    }
}

static void refresh(int32_t status)
{
    save_cooldown();
    int32_t day = (int32_t)(time_now() / 86400);
    for (int i = 0; i < pair_count; i++) {
        if (!pairs[i].id) {
            continue;
        }
        if (status < 0) {
            store_quote(&(quote_t){ .id = pairs[i].id, .status = status });
        } else if (!cooling_down()) {
            if (pairs[i].crypto) {
                refresh_crypto(i);
            } else {
                request_pair(&pairs[i], day);
            }
        }
    }
    if (status >= 0) {
        start_two_legs(0);
    }
}

static int32_t append_body(const uint8_t *data, int32_t length)
{
    if (length < 0 || length >= (int32_t)sizeof body - body_length) {
        return -1;
    }
    for (int32_t i = 0; i < length; i++) {
        if (!data[i]) {
            return -1;
        }
        body[body_length + i] = (char)data[i];
    }
    return body_length + length;
}

void app_on_data(int32_t request, const uint8_t *data, int32_t length, int32_t flags, int32_t status)
{
    if (request == 0) {
        if (flags & (HOST_DATA_LAST | HOST_DATA_FAILED)) {
            refresh(status);
            screen_redraw(HOST_REDRAW_NORMAL);
        }
        return;
    }
    if (request < HOST_REQUEST_FIRST) {
        return;
    }
    if (flags & HOST_DATA_FIRST) {
        body_request = request;
        body_status = status;
        body_length = 0;
        note_cooldown(status);
    }
    if (!(flags & HOST_DATA_FAILED)) {
        if (body_request != request) {
            return;
        }
        if (body_length >= 0) {
            body_length = append_body(data, length);
        }
        if (!(flags & HOST_DATA_LAST)) {
            return;
        }
        status = body_status;
    }
    body_request = 0;
    int32_t index = pair_index(request & ~1);
    if (index < 0) {
        return;
    }
    if (pairs[index].crypto) {
        int32_t   leg = request & 1;
        history_t parsed = { 0 };
        int32_t   stale = 0;
        bool      ready = false;
        if ((flags & HOST_DATA_FAILED) == 0 && status >= 200 && status < 300 && body_length >= 0) {
            body[body_length] = 0;
            int32_t today = (int32_t)(time_now() / 86400);
            if (crypto_leg_parse(body, &parsed) && (today <= 0 || parsed.day <= today)) {
                /* A listed market publishes a candle every UTC day; one
                 * older than a couple of days means the source stopped
                 * pricing this side. */
                if (today > 0 && parsed.day + 2 < today) {
                    stale = 1;
                } else {
                    ready = true;
                }
            }
        }
        /* A completed but unparseable body is a server problem, not a
         * property of the pair: the transient message, as the fiat path
         * gives it. A stopped leg is permanent instead. */
        int32_t failure = 0;
        if (!ready) {
            if (stale) {
                failure = 404;
            } else if (status >= 200 && status < 300) {
                failure = HOST_FAILED_NO_ANSWER;
            } else {
                failure = status > 0 ? status : HOST_FAILED_NO_ANSWER;
            }
        }
        crypto_answer(index, leg, &parsed, failure);
        screen_redraw(HOST_REDRAW_NORMAL);
        return;
    }
    quote_t fresh = { .id = pairs[index].id, .status = status };
    if (status >= 200 && status < 300) {
        if (body_length >= 0) {
            body[body_length] = 0;
        }
        int32_t today = (int32_t)(time_now() / 86400);
        if (body_length < 0 || !history_parse(body, &pairs[index].pair, &fresh.history) ||
            (today > 0 && fresh.history.day > today)) {
            fresh.history = (history_t){ 0 };
            fresh.status = HOST_FAILED_NO_ANSWER;
        }
    }
    const quote_t *previous = find_quote(fresh.id);
    if ((request & 1) && fresh.history.day) {
        /* With no device clock, the provider supplies the end date. A range
         * request can then fill the chart without losing an existing one. */
        if (!previous || previous->history.day < fresh.history.day || previous->history.count <= 1) {
            store_quote(&fresh);
        }
        if (!cooling_down()) {
            request_pair(&pairs[index], fresh.history.day);
        }
    } else {
        store_quote(&fresh);
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}

static void update_header(void)
{
    app_nav_t nav = { .screens = pair_count, .screen = navigation.index };
    app_nav_set_header(&nav, rotating ? app_string(STR_AUTO) : " ", true);
}

static void update_rotation(bool restart)
{
    if (!rotating || pair_count < 2) {
        navigation.next_rotation_ms = 0;
        timer_set(ROTATE_TIMER, 0);
        return;
    }
    int64_t now = time_uptime_ms();
    if (restart || !navigation.next_rotation_ms) {
        navigation.next_rotation_ms = now + app_setting_seconds("rotate", 60) * 1000;
    }
    /* Background deliveries must not restart the whole interval. */
    int64_t remaining = navigation.next_rotation_ms - now;
    timer_set(ROTATE_TIMER, remaining > 0 ? (int32_t)remaining : 1);
}

static void select_pair(int32_t step)
{
    /* Each pair occupies one screen. */
    app_nav_t nav = { .screens = pair_count, .screen = navigation.index };
    if (!nav.screens) {
        return;
    }
    app_nav_step(&nav, step);
    navigation.index = nav.screen;
    update_header();
}

void app_on_load(void)
{
    load_pairs();
    cache_ready = true;
    for (int i = 0; i < 2; i++) {
        int32_t result = app_state_load(cache_keys[i], &cache[i], sizeof cache[i], QUOTES_VERSION);
        if (result != HOST_OK) {
            cache[i] = (quotes_t){ .version = QUOTES_VERSION };
            cache_ready &= result == HOST_ERR_NOT_FOUND;
        }
        for (int j = 0; j < PAIRS_MAX / 2; j++) {
            history_t *h = &cache[i].quotes[j].history;
            if (h->count < 0 || h->count > HISTORY_DAYS || (h->day > 0) != (h->count > 0) || h->day < 0 ||
                h->day > HOST_TIME_MAX / 86400 || h->decimals < 0 || h->decimals > APP_FIXED_DECIMALS_MAX) {
                cache[i].quotes[j] = (quote_t){ 0 };
            }
        }
        dirty[i] = false;
    }
    int32_t result = app_state_load("cooldown", &cooldown, sizeof cooldown, COOLDOWN_VERSION);
    cooldown_ready = result == HOST_OK || result == HOST_ERR_NOT_FOUND;
    if (result != HOST_OK) {
        cooldown = (cooldown_t){ .version = COOLDOWN_VERSION };
    }
    cooldown_dirty = false;
    /* Versions before 0.2.6 kept the rotation preference under a key of its
     * own. It moves into the shared value once; its room goes to the kept leg. */
    int32_t old_rotating = 0;
    int32_t old = kv_get("rotating", 8, &old_rotating, sizeof old_rotating);
    rotating_ready = cooldown_ready && (old >= 0 || old == HOST_ERR_NOT_FOUND || old == HOST_ERR_NO_SPACE);
    if (result != HOST_OK && old == sizeof old_rotating) {
        cooldown.rotating = old_rotating;
    }
    rotating = cooldown.rotating != 0;
    saved_rotating = rotating;
    if (rotating_ready && old != HOST_ERR_NOT_FOUND && app_state_forget("rotating")) {
        cooldown.rotating = rotating;
        cooldown_dirty = true;
        save_cooldown();
    }
    navigation = (navigation_t){ 0 };
    body_request = 0;
}

void app_on_terminate(void)
{
    save_quotes();
    save_rotating();
    save_cooldown();
}

void app_on_updated(void)
{
    app_state_forget("navigation");
    app_state_forget("requests");
    app_state_forget("status");
}

void app_on_focus(void)
{
    if (!app_session_load(&navigation, sizeof navigation)) {
        navigation = (navigation_t){ 0 };
    } else if (rotating == navigation.saved_rotating) {
        rotating = navigation.rotating; /* A refused preference save stays visible and retryable. */
    }
    if (navigation.index < 0 || navigation.index >= pair_count) {
        navigation.index = 0;
    }
    update_header();
    update_rotation(false);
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
    body_request = 0;
    load_pairs();
    if (navigation.index >= pair_count) {
        navigation.index = 0;
    }
    update_header();
    update_rotation(true);
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_button(int32_t event)
{
    if (event == BTN_UP_PRESSED || event == BTN_UP_LONG_PRESSED) {
        select_pair(-1);
    } else if (event == BTN_DOWN_PRESSED || event == BTN_DOWN_LONG_PRESSED) {
        select_pair(1);
    } else if (event == BTN_OK_PRESSED) {
        rotating = !rotating;
        save_rotating();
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
    select_pair(1);
    update_rotation(true);
    screen_redraw(HOST_REDRAW_NORMAL);
}

static void draw_centered(int32_t center, int32_t y, int32_t font, const char *text)
{
    int32_t length = app_text_length(text);
    gfx_draw_text(center - gfx_text_width(font, text, length) / 2, y, font, text, length);
}

static void draw_pair_title(const pair_t *pair)
{
    char       title[sizeof "XXXXXX / YYYYYY"];
    app_text_t text;
    app_text_start(&text, title, sizeof title);
    app_text_add(&text, pair->base);
    app_text_add(&text, " / ");
    app_text_add(&text, pair->quote);
    gfx_draw_text(HOST_UI_MARGIN, HOST_UI_MARGIN, HOST_FONT_TEXT, title, app_text_length(title));
}

void app_on_draw(void)
{
    int32_t                  width = gfx_width(), height = gfx_height();
    const configured_pair_t *selected = pair_count ? &pairs[navigation.index] : NULL;
    if (selected && selected->id) {
        draw_pair_title(&selected->pair);
    }
    const quote_t *quote = selected && selected->id ? find_quote(selected->id) : NULL;
    if (!cache_ready || !cooldown_ready || !rotating_ready || dirty[0] || dirty[1] || cooldown_dirty ||
        rotating != saved_rotating) {
        if (!quote || !quote->history.count) {
            draw_centered(width / 2, height / 2, HOST_FONT_TEXT, app_string(STR_SAVE_FAILED));
            return;
        }
        app_draw_right(width - HOST_UI_MARGIN, HOST_UI_MARGIN, HOST_FONT_SMALL, app_string(STR_SAVE_FAILED));
    }
    if (!selected) {
        ui_draw_reason(HOST_FAILED_NOT_READY);
        return;
    }
    if (!selected->id) {
        draw_centered(width / 2, height / 2, HOST_FONT_TEXT, app_string(STR_INVALID_PAIR));
        return;
    }
    if (!quote || !quote->history.day) {
        int32_t status = quote ? quote->status : 0;
        if ((status >= 200 && status < 300) || status == 404 || status == 422) {
            draw_centered(width / 2, height / 2, HOST_FONT_TEXT, app_string(STR_UNAVAILABLE));
        } else {
            ui_draw_reason(status);
        }
        return;
    }
    const history_t *history = &quote->history;
    char             price[32];
    format_rate(price, sizeof price, history->values[history->count - 1], history->decimals);
    int32_t row = HOST_UI_MARGIN + gfx_font_height(HOST_FONT_TEXT) + 4;
    ui_draw_value(HOST_UI_MARGIN, row, HOST_FONT_MEDIUM, price, app_text_length(price), selected->pair.quote,
                  3);
    int32_t chart_top = row + gfx_font_height(HOST_FONT_MEDIUM) + 8;
    int32_t caption_height = gfx_font_height(HOST_FONT_SMALL);
    if (history->count > 1) {
        host_chart_t plot = { .x = HOST_UI_MARGIN,
                              .y = chart_top,
                              .width = width - 2 * HOST_UI_MARGIN,
                              .height = height - chart_top - caption_height - 8,
                              .kind = HOST_CHART_AREA,
                              .flags = HOST_CHART_RANGE_RIGHT | HOST_CHART_MARK_LAST,
                              .decimals = history->decimals,
                              .count = history->count };
        draw_market_chart(&plot, history->values);
    } else {
        draw_centered(width / 2, chart_top + 30, HOST_FONT_SMALL, app_string(STR_NO_HISTORY));
    }
    draw_centered(width / 2, height - caption_height - 4, HOST_FONT_SMALL,
                  app_string(selected->crypto ? STR_SOURCE_CRYPTO : STR_SOURCE_FIAT));
}
