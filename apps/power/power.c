/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "app_days.h"
#include "app_draw.h"
#include "app_fixed.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "json_pick.h"
#include "pictures.h"
#include "strings.h"

#define MARGIN          HOST_UI_MARGIN
#define SAMPLES_MAX     200 /* Two local days, including a 25-hour day. */
#define HOURS_MAX       25
#define HOUR_SECONDS    3600
#define QUARTER_SECONDS 900
#define HOUR_TIMER      0
#define REFRESH_POLL    0 /* the manifest's refresh poll, hourly */
#define RETRY_MS        5000
#define STATE_VERSION   1
#define BAR_GAP         2
#define HERO_HEIGHT     88
#define HERO_TEXT_GAP   22 /* picture to price */
#define DETAIL_TOP      30
#define DETAIL_LINE     36
/* Four quarters and any averaging span from one through six divide this scale exactly. */
#define PRICE_SCALE     24000
#define PRICE_MAX       100000000 /* Hundredths of EUR/MWh; also bounds arithmetic. */

static const char *const ZONE_LABELS[] = {
    "Germany (DE-LU)", "Austria (AT)",       "Netherlands (NL)",       "Belgium (BE)",
    "France (FR)",     "Denmark West (DK1)", "Sweden Stockholm (SE3)", "Finland (FI)",
};
static const char *const ZONE_CODES[] = { "DE-LU", "AT", "NL", "BE", "FR", "DK1", "SE3", "FI" };

/* Keep the intervals, rather than local hours, so changing the device's zone can regroup them.
 * The two KV records, the choice and their overhead fit the OS 0.2.0 store. */
typedef struct {
    int32_t version, zone, status, count;
    int64_t start;
    int32_t interval;
    int32_t prices[SAMPLES_MAX]; /* EUR/MWh, two decimal places. */
} cache_t;

/* `until`: a server's own delay. Uptime protects it from clock changes; wall time carries it
 * across restarts. `day` and `slot` are not used; they keep the stored layout. When to ask is
 * Perinkpheral OS's: the refresh poll. */
typedef struct {
    int32_t  version, day, slot;
    uint32_t boot;
    int64_t  until, until_uptime;
} pace_t;

typedef struct {
    int64_t start, end;
    int32_t count;
    int64_t prices[HOURS_MAX];
    bool    present[HOURS_MAX];
    int32_t labels[HOURS_MAX];
} day_t;

static cache_t           cache, saved_cache;
static pace_t            pace, saved_pace;
static bool              readable, storage_failed;
static bool              receiving;
static int32_t           response_status;
static json_pick_t       parser;
static char              picked[8192]; /* Application memory, independent of any host picker limit. */
static const char *const PATHS[] = { "unix_seconds[*]", "price[*]" };

_Static_assert(sizeof(cache_t) <= 1024, "Cache fits the OS 0.2.0 KV value limit");

