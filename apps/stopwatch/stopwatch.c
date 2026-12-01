/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GrakovNe
 *
 * A stopwatch: one number, large, in the middle. For its first hour it
 * shows minutes and seconds and turns every second; after that, hours and
 * minutes, turning once a minute. OK starts it, stops it and lets it go
 * on; a long press of OK on a stopped one sets it back to nothing. BACK
 * leaves, and it goes on counting wherever the user has gone, with the
 * time in the header.
 *
 * Nothing counts in here. What is kept is the moment the run began and
 * what earlier runs added up to; the time on the screen is worked out
 * from the two whenever it is drawn.
 */
#include <stdbool.h>

#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "strings.h" /* generated from the `strings` folder by tools/perinkpheral */

#define MS_PER_SECOND      1000
#define SECONDS_PER_MINUTE 60
#define MINUTES_PER_HOUR   60
#define SECONDS_PER_HOUR   (SECONDS_PER_MINUTE * MINUTES_PER_HOUR)

#define RETRY_TIMER  1
#define TURN_TIMER   0 /* the picture, while the application is on the screen */
#define MINUTE_ALARM 0 /* the header, wherever the user is */

/* Slightly past the turn, so the second has changed when drawn. */
#define TURN_SLACK_MS 20

/* Survives unload. The run's start is kept twice: on uptime, which is exact but restarts at a
 * reboot, and on the clock, which survives one. */
#define STATE_KEY     "state"
#define STATE_VERSION 3
typedef struct {
    int32_t  version;
    int32_t  is_running;
    int64_t  banked_ms;         /* total of the earlier runs */
    int64_t  started_uptime_ms; /* of the current run */
    uint32_t boot;              /* boot the moment belongs to */
    int64_t  started_at;        /* the same moment in unix seconds; 0: the clock was not known */
} stopwatch_t;

static stopwatch_t state;
static bool        save_pending, restore_failed;
static stopwatch_t pending;
static bool        change_pending, is_sequence;
static void        retry_change(void);

static bool save(void)
{
    if (restore_failed) {
        return false;
    }
    save_pending = !app_state_save(STATE_KEY, &state, sizeof state);
    if (save_pending) {
        /* A failed write may have committed: only a confirmed value is acknowledged. */
        stopwatch_t stored;
        int32_t     result = app_state_load(STATE_KEY, &stored, sizeof stored, STATE_VERSION);
        restore_failed = result != HOST_OK && result != HOST_ERR_NOT_FOUND;
        if (result != HOST_OK) {
            return false;
        }
        const uint8_t *a = (const uint8_t *)&state, *b = (const uint8_t *)&stored;
        for (int32_t i = 0; i < (int32_t)sizeof state; i++) {
            if (a[i] != b[i]) {
                return false;
            }
        }
        save_pending = false;
    }
    return !save_pending;
}

/* Duration of the current run, or -1 when unknowable: it began without a clock and the device
 * has restarted. */
static int64_t run_ms(void)
{
    if (state.boot == time_boot_id()) {
        return time_uptime_ms() - state.started_uptime_ms;
    }
    int64_t now = time_now();
    return state.started_at != 0 && now != 0 ? (now - state.started_at) * MS_PER_SECOND : -1;
}

/* Uptime protects the run from clock corrections; UTC carries it across restarts. */
static void record_start_time(bool clock_changed)
{
    int64_t now = time_now();
    if (!state.is_running || now == 0) {
        return;
    }
    if (state.boot != time_boot_id()) {
        if (state.started_at == 0) {
            return;
        }
        int64_t run = run_ms();
        state.banked_ms += run > 0 ? run : 0;
        state.started_uptime_ms = time_uptime_ms();
        state.boot = time_boot_id();
        state.started_at = now;
        save();
        return;
    }
    if (!clock_changed && state.started_at != 0 && !save_pending) {
        return;
    }
    int64_t by_uptime_ms = time_uptime_ms() - state.started_uptime_ms;
    if (by_uptime_ms >= 0) {
        int64_t anchor = now - by_uptime_ms / MS_PER_SECOND;
        if (state.started_at != anchor || save_pending) {
            state.started_at = anchor;
            save();
        }
    }
}

static int64_t elapsed_ms(void)
{
    if (!state.is_running) {
        return state.banked_ms;
    }
    int64_t run = run_ms();
    return state.banked_ms + (run > 0 ? run : 0);
}

static int32_t elapsed_seconds(void)
{
    return (int32_t)(elapsed_ms() / MS_PER_SECOND);
}

static bool shows_seconds(void)
{
    return elapsed_seconds() < SECONDS_PER_HOUR;
}

static void add_two_parts(app_text_t *text, int32_t first, int32_t second)
{
    app_text_add_padded(text, first, 2);
    app_text_add(text, ":");
    app_text_add_padded(text, second, 2);
}

