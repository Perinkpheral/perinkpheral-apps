/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "app_days.h"
#include "app_draw.h"
#include "app_fixed.h"
#include "app_state.h"
#include "app_text.h"
#include "calendar_data.h"
#include "host_api.h"
#include "pictures.h"
#include "strings.h"

#define MARGIN           HOST_UI_MARGIN
#define DAYS             7
#define STATE_VERSION    1
#define CACHE_VERSION    4
#define GITHUB_FIRST_DAY app_days_from_date(2008, 1, 1)
#define REFRESH_POLL     0 /* the manifest's refresh poll */
#define MIDNIGHT_TIMER   0

/* The complete year exceeds one KV value. The checksum rejects a torn file write. */
typedef struct {
    uint32_t                token;
    contribution_calendar_t calendar;
    int32_t                 snapshot_day, history_days, history_incomplete;
} snapshot_t;
typedef struct {
    int32_t                 version;
    uint32_t                token;
    contribution_calendar_t calendar;
    int32_t                 history_days, history_from, history_to, history_incomplete;
    int32_t                 history_pending, snapshot_day;
    snapshot_t              replacement;
    uint32_t                checksum;
} cache_t;
typedef struct {
    int32_t  version, status, tag;
    uint32_t token, boot;
    int64_t  attempted_at, attempted_uptime, retry_at, retry_uptime;
} pace_t;

_Static_assert(sizeof(cache_t) == 3388, "Cache file layout stays fixed");
_Static_assert(sizeof(pace_t) == 56, "Pace record layout stays fixed");

static cache_t           cache, saved_cache;
static pace_t            pace, saved_pace;
static calendar_picker_t picker;
static bool              readable, storage_failed, receiving, response_limited;
static int32_t           response_status;
static int64_t           asked_at; /* the clock when the request was made, should it be lost meanwhile */
static const char        CACHE_FILE[] = "calendar.bin";

