/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "app_days.h"
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "strings.h"
#include "zones.h"

#define CITIES_MAX         4
#define CITY_NAME_MAX      64
#define MINUTE_TIMER       0
#define SECONDS_PER_MINUTE 60
#define MS_PER_SECOND      1000
#define RETRY_MS           5000
#define MARGIN             HOST_UI_MARGIN
#define LINE_GAP           12
#define GRID_GAP           16
/* One place is laid out as Clock: the time, then the name and the weekday under it. */
#define SINGLE_TIME_GAP    50
#define SINGLE_LINE_GAP    16

/* The four places the user chose on the device page, each with the two numbers the page
 * fills and never shows. The application reads the names; the numbers are for the page. */
static const char *const CITY_KEYS[CITIES_MAX] = {"city1", "city2", "city3", "city4"};

static void schedule_next_frame(void)
{
    int64_t now = time_now();
    timer_set(MINUTE_TIMER, now == 0
                                ? RETRY_MS
                                : (SECONDS_PER_MINUTE - (int32_t)(now % SECONDS_PER_MINUTE)) * MS_PER_SECOND);
}

void app_on_focus(void)
{
    schedule_next_frame();
}

void app_on_settings(void)
{
    schedule_next_frame();
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_timer(int32_t id)
{
    if (id == MINUTE_TIMER) {
        schedule_next_frame();
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

void app_on_intent(int32_t intent)
{
    if (intent == HOST_INTENT_TIME_CHANGED) {
        schedule_next_frame();
        screen_redraw(HOST_REDRAW_SOON);
    }
}

/* Align by visible capitals, as Clock does, independently of the chosen family. */
static void draw_centered(int32_t center, int32_t top, int32_t font, const char *text, int32_t width)
{
    char    fitted[128];
    int32_t length = gfx_fit_text(font, text, app_text_length(text), width, fitted, sizeof fitted - 1);
    if (length < 0) {
        return;
    }
    fitted[length] = '\0';
    app_draw_centered(center, top - gfx_font_ascent(font) + gfx_font_cap_height(font), font, fitted);
}

/* The chosen places, in the order of their settings; a place left unset takes no row, so
 * the rows are the chosen places and not the settings. */
static int32_t chosen_places(void)
{
    int32_t count = 0;
    for (int32_t slot = 0; slot < CITIES_MAX; slot++) {
        char name[CITY_NAME_MAX];
        if (app_setting_place(CITY_KEYS[slot], name, sizeof name) > 0) {
            count++;
        }
    }
    return count;
}

/* The name of the chosen place number `index`, the same walk chosen_places() counted. */
static void chosen_name(int32_t index, char *name, int32_t size)
{
    for (int32_t slot = 0; slot < CITIES_MAX; slot++) {
        if (app_setting_place(CITY_KEYS[slot], name, size) > 0 && index-- == 0) {
            return;
        }
    }
    name[0] = '\0';
}

static void draw_place(int32_t index, int32_t x, int32_t y, int32_t width, int32_t height, int32_t time_font,
                       int64_t now, int32_t device_day)
{
    char clock[8], weekday[64], name[CITY_NAME_MAX];
    chosen_name(index, name, sizeof name);
    const city_t *city = city_find(name);
    int32_t       label_font = HOST_FONT_TEXT;
    int32_t       weekday_font = time_font == (HOST_FONT_HUGE | HOST_FONT_TABULAR) ? HOST_FONT_MEDIUM
                                                                                   : HOST_FONT_SMALL;
    bool          single = time_font == (HOST_FONT_HUGE | HOST_FONT_TABULAR);
    if (single) {
        label_font = HOST_FONT_MEDIUM;
    }
    int32_t name_height = gfx_font_cap_height(label_font);
    int32_t clock_height = gfx_font_cap_height(time_font);
    int32_t weekday_height = gfx_font_cap_height(weekday_font);
    int32_t center = x + width / 2;
    app_text_copy(clock, sizeof clock, "?");
    weekday[0] = '\0';
    if (city != NULL) {
        int64_t    local = now + (int64_t)city_offset(city, now) * 60;
        int32_t    days = (int32_t)(local / 86400);
        int32_t    minute = (int32_t)(local % 86400) / SECONDS_PER_MINUTE;
        app_text_t text;
        app_text_start(&text, clock, sizeof clock);
        app_text_add_padded(&text, minute / 60, 2);
        app_text_add(&text, ":");
        app_text_add_padded(&text, minute % 60, 2);
        static const int32_t weekdays[] = { STR_SUNDAY,   STR_MONDAY, STR_TUESDAY, STR_WEDNESDAY,
                                            STR_THURSDAY, STR_FRIDAY, STR_SATURDAY };
        app_text_start(&text, weekday, sizeof weekday);
        app_text_add(&text, app_string(weekdays[(days + 4) % 7]));
        int32_t difference = days - device_day;
        if (difference != 0) {
            app_text_add(&text, difference > 0 ? " +" : " ");
            app_text_add_number(&text, difference);
        }
    }
    if (single) {
        int32_t content_height = clock_height + SINGLE_TIME_GAP + name_height + SINGLE_LINE_GAP +
                                 weekday_height;
        int32_t top = y + (height - content_height) / 2;
        draw_centered(center, top, time_font, clock, width);
        top += clock_height + SINGLE_TIME_GAP;
        draw_centered(center, top, label_font, name, width);
        draw_centered(center, top + name_height + SINGLE_LINE_GAP, weekday_font, weekday, width);
        return;
    }
    int32_t content_height = name_height + clock_height + weekday_height + 2 * LINE_GAP;
    int32_t top = y + (height - content_height) / 2;
    draw_centered(center, top, label_font, name, width);
    top += name_height + LINE_GAP;
    draw_centered(center, top, time_font, clock, width);
    draw_centered(center, top + clock_height + LINE_GAP, weekday_font, weekday, width);
}

void app_on_draw(void)
{
    int32_t count = chosen_places();
    if (count == 0) {
        ui_draw_reason(HOST_FAILED_NOT_READY);
        return;
    }
    int64_t           now = time_now();
    host_local_time_t device;
    if (now == 0 || time_local(&device) != HOST_OK) {
        ui_draw_reason(HOST_FAILED_NO_NETWORK);
        return;
    }
    int32_t device_day = app_days_from_date(device.year, device.month, device.day);
    int32_t width = gfx_width() - 2 * MARGIN;
    int32_t height = gfx_height() - 2 * MARGIN;
    if (count == 1) {
        draw_place(0, MARGIN, MARGIN, width, height, HOST_FONT_HUGE | HOST_FONT_TABULAR, now, device_day);
    } else if (count == 2) {
        int32_t row_height = (height - GRID_GAP) / 2;
        for (int32_t i = 0; i < count; i++) {
            draw_place(i, MARGIN, MARGIN + i * (row_height + GRID_GAP), width, row_height,
                       HOST_FONT_DISPLAY | HOST_FONT_TABULAR, now, device_day);
        }
    } else {
        int32_t cell_width = (width - GRID_GAP) / 2;
        int32_t cell_height = (height - GRID_GAP) / 2;
        for (int32_t i = 0; i < count; i++) {
            /* Three places keep the final clock centered below the first pair. */
            int32_t x = count == 3 && i == 2 ? (gfx_width() - cell_width) / 2
                                             : MARGIN + (i % 2) * (cell_width + GRID_GAP);
            draw_place(i, x, MARGIN + (i / 2) * (cell_height + GRID_GAP), cell_width, cell_height,
                       HOST_FONT_LARGE | HOST_FONT_TABULAR, now, device_day);
        }
    }
}