static bool same_bytes(const void *left, const void *right, size_t size)
{
    const uint8_t *a = left, *b = right;
    for (size_t i = 0; i < size; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static int32_t selected_zone(void)
{
    for (int32_t i = 0; i < (int32_t)(sizeof ZONE_LABELS / sizeof *ZONE_LABELS); i++) {
        if (app_setting_is("zone", ZONE_LABELS[i])) {
            return i;
        }
    }
    return -1;
}

static bool save(void)
{
    if (!readable) {
        return false;
    }
    bool good = true;
    if (!same_bytes(&cache, &saved_cache, sizeof cache)) {
        if (app_state_save("prices", &cache, sizeof cache)) {
            saved_cache = cache;
        } else {
            good = false;
        }
    }
    if (!same_bytes(&pace, &saved_pace, sizeof pace)) {
        if (app_state_save("pace", &pace, sizeof pace)) {
            saved_pace = pace;
        } else {
            good = false;
        }
    }
    storage_failed = !good;
    return good;
}

void app_on_load(void)
{
    int32_t prices_result = app_state_load("prices", &cache, sizeof cache, STATE_VERSION);
    int32_t pace_result = app_state_load("pace", &pace, sizeof pace, STATE_VERSION);
    readable = (prices_result == HOST_OK || prices_result == HOST_ERR_NOT_FOUND) &&
               (pace_result == HOST_OK || pace_result == HOST_ERR_NOT_FOUND);
    if (prices_result != HOST_OK || cache.count < 0 || cache.count > SAMPLES_MAX ||
        (cache.count > 0 && cache.interval != QUARTER_SECONDS && cache.interval != HOUR_SECONDS)) {
        cache = (cache_t){ .version = STATE_VERSION, .zone = -1 };
    }
    if (pace_result != HOST_OK) {
        pace = (pace_t){ .version = STATE_VERSION, .day = -1 };
    }
    saved_cache = cache;
    saved_pace = pace;
    storage_failed = !readable;
    receiving = false;
}

void app_on_terminate(void)
{
    save();
}

/* A local day is bounded by consecutive local midnights, not by 86400 seconds.
 * Walking actual time preserves both occurrences of the repeated autumn hour. */
static bool local_day(int32_t offset, day_t *day)
{
    host_local_time_t local;
    *day = (day_t){ 0 };
    if (time_local(&local) != HOST_OK) {
        return false;
    }
    local.day += offset;
    local.hour = 0;
    local.minute = 0;
    local.second = 0;
    if (time_from_local(&local, &day->start) != HOST_OK) {
        return false;
    }
    local.day++;
    if (time_from_local(&local, &day->end) != HOST_OK) {
        return false;
    }
    day->count = (int32_t)((day->end - day->start + HOUR_SECONDS - 1) / HOUR_SECONDS);
    if (day->count < 1 || day->count > HOURS_MAX) {
        return false;
    }
    for (int32_t hour = 0; hour < day->count; hour++) {
        host_local_time_t at;
        if (time_local_at(day->start + (int64_t)hour * HOUR_SECONDS, &at) != HOST_OK) {
            return false;
        }
        day->labels[hour] = at.hour;
    }
    return true;
}

/* Average complete hours only. A truncated quarter-hour array must never look like a full hour. */
static bool hourly_price(const cache_t *source, int64_t start, int64_t *price)
{
    if (source->count == 0 || source->interval <= 0 || start < source->start ||
        (start - source->start) % source->interval != 0) {
        return false;
    }
    int64_t first = (start - source->start) / source->interval;
    int32_t count = HOUR_SECONDS / source->interval;
    if (count == 0 || first + count > source->count) {
        return false;
    }
    int64_t sum = 0;
    for (int32_t i = 0; i < count; i++) {
        sum += source->prices[first + i];
    }
    *price = sum * (PRICE_SCALE / 100 / count);
    return true;
}

static void day_prices(const cache_t *source, day_t *day)
{
    for (int32_t i = 0; i < day->count; i++) {
        day->present[i] = hourly_price(source, day->start + (int64_t)i * HOUR_SECONDS, &day->prices[i]);
    }
}

static bool average_price(int64_t start, int32_t hours, int64_t *price)
{
    int64_t sum = 0;
    int32_t count = 0;
    int64_t value;
    while (count < hours && hourly_price(&cache, start + (int64_t)count * HOUR_SECONDS, &value)) {
        sum += value;
        count++;
    }
    if (count == 0) {
        return false;
    }
    *price = sum / count;
    return true;
}

static void date_text(app_text_t *text, int32_t day)
{
    int32_t year, month, date;
    app_date_from_days(day, &year, &month, &date);
    app_text_add_padded(text, year, 4);
    app_text_add(text, "-");
    app_text_add_padded(text, month, 2);
    app_text_add(text, "-");
    app_text_add_padded(text, date, 2);
}

/* A request for the selected zone failed: what is kept of another zone is not shown for it. */
static void failed(int32_t status)
{
    if (cache.zone != selected_zone()) {
        cache = (cache_t){ .version = STATE_VERSION, .zone = selected_zone() };
    }
    cache.status = status;
}

static bool cooled_down(void)
{
    return pace.boot == time_boot_id() ? time_uptime_ms() >= pace.until_uptime : time_now() >= pace.until;
}

static void request_prices(void)
{
    host_local_time_t local;
    day_t             today, tomorrow;
    int32_t           zone = selected_zone();
    if (!readable || zone < 0 || time_local(&local) != HOST_OK || !local_day(0, &today) ||
        !local_day(1, &tomorrow) || !cooled_down()) {
        return;
    }
    int32_t day = app_days_from_date(local.year, local.month, local.day);
    int64_t current = today.start + (time_now() - today.start) / HOUR_SECONDS * HOUR_SECONDS;
    int64_t unused;
    bool    has_today = cache.zone == zone && hourly_price(&cache, current, &unused) &&
                        hourly_price(&cache, today.end - HOUR_SECONDS, &unused);
    bool    has_tomorrow = cache.zone == zone && hourly_price(&cache, tomorrow.start, &unused) &&
                           hourly_price(&cache, tomorrow.end - HOUR_SECONDS, &unused);
    /* The poll is hourly; only missing prices are fetched. Tomorrow is published at about 13:00
     * CET and asked for from then until it arrives: one request on a normal day. */
    int32_t cet_hour = (int32_t)((time_now() + HOUR_SECONDS) % 86400) / HOUR_SECONDS;
    if (has_today && (has_tomorrow || cet_hour < 13)) {
        return;
    }
    char       url[160];
    app_text_t text;
    app_text_start(&text, url, sizeof url);
    app_text_add(&text, "https://api.energy-charts.info/price?bzn=");
    app_text_add(&text, ZONE_CODES[zone]);
    app_text_add(&text, "&start=");
    date_text(&text, day);
    app_text_add(&text, "&end=");
    date_text(&text, day + 1);
    if (http_send(HOST_REQUEST_FIRST + zone, HOST_HTTP_GET, url, app_text_length(url), "", 0, NULL, 0) !=
        HOST_OK) {
        failed(HOST_FAILED_NO_MEMORY);
        save();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

/* The picture changes with the hour while it is on the screen. */
static void schedule(void)
{
    host_local_time_t local;
    int32_t           seconds = HOUR_SECONDS;
    if (time_local(&local) == HOST_OK) {
        seconds -= local.minute * 60 + local.second;
    }
    timer_set(HOUR_TIMER, time_now() == 0 ? RETRY_MS : seconds * 1000);
}

void app_on_focus(void)
{
    schedule();
}

void app_on_settings(void)
{
    receiving = false;
    /* Another zone: its prices are not known yet. Perinkpheral OS asks the refresh poll at once. */
    if (cache.zone != selected_zone()) {
        cache = (cache_t){ .version = STATE_VERSION, .zone = selected_zone() };
        save();
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_timer(int32_t id)
{
    if (id == HOUR_TIMER) {
        schedule();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

void app_on_intent(int32_t intent)
{
    if (intent == HOST_INTENT_TIME_CHANGED) {
        schedule();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

static bool parsed_prices(cache_t *result)
{
    int32_t count = json_pick_count(&parser, 0);
    if (json_pick_is_cut(&parser) || count < 1 || count > SAMPLES_MAX ||
        count != json_pick_count(&parser, 1)) {
        return false;
    }
    *result = (cache_t){ .version = STATE_VERSION,
                         .zone = selected_zone(),
                         .status = 200,
                         .count = count,
                         .interval = QUARTER_SECONDS };
    int64_t previous = 0;
    for (int32_t i = 0; i < count; i++) {
        int64_t at;
        if (!app_fixed_parse(json_pick_element(&parser, 0, i), 0, &at) || at < HOST_TIME_MIN ||
            at > HOST_TIME_MAX) {
            return false;
        }
        if (i == 0) {
            result->start = at;
        } else if (i == 1) {
            int64_t interval = at - previous;
            if (interval != QUARTER_SECONDS && interval != HOUR_SECONDS) {
                return false;
            }
            result->interval = (int32_t)interval;
        } else if (at - previous != result->interval) {
            return false;
        }
        previous = at;
    }
    for (int32_t i = 0; i < count; i++) {
        int64_t price;
        if (!app_fixed_parse(json_pick_element(&parser, 1, i), 2, &price) || price < -PRICE_MAX ||
            price > PRICE_MAX) {
            return false;
        }
        result->prices[i] = (int32_t)price;
    }
    return true;
}

void app_on_data(int32_t request, const uint8_t *data, int32_t length, int32_t flags, int32_t http_status)
{
    if (request == REFRESH_POLL) {
        request_prices();
        return;
    }
    if (request != HOST_REQUEST_FIRST + selected_zone()) {
        return;
    }
    if (flags & HOST_DATA_FAILED) {
        receiving = false;
        failed(http_status);
        save();
        screen_redraw(HOST_REDRAW_NORMAL);
        return;
    }
    if (flags & HOST_DATA_FIRST) {
        receiving = true;
        response_status = http_status;
        json_pick_init(&parser, PATHS, 2);
        json_pick_lists(&parser, picked, sizeof picked);
        host_answer_info_t info = { 0 };
        answer_info(&info, sizeof info);
        /* The server's own delay, or a minute for a 429 without one, as Perinkpheral OS keeps for
         * polls. */
        int32_t delay = info.retry_after > 0 ? info.retry_after : 60;
        if (info.retry_after > 0 || http_status == 429) {
            pace.boot = time_boot_id();
            pace.until = time_now() + delay;
            pace.until_uptime = time_uptime_ms() + (int64_t)delay * 1000;
            save();
        }
    }
    if (!receiving) {
        return;
    }
    json_pick_feed(&parser, (const char *)data, (size_t)length);
    if (flags & HOST_DATA_LAST) {
        receiving = false;
        cache_t result;
        if (response_status >= 200 && response_status < 300) {
            if (json_pick_finish(&parser) && parsed_prices(&result)) {
                cache = result;
            } else {
                failed(HOST_FAILED_NO_ANSWER);
            }
        } else {
            failed(response_status);
        }
        save();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

static void euro_text(char *buffer, int32_t size, int64_t price)
{
    app_text_t text;
    app_text_start(&text, buffer, size);
    int64_t cents = app_fixed_ratio(price, PRICE_SCALE * 10, 0);
    if (price < 0 && cents == 0) {
        app_text_add(&text, "-");
    }
    app_text_add_fixed(&text, cents, 2, 0);
}

/* Geometry from the owner's accepted prototype, variant 1. */
static void draw_bars(int32_t x, int32_t y, int32_t width, int32_t height, const day_t *day, int32_t now)
{
    int64_t high = 1;
    int32_t highest = -1;
    for (int32_t i = 0; i < day->count; i++) {
        if (day->present[i] && (highest < 0 || day->prices[i] > day->prices[highest])) {
            highest = i;
        }
        if (day->present[i] && day->prices[i] > high) {
            high = day->prices[i];
        }
    }
    int32_t caption = gfx_font_height(HOST_FONT_SMALL);
    int32_t step = width / day->count;
    int32_t left = x + (width - step * day->count + BAR_GAP) / 2;
    int32_t label_height = gfx_font_cap_height(HOST_FONT_SMALL) + 6;
    int32_t plot_top = y + label_height;
    int32_t plot_height = height - label_height - caption - 4;
    int32_t zero = plot_top + plot_height;
    for (int32_t i = 0; i < day->count; i++) {
        int64_t value = day->present[i] && day->prices[i] > 0 ? day->prices[i] : 0;
        int32_t bar_x = left + i * step;
        int32_t bar_height = (int32_t)((int64_t)value * plot_height / high);
        /* Preserve the prototype's positive bars; a nonpositive price is exactly one pixel. */
        int32_t top = value > 0 ? zero - (bar_height > 0 ? bar_height : 1) : zero;
        gfx_draw_rect(bar_x, top, step - BAR_GAP, value > 0 ? zero - top + 1 : 1,
                      i == now ? HOST_RECT_FILLED : HOST_RECT_OUTLINE);
        if (i == highest) {
            char label[24];
            euro_text(label, sizeof label, day->prices[highest]);
            int32_t center = bar_x + (step - BAR_GAP) / 2;
            int32_t half_width = app_text_width(HOST_FONT_SMALL, label) / 2;
            if (center < x + half_width) {
                center = x + half_width;
            } else if (center > x + width - half_width) {
                center = x + width - half_width;
            }
            app_draw_centered(center, top - 6 - gfx_font_ascent(HOST_FONT_SMALL), HOST_FONT_SMALL, label);
        }
    }
    int32_t right = left + step * day->count - BAR_GAP;
    for (int32_t boundary = 0; boundary <= day->count; boundary++) {
        int32_t hour = boundary == day->count ? 24 : day->labels[boundary];
        if (hour % 6 != 0) {
            continue;
        }
        char       text[8];
        app_text_t t;
        app_text_start(&t, text, sizeof text);
        app_text_add_padded(&t, hour, 2);
        app_text_add(&t, ":00");
        int32_t label_top = y + height - caption;
        if (boundary == 0) {
            app_draw_text(left, label_top, HOST_FONT_SMALL, text);
        } else if (boundary == day->count) {
            app_draw_right(right, label_top, HOST_FONT_SMALL, text);
        } else {
            app_draw_centered(left + boundary * step - BAR_GAP / 2, label_top, HOST_FONT_SMALL, text);
        }
    }
}

static void draw_error(int32_t string)
{
    host_notice_t notice = { .icon = HOST_ICON_WARNING };
    app_text_copy(notice.first, sizeof notice.first, app_string(string));
    ui_draw_notice(&notice);
}

void app_on_draw(void)
{
    if (storage_failed) {
        draw_error(STR_STORAGE_ERROR);
        return;
    }
    day_t today;
    if (selected_zone() < 0) {
        ui_draw_reason(HOST_FAILED_NOT_READY); /* no zone: "Not set up" */
        return;
    }
    if (!local_day(0, &today)) {
        ui_draw_reason(0); /* the clock is not known yet */
        return;
    }
    int32_t current = (int32_t)((time_now() - today.start) / HOUR_SECONDS);
    day_prices(&cache, &today);
    if (cache.zone != selected_zone() || current < 0 || current >= today.count || !today.present[current]) {
        /* Nothing asked yet for this zone: loading. An answer without this hour: no answer. */
        ui_draw_reason(cache.zone != selected_zone()               ? 0
                       : cache.status >= 200 && cache.status < 300 ? HOST_FAILED_NO_ANSWER
                                                                   : cache.status);
        return;
    }
    int32_t width = gfx_width(), height = gfx_height();
    char    price[24];
    euro_text(price, sizeof price, today.prices[current]);
    static const char        EURO[] = "\xE2\x82\xAC";
    static const char *const spans[] = { "3h", "6h" };
    for (int32_t i = 0; i < 2; i++) {
        int64_t average;
        if (average_price(today.start + (int64_t)current * HOUR_SECONDS, (i + 1) * 3, &average)) {
            char value[24];
            euro_text(value, sizeof value, average);
            int32_t value_width = ui_value_width(HOST_FONT_TEXT, value, app_text_length(value), spans[i], 2);
            ui_draw_value(width - MARGIN - value_width, DETAIL_TOP + i * DETAIL_LINE, HOST_FONT_TEXT, value,
                          app_text_length(value), spans[i], 2);
        }
    }
    /* The picture, 44 cells of 2 px, then the price one size down from the display size. */
    gfx_draw_picture(MARGIN, MARGIN, PICTURE_BILL, HERO_HEIGHT / 44);
    int32_t price_left = MARGIN + HERO_HEIGHT + HERO_TEXT_GAP;
    int32_t font = HOST_FONT_LARGE | HOST_FONT_TABULAR;
    int32_t cap = gfx_font_cap_height(font);
    int32_t cap_top = MARGIN + (HERO_HEIGHT - cap) / 2;
    int32_t text_top = cap_top - (gfx_font_ascent(font) - cap);
    int32_t price_width = gfx_draw_text(price_left, text_top, font, price, app_text_length(price));
    int32_t baseline = text_top + gfx_font_ascent(font);
    app_draw_text(price_left + price_width + 2, baseline - gfx_font_ascent(HOST_FONT_TEXT), HOST_FONT_TEXT,
                  EURO);
    int32_t top = MARGIN + HERO_HEIGHT + MARGIN;
    draw_bars(MARGIN, top, width - 2 * MARGIN, height - top - 4, &today, current);
}
