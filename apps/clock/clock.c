/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GrakovNe
 *
 * A clock for the whole screen: the time, and under it the day of the
 * week and the date. It lives on a timer - it wakes at the turn of every
 * minute, asks for a redraw and goes back to waiting. Until the device
 * knows the time it says so instead of showing a wrong one.
 */
#include <stdbool.h>

#include "app_draw.h"
#include "app_text.h"
#include "host_api.h"

#define MINUTE_TIMER       0
#define MS_PER_SECOND      1000
#define SECONDS_PER_MINUTE 60
#define RETRY_MS           5000 /* Retry delay while the time is unknown. */

/* Tabular digits: a minute change does not move the hours. */
#define TIME_FONT        (HOST_FONT_HUGE | HOST_FONT_TABULAR)
#define DATE_FONT        HOST_FONT_MEDIUM
/* Vertical layout: top of the digits, digits-to-date gap, gap between the two date lines. */
#define TIME_CAP_TOP     61
#define TIME_TO_DATE_GAP 50
#define DATE_LINE_GAP    16

static void schedule_next_frame(void)
{
    int64_t utc_seconds = time_now();
    if (utc_seconds == 0) {
        timer_set(MINUTE_TIMER, RETRY_MS);
        return;
    }
    int32_t seconds_into_minute = (int32_t)(utc_seconds % SECONDS_PER_MINUTE);
    timer_set(MINUTE_TIMER, (SECONDS_PER_MINUTE - seconds_into_minute) * MS_PER_SECOND);
}

/* Draws the text centered by its ink with the top of its capitals and digits at `cap_top`. Returns the baseline. */
static int32_t draw_centered(int32_t cap_top, int32_t font, const char *text)
{
    int32_t cap_height = gfx_font_cap_height(font);
    gfx_draw_text(app_text_center_x(gfx_width() / 2, font, text),
                  cap_top - (gfx_font_ascent(font) - cap_height), font, text, app_text_length(text));
    return cap_top + cap_height;
}

void app_on_focus(void)
{
    schedule_next_frame();
}

void app_on_timer(int32_t id)
{
    (void)id;
    /* SOON bypasses the data-refresh floor; NORMAL would leave the clock stale when min_data_s is raised. */
    screen_redraw(HOST_REDRAW_SOON);
    schedule_next_frame();
}

/* A clock or time zone change makes the displayed time wrong. Requested in the manifest. */
void app_on_intent(int32_t intent)
{
    if (intent == HOST_INTENT_TIME_CHANGED) {
        schedule_next_frame();
        screen_redraw(HOST_REDRAW_SOON);
    }
}

void app_on_draw(void)
{
    int64_t now = time_now();
    if (now == 0) {
        ui_draw_reason(HOST_FAILED_NO_NETWORK); /* the time comes from the network */
        return;
    }
    /* Perinkpheral OS formats the moment in words; no day names here. */
    char time_line[8], weekday_line[24], date_line[24];
    app_time_text(now, HOST_TIME_CLOCK, time_line, sizeof time_line);
    app_time_text(now, HOST_TIME_WEEKDAY, weekday_line, sizeof weekday_line);
    app_time_text(now, HOST_TIME_LONG_DATE, date_line, sizeof date_line);

    int32_t time_bottom = draw_centered(TIME_CAP_TOP, TIME_FONT, time_line);
    int32_t weekday_bottom = draw_centered(time_bottom + TIME_TO_DATE_GAP, DATE_FONT, weekday_line);
    draw_centered(weekday_bottom + DATE_LINE_GAP, DATE_FONT, date_line);
}