static bool same_bytes(const void *left, const void *right, size_t length)
{
    const uint8_t *a = left, *b = right;
    for (size_t i = 0; i < length; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}
static uint32_t fingerprint(const void *bytes, size_t length)
{
    const uint8_t *data = bytes;
    uint32_t       hash = 2166136261u;
    for (size_t i = 0; i < length; i++) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}
static int32_t token_read(uint32_t *hash)
{
    char    token[256];
    int32_t length = kv_get("token", 5, token, sizeof token - 1);
    *hash = 0;
    if (length < 0 && length != HOST_ERR_NOT_FOUND) {
        return length;
    }
    if (length > 0) {
        *hash = fingerprint(token, (size_t)length);
    }
    return HOST_OK;
}
static bool save(void)
{
    if (!readable) {
        return false;
    }
    bool good = true;
    cache.checksum = fingerprint(&cache, offsetof(cache_t, checksum));
    if (!same_bytes(&cache, &saved_cache, sizeof cache)) {
        if (file_write(CACHE_FILE, sizeof CACHE_FILE - 1, 0, &cache, sizeof cache) == HOST_OK) {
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
static bool valid_history(int32_t first_day, int32_t days, int32_t incomplete)
{
    return days >= 0 && (days == 0 || days <= (int64_t)first_day - GITHUB_FIRST_DAY) &&
           (incomplete == 0 || incomplete == 1);
}
static void restore(void)
{
    int32_t size = file_size(CACHE_FILE, sizeof CACHE_FILE - 1);
    int32_t result = size >= 0 ? file_read(CACHE_FILE, sizeof CACHE_FILE - 1, 0, &cache, sizeof cache) : size;
    readable = result >= 0 || result == HOST_ERR_NOT_FOUND;
    if (size != (int32_t)sizeof cache || result != (int32_t)sizeof cache || cache.version != CACHE_VERSION ||
        cache.calendar.count < 0 || cache.calendar.count > CALENDAR_DAYS ||
        !valid_history(cache.calendar.first_day, cache.history_days, cache.history_incomplete) ||
        cache.replacement.calendar.count < 0 || cache.replacement.calendar.count > CALENDAR_DAYS ||
        !valid_history(cache.replacement.calendar.first_day, cache.replacement.history_days,
                       cache.replacement.history_incomplete) ||
        cache.checksum != fingerprint(&cache, offsetof(cache_t, checksum))) {
        /* Overwriting does not truncate. Remove only a confirmed invalid file;
         * failed reads must leave it intact, and failed removals must be retried. */
        if (size >= 0 && result >= 0) {
            readable = file_write(CACHE_FILE, sizeof CACHE_FILE - 1, 0, NULL, 0) == HOST_OK;
        }
        cache = (cache_t){ .version = CACHE_VERSION };
    }
    result = app_state_load("pace", &pace, sizeof pace, STATE_VERSION);
    readable = readable && (result == HOST_OK || result == HOST_ERR_NOT_FOUND);
    if (result != HOST_OK) {
        pace = (pace_t){ .version = STATE_VERSION, .tag = HOST_REQUEST_FIRST };
    }
    cache.checksum = fingerprint(&cache, offsetof(cache_t, checksum));
    saved_cache = cache;
    saved_pace = pace;
    storage_failed = !readable;
}
void app_on_load(void)
{
    restore();
    receiving = false;
}
void app_on_terminate(void)
{
    save();
}

/* A server's own delay (Retry-After, an exhausted rate limit) is the application's to keep for
 * its requests. Uptime holds within a boot; the stored wall clock restores it after a restart. */
static bool cooling_down(void)
{
    if (pace.boot == time_boot_id()) {
        return pace.retry_uptime > time_uptime_ms();
    }
    return time_now() != 0 && pace.retry_at > time_now();
}
static void schedule_midnight(void)
{
    int64_t now = time_now();
    if (!now) {
        timer_set(MIDNIGHT_TIMER, 5000);
        return;
    }
    timer_set(MIDNIGHT_TIMER, (int32_t)((86400 - now % 86400) * 1000));
}
static int32_t utc_today(void)
{
    return (int32_t)(time_now() / 86400);
}
/* Extra years are reduced to a count; only the latest year's grid is retained. */
static bool streak_reaches_start(const contribution_calendar_t *calendar, int32_t today)
{
    int32_t streak = calendar_streak(calendar, today);
    int32_t end = today - (calendar_today(calendar, today) == 0);
    return streak > 0 && end - streak + 1 == calendar->first_day;
}
static int32_t current_streak(int32_t today)
{
    return calendar_streak(&cache.calendar, today) +
           (streak_reaches_start(&cache.calendar, today) ? cache.history_days : 0);
}
/* Reuse only history connected to the new calendar. Fresh history can revise it. */
static void publish_replacement(void)
{
    int32_t history_days = cache.replacement.history_days;
    int32_t history_incomplete = cache.replacement.history_incomplete;
    if (history_incomplete && cache.token == cache.replacement.token && cache.calendar.count) {
        int32_t boundary = cache.replacement.calendar.first_day;
        int32_t known_start = cache.calendar.first_day - cache.history_days;
        int32_t known_days = 0, known_incomplete = true;
        bool    older_unknown = cache.history_incomplete ||
                                !streak_reaches_start(&cache.calendar, cache.snapshot_day);
        if (boundary >= known_start && boundary <= cache.calendar.first_day) {
            known_days = boundary - known_start;
            known_incomplete = older_unknown;
        } else if (boundary > cache.calendar.first_day &&
                   boundary <= cache.calendar.first_day + cache.calendar.count) {
            int32_t day = boundary - 1;
            while (day >= cache.calendar.first_day && calendar_today(&cache.calendar, day) > 0) {
                known_days++;
                day--;
            }
            known_incomplete = false;
            if (day < cache.calendar.first_day) {
                known_days += cache.history_days;
                known_incomplete = older_unknown;
            }
        }
        /* An unfinished fetch cannot discard a longer known tail or its known gap.
         * A fresh gap, or a positive run past the old gap, supersedes that knowledge. */
        if (known_days >= history_days) {
            history_days = known_days;
            history_incomplete = known_incomplete;
        }
    }
    /* A published token marks a successful calendar, including an empty weeks array. */
    cache.token = cache.replacement.token;
    cache.calendar = cache.replacement.calendar;
    cache.snapshot_day = cache.replacement.snapshot_day;
    cache.history_days = history_days;
    cache.history_incomplete = history_incomplete;
}
/* The year's calendar is asked under the kept tag and older history under the one after it, so
 * an answer cannot be taken for the other kind. Both change with the token only: a request
 * writes nothing to the store. */
#define HISTORY_TAG (pace.tag + 1)
static int32_t next_generation(void)
{
    return pace.tag < HOST_REQUEST_LAST - 3 ? pace.tag + 2 : HOST_REQUEST_FIRST;
}
static void send_query(int32_t tag, const char *body, int32_t length)
{
    static const char url[] = "https://api.github.com/graphql";
    static const char headers[] =
        "Authorization: bearer {{token}}\nUser-Agent: perinkpheral\nContent-Type: application/json";
    int32_t result = http_send(tag, HOST_HTTP_POST, url, sizeof url - 1, headers, sizeof headers - 1, body,
                               length);
    if (result != HOST_OK) {
        cache.history_pending = false;
        pace.status = result == HOST_ERR_NO_SPACE ? HOST_FAILED_NO_MEMORY : HOST_FAILED_NO_ANSWER;
        save();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}
static void query_date(app_text_t *text, int32_t days)
{
    int32_t year, month, day;
    app_date_from_days(days, &year, &month, &day);
    app_text_add_fixed(text, year, 0, 0);
    app_text_add(text, month < 10 ? "-0" : "-");
    app_text_add_fixed(text, month, 0, 0);
    app_text_add(text, day < 10 ? "-0" : "-");
    app_text_add_fixed(text, day, 0, 0);
}
static bool needs_history(void)
{
    int32_t boundary = cache.replacement.calendar.first_day - cache.replacement.history_days;
    return cache.replacement.history_incomplete && boundary > GITHUB_FIRST_DAY;
}
static void continue_history(void)
{
    if (!needs_history() || cooling_down()) {
        return;
    }
    int32_t boundary = cache.replacement.calendar.first_day - cache.replacement.history_days;
    int32_t year, month, day;
    app_date_from_days(boundary, &year, &month, &day);
    /* Clamp a leap-day anniversary to February 28 in the preceding year. */
    if (month == 2 && day == 29) {
        day = 28;
    }
    cache.history_from = app_days_from_date(year - 1, month, day);
    if (cache.history_from < GITHUB_FIRST_DAY) {
        cache.history_from = GITHUB_FIRST_DAY;
    }
    cache.history_to = boundary; /* Exclusive; no overlap with the newer calendar. */
    cache.history_pending = true;
    char       body[384];
    app_text_t text;
    app_text_start(&text, body, sizeof body);
    app_text_add(&text, "{\"query\":\"query{viewer{login contributionsCollection(from:\\\"");
    query_date(&text, cache.history_from);
    app_text_add(&text, "T00:00:00Z\\\",to:\\\"");
    query_date(&text, cache.history_to - 1);
    app_text_add(&text, "T23:59:59Z\\\"){contributionCalendar{totalContributions "
                        "weeks{contributionDays{date contributionCount contributionLevel}}}}}}\"}");
    send_query(HISTORY_TAG, body, app_text_length(body));
}
/* The refresh poll is due: Perinkpheral OS decides when - at the chosen pace, at once after the
 * settings are saved, when the network returns and after a failure. Nothing here holds a request
 * back but a server's own delay. */
static void refresh(void)
{
    if (!readable) {
        restore();
        if (readable) {
            screen_redraw(HOST_REDRAW_NORMAL);
        }
    }
    uint32_t token;
    if (token_read(&token) != HOST_OK || !readable || !token || !time_now() || cooling_down()) {
        return;
    }
    receiving = false;
    cache.history_from = cache.history_to = cache.history_pending = 0;
    if (pace.token != token) {
        pace.status = 0;
    }
    pace.token = token;
    pace.retry_at = pace.retry_uptime = 0;
    asked_at = time_now();
    /* Whose answer it will be must survive an unload; nothing is written for a token already kept. */
    if (!save()) {
        screen_redraw(HOST_REDRAW_NORMAL);
        return;
    }
    char       body[384];
    app_text_t text;
    app_text_start(&text, body, sizeof body);
    app_text_add(&text, "{\"query\":\"query{viewer{login contributionsCollection(from:\\\"");
    /* Include 365 UTC dates through now. Starting 364 days ago keeps
     * the bound inside one year, without cutting the oldest day's morning. */
    query_date(&text, utc_today() - 364);
    app_text_add(&text, "T00:00:00Z\\\"){contributionCalendar{totalContributions "
                        "weeks{contributionDays{date contributionCount contributionLevel}}}}}}\"}");
    send_query(pace.tag, body, app_text_length(body));
}
void app_on_focus(void)
{
    schedule_midnight();
}
void app_on_settings(void)
{
    receiving = false;
    /* Another token: the old request's answer is not this one's, and nothing is known yet. The
     * refresh poll is asked by Perinkpheral OS at once. */
    uint32_t token;
    if (token_read(&token) == HOST_OK && pace.token != token) {
        pace.tag = next_generation();
        pace.token = token;
        pace.status = 0;
        pace.retry_at = pace.retry_uptime = 0;
        save();
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}
void app_on_timer(int32_t id)
{
    if (id == MIDNIGHT_TIMER) {
        schedule_midnight();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}
void app_on_intent(int32_t intent)
{
    if (intent == HOST_INTENT_TIME_CHANGED) {
        schedule_midnight();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}
void app_on_button(int32_t event)
{
    if (event == BTN_OK_PRESSED) {
        poll_run(REFRESH_POLL);
    }
}

static void response_cooldown(void)
{
    host_answer_info_t info = { 0 };
    answer_info(&info, sizeof info);
    int64_t           delay = info.retry_after;
    char              value[32];
    static const char remaining[] = "x-ratelimit-remaining", reset[] = "x-ratelimit-reset";
    int32_t           length = answer_header(remaining, sizeof remaining - 1, 0, value, sizeof value - 1);
    response_limited = length == 1 && value[0] == '0';
    if (response_limited) {
        length = answer_header(reset, sizeof reset - 1, 0, value, sizeof value - 1);
        int64_t at = 0;
        if (length > 0) {
            bool valid = true;
            for (int32_t i = 0; i < length; i++) {
                if (value[i] < '0' || value[i] > '9' || at > HOST_TIME_MAX / 10) {
                    valid = false;
                    break;
                }
                at = at * 10 + value[i] - '0';
            }
            if (valid && at <= HOST_TIME_MAX && at - time_now() > delay) {
                delay = at - time_now();
            }
        }
    }
    if (delay > 0) {
        pace.boot = time_boot_id();
        pace.retry_at = time_now() + delay;
        pace.retry_uptime = time_uptime_ms() + delay * 1000;
        save();
    }
}
void app_on_data(int32_t request, const uint8_t *bytes, int32_t length, int32_t flags, int32_t http_status)
{
    if (request == REFRESH_POLL) {
        refresh();
        return;
    }
    uint32_t token;
    if (token_read(&token) != HOST_OK) {
        return;
    }
    bool is_history = request == HISTORY_TAG;
    if ((request != pace.tag && !is_history) || pace.token != token ||
        is_history != (cache.history_to != 0) || (is_history && !cache.history_pending)) {
        return;
    }
    if (flags & HOST_DATA_FAILED) {
        receiving = false;
        pace.status = http_status;
    } else {
        if (flags & HOST_DATA_FIRST) {
            calendar_picker_start(&picker);
            response_status = http_status;
            receiving = true;
            response_cooldown();
        }
        if (!receiving) {
            return;
        }
        calendar_picker_feed(&picker, bytes, length);
        if (!(flags & HOST_DATA_LAST)) {
            return;
        }
        receiving = false;
        if (response_status >= 200 && response_status < 300 && calendar_picker_finish(&picker)) {
            if (cache.history_to) {
                if (picker.calendar.count &&
                    (picker.calendar.first_day < cache.history_from ||
                     picker.calendar.first_day + picker.calendar.count > cache.history_to)) {
                    cache.history_pending = false;
                    pace.status = HOST_FAILED_NO_ANSWER;
                    save();
                    screen_redraw(HOST_REDRAW_NORMAL);
                    return;
                }
                int32_t day = cache.history_to - 1;
                while (day >= cache.history_from && calendar_today(&picker.calendar, day) > 0) {
                    cache.replacement.history_days++;
                    day--;
                }
                cache.replacement.history_incomplete = day < cache.history_from &&
                                                       cache.history_from > GITHUB_FIRST_DAY;
            } else {
                int32_t today = (int32_t)((time_now() ? time_now() : asked_at) / 86400);
                cache.replacement = (snapshot_t){
                    .token = pace.token,
                    .calendar = picker.calendar,
                    .snapshot_day = today,
                    .history_incomplete = streak_reaches_start(&picker.calendar, today) &&
                                          picker.calendar.first_day > GITHUB_FIRST_DAY
                };
            }
            cache.history_pending = false;
            pace.status = 200;
            publish_replacement();
            if (save()) {
                continue_history();
            }
        } else {
            pace.status = response_limited || picker.rate_limited           ? 429
                          : response_status >= 200 && response_status < 300 ? HOST_FAILED_NO_ANSWER
                                                                            : response_status;
        }
    }
    if (flags & HOST_DATA_FAILED || pace.status != 200) {
        cache.history_pending = false;
    }
    save();
    screen_redraw(HOST_REDRAW_NORMAL);
}
static void number_text(char *buffer, int32_t size, int64_t value, int32_t digits)
{
    app_text_t text;
    app_text_start(&text, buffer, size);
    if (digits == 2 && value < 10) {
        app_text_add(&text, "0");
    }
    app_text_add_fixed(&text, value, 0, 0);
}
static void draw_day(int32_t x, int32_t y, int32_t size, int32_t value)
{
    switch (value) {
    case 0:
        gfx_draw_rect(x + size / 2 - 1, y + size / 2 - 1, 2, 2, HOST_RECT_FILLED);
        break;
    case 1:
        gfx_draw_rect(x, y, size, size, HOST_RECT_OUTLINE);
        break;
    case 2:
        gfx_draw_rect(x, y, size, size, HOST_RECT_OUTLINE);
        gfx_draw_rect(x + size / 2 - 1, y + size / 2 - 1, 2, 2, HOST_RECT_FILLED);
        break;
    case 3:
        gfx_draw_rect(x, y, size, size, HOST_RECT_OUTLINE);
        gfx_draw_rect(x + 2, y + 2, size - 4, size - 4, HOST_RECT_FILLED);
        break;
    default:
        gfx_draw_rect(x, y, size, size, HOST_RECT_FILLED);
        break;
    }
}

/* The grid: `weeks` columns of seven days ending with this week (columns start on Sunday), centred
 * on the screen, and three month names under it. */
static void draw_grid(int32_t today, int32_t weeks, int32_t top, int32_t pitch, int32_t size)
{
    int32_t first_week = today - (today + 4) % DAYS - DAYS * (weeks - 1);
    int32_t width = gfx_width();
    int32_t grid_width = weeks * pitch - (pitch - size);
    int32_t left = (width - grid_width) / 2;
    for (int32_t w = 0; w < weeks; w++) {
        for (int32_t d = 0; d < DAYS; d++) {
            int32_t day = first_week + w * DAYS + d;
            if (day > today) {
                continue; /* the days to come */
            }
            draw_day(left + w * pitch, top + d * pitch, size,
                     calendar_level(&cache.calendar, day - cache.calendar.first_day));
        }
    }
    int32_t first_day = first_week;
    /* Three names, like the electricity price's hours: the first column's month left-aligned
     * under it, the middle column's centred, the last column's right-aligned. */
    int32_t       label_top = top + DAYS * pitch + 6;
    const int32_t columns[] = { 0, weeks / 2, weeks - 1 };
    for (int32_t i = 0; i < 3; i++) {
        int32_t year, month, day;
        app_date_from_days(first_day + 7 * columns[i], &year, &month, &day);
        /* The month's own short name (nominative), not the date formatter's form of it. */
        static const int32_t names[] = { STR_MONTH_1, STR_MONTH_2,  STR_MONTH_3,  STR_MONTH_4,
                                         STR_MONTH_5, STR_MONTH_6,  STR_MONTH_7,  STR_MONTH_8,
                                         STR_MONTH_9, STR_MONTH_10, STR_MONTH_11, STR_MONTH_12 };
        (void)year;
        (void)day;
        const char *name = app_string(names[month - 1]);
        int32_t     x = left + columns[i] * pitch;
        if (i == 0) {
            app_draw_text(x, label_top, HOST_FONT_SMALL, name);
        } else if (i == 1) {
            app_draw_centered(x + size / 2, label_top, HOST_FONT_SMALL, name);
        } else {
            app_draw_right(x + size, label_top, HOST_FONT_SMALL, name);
        }
    }
}

/* The hero and details of the Home Assistant application's weather screen. */
#define HERO_PICTURE   88
#define HERO_LEFT      (MARGIN + 6)
#define HERO_TEXT_GAP  22
#define DETAIL_TOP     26
#define DETAIL_LINE    36
#define DETAIL_PICTURE 22
#define DETAIL_GAP     10
#define RULE_TOP       (MARGIN + HERO_PICTURE + MARGIN)

static int32_t detail_width(const char *value, const char *unit)
{
    return DETAIL_PICTURE + DETAIL_GAP +
           ui_value_width(HOST_FONT_TEXT, value, app_text_length(value), unit, app_text_length(unit));
}

/* A detail: its icon centred on the middle of the value's capitals, then the value with its
 * small unit. The calendar is drawn here in 2 px lines: a frame, its header line and two rings;
 * other icons are 22 px pictures with their ink centred the same way. */
static void draw_detail(int32_t left, int32_t number, const uint8_t *picture, const char *value,
                        const char *unit)
{
    int32_t top = DETAIL_TOP + number * DETAIL_LINE;
    int32_t cap = gfx_font_cap_height(HOST_FONT_TEXT);
    int32_t middle = top + gfx_font_ascent(HOST_FONT_TEXT) - cap / 2;
    if (picture == NULL) {
        int32_t height = 18, y = middle - height / 2;
        gfx_draw_rect(left + 2, y + 2, 18, height - 2, HOST_RECT_OUTLINE);
        gfx_draw_rect(left + 3, y + 3, 16, height - 4, HOST_RECT_OUTLINE);
        gfx_draw_rect(left + 2, y + 7, 18, 2, HOST_RECT_FILLED);
        gfx_draw_rect(left + 6, y, 2, 5, HOST_RECT_FILLED);
        gfx_draw_rect(left + 14, y, 2, 5, HOST_RECT_FILLED);
        /* the calendar spans columns 2..19, the commit 0..21: both centred on column 11 */
    } else {
        gfx_draw_picture(left, middle - DETAIL_PICTURE / 2, picture, 1);
    }
    ui_draw_value(left + DETAIL_PICTURE + DETAIL_GAP, top, HOST_FONT_TEXT, value, app_text_length(value),
                  unit, app_text_length(unit));
}

/* The flame (88 cells of 1 px) has its ink in columns 14..73: placed so that the ink starts at the margin. */
#define FLAME_INK_FIRST 14
#define FLAME_INK_LAST  73

static void draw_calendar(void)
{
    int32_t width = gfx_width();
    int32_t cell = 1;
    int32_t today = time_now() ? utc_today() : cache.snapshot_day;
    char    streak[16], today_text[16], week_text[24];
    number_text(streak, sizeof streak, current_streak(today), 1);
    if (cache.history_incomplete && streak_reaches_start(&cache.calendar, today)) {
        int32_t length = app_text_length(streak);
        streak[length] = '+';
        streak[length + 1] = '\0';
    }
    number_text(today_text, sizeof today_text, calendar_today(&cache.calendar, today), 2);
    number_text(week_text, sizeof week_text, calendar_week(&cache.calendar, today), 2);
    /* Details in one column at the right: today's contributions, then this week's. */
    int32_t w1 = detail_width(week_text, app_string(STR_THIS_WEEK)),
            w2 = detail_width(today_text, app_string(STR_TODAY));
    int32_t details_left = width - MARGIN - (w1 > w2 ? w1 : w2);
    draw_detail(details_left, 0, PICTURE_COMMIT, today_text, app_string(STR_TODAY));
    draw_detail(details_left, 1, NULL, week_text, app_string(STR_THIS_WEEK));
    /* The hero: the flame at the margin, the days in a row centred between it and the details. */
    gfx_draw_picture(MARGIN - FLAME_INK_FIRST * cell, MARGIN, PICTURE_FLAME, cell);
    int32_t       flame_right = MARGIN + (FLAME_INK_LAST - FLAME_INK_FIRST + 1) * cell;
    const int32_t fonts[] = { HOST_FONT_DISPLAY, HOST_FONT_LARGE, HOST_FONT_MEDIUM, HOST_FONT_TEXT };
    int32_t       font = HOST_FONT_TEXT | HOST_FONT_TABULAR;
    for (size_t i = 0; i < sizeof fonts / sizeof fonts[0]; i++) {
        font = fonts[i] | HOST_FONT_TABULAR;
        if (details_left - (flame_right + HERO_TEXT_GAP + app_text_width(font, streak)) >= 24) {
            break;
        }
    }
    int32_t cap = gfx_font_cap_height(font);
    int32_t cap_top = MARGIN + (HERO_PICTURE - cap) / 2;
    app_draw_text(flame_right + HERO_TEXT_GAP, cap_top - (gfx_font_ascent(font) - cap), font, streak);
    /* Half a year of days in large squares, a margin under the hero. */
    draw_grid(today, 26, MARGIN + HERO_PICTURE + MARGIN, 14, 12);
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
    uint32_t token;
    if (token_read(&token) != HOST_OK) {
        draw_error(STR_STORAGE_ERROR);
        return;
    }
    /* Without a token Perinkpheral OS shows "Not set up" itself. Until the first answer for this
     * token: loading, or what became of the last request. */
    if (cache.token != token) {
        ui_draw_reason(pace.token != token || (pace.status >= 200 && pace.status < 300) ? 0 : pace.status);
        return;
    }
    draw_calendar();
}