/* "07:42" in the first hour (minutes and seconds), "01:07" after it (hours and minutes). */
static void format_elapsed(char *line, int32_t size)
{
    int32_t    seconds = elapsed_seconds();
    app_text_t text;
    app_text_start(&text, line, size);
    if (seconds < SECONDS_PER_HOUR) {
        add_two_parts(&text, seconds / SECONDS_PER_MINUTE, seconds % SECONDS_PER_MINUTE);
    } else {
        add_two_parts(&text, seconds / SECONDS_PER_HOUR, seconds % SECONDS_PER_HOUR / SECONDS_PER_MINUTE);
    }
}

/* The header changes once a minute at most: hours and minutes, always. */
static void show_in_header(void)
{
    int32_t    minutes = elapsed_seconds() / SECONDS_PER_MINUTE;
    char       line[HOST_STATUS_TEXT_MAX + 1];
    app_text_t text;
    app_text_start(&text, line, sizeof line);
    add_two_parts(&text, minutes / MINUTES_PER_HOUR, minutes % MINUTES_PER_HOUR);
    header_set_status(HOST_HEADER_LEFT, HOST_ICON_PLAY, line, app_text_length(line));
}

/* When the displayed number next changes: the next second in the first hour, the next minute after. */
static void schedule_next_change(void)
{
    if (!state.is_running || run_ms() < 0) {
        return;
    }
    int64_t turn_ms = shows_seconds() ? MS_PER_SECOND : SECONDS_PER_MINUTE * MS_PER_SECOND;
    int64_t into_turn_ms = elapsed_ms() % turn_ms;
    timer_set(TURN_TIMER, (int32_t)(turn_ms - into_turn_ms) + TURN_SLACK_MS);
}

/* An alarm the device has no room for is logged; otherwise what depends on it looks like a hang. */
static void say_if_unset(int32_t result, const char *what)
{
    if (result != HOST_OK) {
        log_write(HOST_LOG_WARN, what, app_text_length(what));
    }
}

/* What a running stopwatch keeps going outside itself: its header line and the alarm that turns
 * it every minute. */
static void update_header_status(void)
{
    int32_t into_minute_s = elapsed_seconds() % SECONDS_PER_MINUTE;
    say_if_unset(alarm_set_every(MINUTE_ALARM, SECONDS_PER_MINUTE, SECONDS_PER_MINUTE - into_minute_s),
                 "no room for the minutes' alarm");
    show_in_header();
}

static void reset(void)
{
    state.banked_ms = 0;
}

static void refresh_state(void)
{
    if (state.is_running) {
        update_header_status();
        schedule_next_change();
    } else {
        alarm_set(MINUTE_ALARM, 0);
        timer_set(TURN_TIMER, 0);
        header_set_status(HOST_HEADER_LEFT, HOST_ICON_NONE, "", 0);
    }
    screen_redraw(is_sequence && !state.is_running ? HOST_REDRAW_CLEAN : HOST_REDRAW_NORMAL);
    if (!state.is_running) {
        is_sequence = false;
    }
}

static void retry_change(void)
{
    if (!change_pending) {
        if (save_pending) {
            save();
        }
        return;
    }
    stopwatch_t before = state;
    state = pending;
    /* The clock may have synchronized or changed while this start was rolled back. The original
     * uptime start is anchored before the retry is persisted. */
    int64_t now = time_now();
    if (state.is_running && state.boot == time_boot_id() && now != 0) {
        int64_t run = time_uptime_ms() - state.started_uptime_ms;
        if (run >= 0) {
            state.started_at = now - run / MS_PER_SECOND;
        }
    }
    pending = state;
    if (save()) {
        change_pending = false;
        refresh_state();
    } else {
        state = before;
        timer_set(RETRY_TIMER, 1000);
    }
}
void app_on_terminate(void)
{
    retry_change();
}

void app_on_load(void)
{
    save_pending = change_pending = is_sequence = false;
    int32_t result = app_state_load(STATE_KEY, &state, sizeof state, STATE_VERSION);
    restore_failed = result != HOST_OK && result != HOST_ERR_NOT_FOUND;
    if (result != HOST_OK) {
        state = (stopwatch_t){ .version = STATE_VERSION };
    }
    /* A saved wall-clock anchor is usable after a cold boot once the time is known. */
    if (state.is_running && state.boot != time_boot_id() && state.started_at == 0) {
        /* The run began without a clock and the device has restarted: its duration is unknown. The time
         * counted before it is known. */
        state.is_running = 0;
    }
    record_start_time(false);
}

