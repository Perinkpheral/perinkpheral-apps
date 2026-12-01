/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "app_days.h"
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "strings.h"
#include "app_values.h"
#include "zone_rule.h"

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

/* The four places the user chose on the device page, each with the two numbers the page fills
 * and never shows. Poll number `slot` asks timeapi.io for the zone at a place's numbers; the
 * answer is kept in the file ZONE_FILES names as "<mark>;<rule>", the mark a hash of the numbers it
 * was asked for: a place moved elsewhere asks again. Four places at their longest fill the store,
 * so the rules are files: a record of ZONE_RECORD bytes padded with spaces, written whole over the
 * one before, so a shorter rule leaves no tail. */
static const char *const CITY_KEYS[CITIES_MAX] = { "city1", "city2", "city3", "city4" };
static const char *const LATITUDE_KEYS[CITIES_MAX] = { "lat1", "lat2", "lat3", "lat4" };
static const char *const LONGITUDE_KEYS[CITIES_MAX] = { "lon1", "lon2", "lon3", "lon4" };
static const char *const ZONE_FILES[CITIES_MAX] = { "zone1", "zone2", "zone3", "zone4" };

#define NUMBER_TEXT 24
#define MARK_TEXT   9 /* eight hex digits */
#define ZONE_TEXT   (MARK_TEXT + 1 + ZONE_RULE_TEXT)
#define ZONE_RECORD 64
_Static_assert(ZONE_TEXT <= ZONE_RECORD, "a rule and its mark fit one record");

/* A rule was answered and could not be kept: shown until one is, the picture no longer stands. */
static bool zone_unsaved;

/* The picked values of an answer, in the order of "pick" in the manifest. */
enum { PICK_STANDARD, PICK_SAVES, PICK_SAVING, PICK_START, PICK_END };

static uint32_t hash_text(uint32_t hash, const char *text)
{
    for (; *text != '\0'; text++) {
        hash = (hash ^ (uint8_t)*text) * 16777619u; /* FNV-1a */
    }
    return hash;
}

/* A mark of the place's numbers as the page stored them, eight hex digits. False when unset. */
static bool place_where(int32_t slot, char *where, int32_t size)
{
    char latitude[NUMBER_TEXT], longitude[NUMBER_TEXT];
    if (size < MARK_TEXT || app_setting(LATITUDE_KEYS[slot], latitude, sizeof latitude) == 0 ||
        app_setting(LONGITUDE_KEYS[slot], longitude, sizeof longitude) == 0) {
        return false;
    }
    uint32_t hash = hash_text(hash_text(hash_text(2166136261u, latitude), ";"), longitude);
    for (int32_t digit = 0; digit < 8; digit++) {
        where[digit] = "0123456789abcdef"[(hash >> (28 - 4 * digit)) & 15];
    }
    where[8] = '\0';
    return true;
}

/* The zone rule kept for the place where it is now; false while there is none. */
static bool place_rule(int32_t slot, zone_rule_t *rule)
{
    char where[MARK_TEXT], kept[ZONE_TEXT];
    if (!place_where(slot, where, sizeof where)) {
        return false;
    }
    char    record[ZONE_RECORD + 1];
    int32_t length = file_read(ZONE_FILES[slot], app_text_length(ZONE_FILES[slot]), 0, record, ZONE_RECORD);
    if (length != ZONE_RECORD) {
        return false;
    }
    while (length > 0 && record[length - 1] == ' ') {
        length--;
    }
    if (length >= (int32_t)sizeof kept) {
        return false;
    }
    record[length] = '\0';
    app_text_copy(kept, sizeof kept, record);
    int32_t where_length = app_text_length(where);
    if (length <= where_length || !app_text_starts(kept, where) || kept[where_length] != ';') {
        return false;
    }
    return zone_rule_read(kept + where_length + 1, rule);
}

/* Asks for every chosen place without a rule for where it is. Requests coalesce, and a failed
 * transfer is retried by Perinkpheral OS; the next focus or settings asks again otherwise. */
static void ask_missing_zones(void)
{
    for (int32_t slot = 0; slot < CITIES_MAX; slot++) {
        char        name[CITY_NAME_MAX], where[MARK_TEXT];
        zone_rule_t rule;
        if (app_setting_place(CITY_KEYS[slot], name, sizeof name) > 0 &&
            place_where(slot, where, sizeof where) && !place_rule(slot, &rule)) {
            poll_run(slot);
        }
    }
}

static void schedule_next_frame(void)
{
    int64_t now = time_now();
    timer_set(MINUTE_TIMER, now == 0
                                ? RETRY_MS
                                : (SECONDS_PER_MINUTE - (int32_t)(now % SECONDS_PER_MINUTE)) * MS_PER_SECOND);
}

/* An answer cut off the screen calls nothing: a new instance asks again for what is missing. */
void app_on_load(void)
{
    ask_missing_zones();
}

void app_on_focus(void)
{
    ask_missing_zones();
    schedule_next_frame();
}

void app_on_installed(void)
{
    ask_missing_zones();
}

void app_on_updated(void)
{
    ask_missing_zones();
}

/* Only the polls of places without a rule for where they are run: these polls are manual. */
void app_on_settings(void)
{
    ask_missing_zones();
    schedule_next_frame();
    screen_redraw(HOST_REDRAW_NORMAL);
}

static bool same_change(const zone_change_t *a, const zone_change_t *b)
{
    return a->month == b->month && a->week == b->week && a->weekday == b->weekday && a->minute == b->minute;
}

static bool same_rule(const zone_rule_t *a, const zone_rule_t *b)
{
    return a->standard == b->standard && a->saves == b->saves &&
           (!a->saves ||
            (a->saving == b->saving && same_change(&a->start, &b->start) && same_change(&a->end, &b->end)));
}

void app_on_picked(int32_t poll, int32_t status)
{
    char        where[MARK_TEXT], saves[8], start[HOST_VALUE_MAX + 1], end[HOST_VALUE_MAX + 1];
    int32_t     standard = 0, saving = 0;
    zone_rule_t rule;
    if (poll < 0 || poll >= CITIES_MAX || !place_where(poll, where, sizeof where)) {
        return;
    }
    bool does_save = app_value_text(PICK_SAVES, saves, sizeof saves) && app_text_equal(saves, "true");
    bool usable = status == 200 && app_value_number(PICK_STANDARD, 0, &standard) &&
                  (!does_save || (app_value_number(PICK_SAVING, 0, &saving) &&
                                  app_value_text(PICK_START, start, sizeof start) &&
                                  app_value_text(PICK_END, end, sizeof end))) &&
                  zone_rule_from_answer(standard, does_save, saving, start, end, &rule);
    if (!usable) {
        /* Asked again at once: Perinkpheral OS paces the retries, the application holds none back. */
        poll_run(poll);
        screen_redraw(HOST_REDRAW_NORMAL);
        return;
    }
    char        record[ZONE_RECORD], text[ZONE_RULE_TEXT];
    zone_rule_t kept;
    app_text_t  out;
    if (place_rule(poll, &kept) && same_rule(&kept, &rule)) {
        zone_unsaved = false;
        screen_redraw(HOST_REDRAW_NORMAL);
        return; /* the same rule: no write */
    }
    zone_rule_write(&rule, text, sizeof text);
    app_text_start(&out, record, sizeof record);
    app_text_add(&out, where);
    app_text_add(&out, ";");
    app_text_add(&out, text);
    for (int32_t at = app_text_length(record); at < ZONE_RECORD; at++) {
        record[at] = ' ';
    }
    zone_unsaved = file_write(ZONE_FILES[poll], app_text_length(ZONE_FILES[poll]), 0, record, ZONE_RECORD) !=
                   HOST_OK;
    if (zone_unsaved) {
        poll_run(poll); /* not kept: asked again, as for a failed answer */
    }
    screen_redraw(HOST_REDRAW_SOON);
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

/* The slot of the chosen place number `index`, the same walk chosen_places() counted, and its
 * name. */
static int32_t chosen_slot(int32_t index, char *name, int32_t size)
{
    for (int32_t slot = 0; slot < CITIES_MAX; slot++) {
        if (app_setting_place(CITY_KEYS[slot], name, size) > 0 && index-- == 0) {
            return slot;
        }
    }
    name[0] = '\0';
    return -1;
}

static void draw_place(int32_t index, int32_t x, int32_t y, int32_t width, int32_t height, int32_t time_font,
                       int64_t now, int32_t device_day)
{
    char        clock[8], weekday[64], name[CITY_NAME_MAX];
    int32_t     slot = chosen_slot(index, name, sizeof name);
    zone_rule_t rule;
    bool        known = slot >= 0 && place_rule(slot, &rule);
    int32_t     label_font = HOST_FONT_TEXT;
    int32_t     weekday_font = time_font == (HOST_FONT_HUGE | HOST_FONT_TABULAR) ? HOST_FONT_MEDIUM
                                                                                 : HOST_FONT_SMALL;
    bool        single = time_font == (HOST_FONT_HUGE | HOST_FONT_TABULAR);
    if (single) {
        label_font = HOST_FONT_MEDIUM;
    }
    int32_t name_height = gfx_font_cap_height(label_font);
    int32_t clock_height = gfx_font_cap_height(time_font);
    int32_t weekday_height = gfx_font_cap_height(weekday_font);
    int32_t center = x + width / 2;
    app_text_copy(clock, sizeof clock, "?");
    weekday[0] = '\0';
    if (known) {
        int64_t    local = now + (int64_t)zone_rule_offset(&rule, now) * 60;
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
    if (zone_unsaved) {
        host_notice_t notice = { .icon = HOST_ICON_WARNING };
        app_text_copy(notice.first, sizeof notice.first, app_string(STR_STORAGE_ERROR));
        app_text_copy(notice.second, sizeof notice.second, app_string(STR_STORAGE_ERROR_SECOND));
        ui_draw_notice(&notice);
        return;
    }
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