/* After a restart the alarm and the header line are gone; the run is not. */
void app_on_intent(int32_t intent)
{
    if (intent != HOST_INTENT_STARTED && intent != HOST_INTENT_TIME_CHANGED) {
        return;
    }
    record_start_time(intent == HOST_INTENT_TIME_CHANGED);
    if (state.is_running && run_ms() >= 0) {
        update_header_status();
        schedule_next_change();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

/* A new version does not inherit the old one's alarm either. */
void app_on_updated(void)
{
    if (state.is_running && run_ms() >= 0) {
        update_header_status();
    }
}

void app_on_focus(void)
{
    retry_change();
    if (state.is_running && run_ms() >= 0) {
        update_header_status();
    }
    schedule_next_change();
}

void app_on_timer(int32_t id)
{
    if (id == RETRY_TIMER) {
        retry_change();
        return;
    }
    if (id != TURN_TIMER) {
        return;
    }
    if (save_pending && !change_pending) {
        save();
    }
    /* Second to second: one row picture, with no full refresh between them. A minute change is an
     * ordinary change. */
    bool seconds = shows_seconds();
    screen_redraw(seconds ? HOST_REDRAW_NO_BLINK : is_sequence ? HOST_REDRAW_CLEAN : HOST_REDRAW_NORMAL);
    is_sequence = seconds;
    schedule_next_change();
}

/* Every minute, on or off the screen: the header line must be right when the application is closed. */
void app_on_alarm(int32_t id)
{
    (void)id;
    if (state.is_running) {
        show_in_header();
    }
}

void app_on_button(int32_t event)
{
    /* Reopening retries restoration before unreadable durable state is changed. */
    if (restore_failed) {
        return;
    }
    stopwatch_t before = state;
    if (event == BTN_OK_PRESSED) {
        if (state.is_running) {
            state.banked_ms = elapsed_ms();
            state.is_running = 0;
        } else {
            state.is_running = 1;
            state.started_uptime_ms = time_uptime_ms();
            state.boot = time_boot_id();
            state.started_at = time_now();
        }
    } else if (event == BTN_OK_LONG_PRESSED && !state.is_running) {
        reset();
    } else {
        return;
    }
    if (!save()) {
        pending = state;
        state = before;
        change_pending = true;
        timer_set(RETRY_TIMER, 1000);
        return;
    }
    change_pending = false;
    timer_set(RETRY_TIMER, 0);
    refresh_state();
}

/* The largest font the time fits in, whichever typeface is chosen, with tabular digits so a
 * changing second does not move the others. */
static int32_t font_for(const char *line, int32_t length)
{
    static const int32_t LARGEST_FIRST[] = { HOST_FONT_HUGE | HOST_FONT_TABULAR,
                                             HOST_FONT_DISPLAY | HOST_FONT_TABULAR,
                                             HOST_FONT_LARGE | HOST_FONT_TABULAR };
    const int32_t        count = (int32_t)(sizeof LARGEST_FIRST / sizeof LARGEST_FIRST[0]);
    int32_t              room = gfx_width() - 2 * HOST_UI_MARGIN;
    for (int32_t i = 0; i < count - 1; i++) {
        if (gfx_text_width(LARGEST_FIRST[i], line, length) <= room) {
            return LARGEST_FIRST[i];
        }
    }
    return LARGEST_FIRST[count - 1]; /* the smallest, whether it fits or not */
}

void app_on_draw(void)
{
    char line[16];
    format_elapsed(line, sizeof line);
    int32_t length = app_text_length(line);
    int32_t font = font_for(line, length);
    /* The digits are centred in the space the button row leaves. */
    int32_t body = gfx_height() - HOST_UI_ACTIONS_HEIGHT;
    int32_t cap = gfx_font_cap_height(font);
    int32_t top = (body - cap) / 2 - (gfx_font_ascent(font) - cap);
    /* Centred by the visible ink: a typeface may give a digit more room on one side. */
    gfx_draw_text(app_text_center_x(gfx_width() / 2, font, line), top, font, line, length);

    bool is_stopped_with_time = !state.is_running && state.banked_ms > 0;
    if (is_stopped_with_time) {
        const char *hint = app_string(STR_HOLD_TO_RESET);
        int32_t     hint_length = app_text_length(hint);
        int32_t     hint_top = body - ui_text_height(HOST_UI_CAPTION) - HOST_UI_MARGIN / 2;
        ui_draw_text((gfx_width() - ui_text_width(HOST_UI_CAPTION, hint, hint_length)) / 2, hint_top,
                     HOST_UI_CAPTION, hint, hint_length, 0);
    }
    const char *ok = app_string(state.is_running       ? STR_STOP
                                : is_stopped_with_time ? STR_CONTINUE_
                                                       : STR_START);
    app_draw_actions(ok, app_string(STR_CLOSE));
}
