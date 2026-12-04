// SPDX-License-Identifier: MIT
#include <stddef.h>
#include "card.h"
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "app_values.h"
#include "strings.h"

enum { AIRPORT_EN = 1, AIRPORT_RU, MODEL }; /* Poll order in manifest.json. */
enum { NAME_COUNT = LIST_ROWS * 2, NAME_CACHE_VERSION = 2 };
enum { HEADING_BASELINE = 44, ROUTE_TOP = 58 };
typedef struct {
    uint8_t kind;
    char    code[5], iata[4], name[64];
} lookup_t;
static struct {
    int      version;
    unsigned next;
    lookup_t entries[NAME_COUNT];
} names;
static bool names_writable;
/* Retain the current screen's names even when replies from the previous screen arrive late. */
static char visible_airports[NAME_COUNT][5], visible_model[5];
static int  visible_airport_count;

void card_load_names(void)
{
    visible_airport_count = 0;
    visible_model[0] = 0;
    int status = app_state_load("names", &names, sizeof names, NAME_CACHE_VERSION);
    names_writable = status == HOST_OK || status == HOST_ERR_NOT_FOUND;
    if (status != HOST_OK) {
        names.version = NAME_CACHE_VERSION;
        names.next = 0;
        for (int i = 0; i < NAME_COUNT; i++) {
            names.entries[i].kind = 0;
        }
    }
}

static int language_poll(void)
{
    return app_string(STR_LANGUAGE)[0] == 'r' ? AIRPORT_RU : AIRPORT_EN;
}

static const lookup_t *lookup_name(int kind, const char *code)
{
    for (int i = 0; i < NAME_COUNT; i++) {
        const lookup_t *entry = &names.entries[i];
        if (entry->kind == kind && app_text_equal(entry->code, code)) {
            return entry;
        }
    }
    return NULL;
}

static void request_names(int poll, const char *key, const char *value)
{
    if (value[0] && (app_setting_is(key, value) ||
                     kv_set(key, app_text_length(key), value, app_text_length(value)) == HOST_OK)) {
        poll_run(poll);
    }
}

static bool visible_airport(const char *code)
{
    for (int i = 0; i < visible_airport_count; i++) {
        if (app_text_equal(code, visible_airports[i])) {
            return true;
        }
    }
    return false;
}

bool routes_request_names(const route_t *const *rows, int count)
{
    int        lang = language_poll();
    char       list[sizeof visible_airports];
    app_text_t out;
    app_text_start(&out, list, sizeof list);
    visible_airport_count = 0;
    visible_model[0] = 0;
    bool missing = false;
    for (int row = 0; row < count; row++) {
        const route_t *route = rows[row];
        if (!route) {
            missing = true;
            continue;
        }
        for (int side = 0; side < 2; side++) {
            const char *code = side ? route->dest : route->origin;
            if (!*code || visible_airport(code)) {
                continue;
            }
            app_text_copy(visible_airports[visible_airport_count++], sizeof visible_airports[0], code);
            if (!lookup_name(lang, code)) {
                if (list[0]) {
                    app_text_add(&out, "\n");
                }
                app_text_add(&out, code);
            }
        }
    }
    request_names(lang, "ports", list);
    return missing;
}

void card_request_names(const flight_detail_t *info)
{
    const route_t *route = &info->route;
    routes_request_names(&route, 1);
    app_text_copy(visible_model, sizeof visible_model, info->type);
    if (!lookup_name(MODEL, info->type)) {
        request_names(MODEL, "model", info->type);
    }
}

/* Key replies by the returned ICAO/type and by the poll's fixed language.
 * A late reply remains safe after moving to another aircraft or language. */
void app_on_picked(int32_t poll, int32_t status)
{
    if (poll < AIRPORT_EN || poll > MODEL || status < 200 || status >= 300) {
        return;
    }
    lookup_t entry = { .kind = poll };
    if (!app_value_text(0, entry.code, sizeof entry.code) || app_text_equal(entry.code, "null") ||
        !entry.code[0] || lookup_name(poll, entry.code)) {
        return;
    }
    if (poll != MODEL && app_value_text(3, entry.iata, sizeof entry.iata)) {
        for (int i = 0; i < 3; i++) {
            if (entry.iata[i] < 'A' || entry.iata[i] > 'Z') {
                entry.iata[0] = 0;
                break;
            }
        }
    }
    for (int i = 1; i <= (poll == MODEL ? 1 : 2); i++) {
        if (app_value_text(i, entry.name, sizeof entry.name) && entry.name[0] &&
            !app_text_equal(entry.name, "null")) {
            break;
        }
        entry.name[0] = 0;
    }
    if (!entry.name[0] && !entry.iata[0]) {
        return;
    }
    int lang = language_poll();
    for (int i = 0; i < NAME_COUNT; i++) {
        lookup_t *slot = &names.entries[names.next++ % NAME_COUNT];
        if ((slot->kind == lang && visible_airport(slot->code)) ||
            (slot->kind == MODEL && app_text_equal(slot->code, visible_model))) {
            continue;
        }
        *slot = entry;
        if (names_writable) {
            app_state_save("names", &names, sizeof names);
        }
        screen_redraw(HOST_REDRAW_NORMAL);
        break;
    }
}

static const char *display_name(const lookup_t *entry, const char *code)
{
    return entry && entry->name[0] ? entry->name : code[0] ? code : "-";
}

/* A negative left edge centers the detail route and includes its IATA pair. */
void route_draw(const route_t *info, int left, int top, int width)
{
    const int font = HOST_FONT_SMALL;
    if (!info || (!info->origin[0] && !info->dest[0])) {
        const char *caption = info ? app_string(STR_NO_ROUTE) : "-";
        int         x = left < 0 ? app_text_center_x(gfx_width() / 2, font, caption) : left;
        app_draw_text(x, top, font, caption);
        return;
    }
    int             lang = language_poll();
    const lookup_t *from = lookup_name(lang, info->origin), *to = lookup_name(lang, info->dest);
    const char     *city[] = { info->origin[0] ? display_name(from, info->origin) : "?",
                               info->dest[0] ? display_name(to, info->dest) : "?" };
    char            suffix[12], line[150];
    app_text_t      text;
    app_text_start(&text, suffix, sizeof suffix);
    if (left < 0 && from && to && from->iata[0] && to->iata[0]) {
        app_text_add(&text, " (");
        app_text_add(&text, from->iata);
        app_text_add(&text, "-");
        app_text_add(&text, to->iata);
        app_text_add(&text, ")");
    }
    int room = width - app_text_width(font, " - ") - app_text_width(font, suffix);
    int lengths[2] = { app_text_width(font, city[0]), app_text_width(font, city[1]) };
    app_text_start(&text, line, sizeof line);
    for (int i = 0; i < 2; i++) {
        if (i) {
            app_text_add(&text, " - ");
        }
        int  other = lengths[1 - i];
        int  limit = room - (other < room / 2 ? other : room / 2);
        char fitted_city[68];
        int  n = gfx_fit_text(font, city[i], app_text_length(city[i]), limit, fitted_city,
                              sizeof fitted_city - 1);
        if (n > 0) {
            fitted_city[n] = 0;
            app_text_add(&text, fitted_city);
        }
    }
    app_text_add(&text, suffix);
    if (left < 0) {
        app_draw_centered(gfx_width() / 2, top, font, line);
    } else {
        app_draw_text(left, top, font, line);
    }
}

/* Use the same size for callsign and registration. Tighten only the glyphs' empty
 * side bearings. A negative left edge measures the line without drawing it. */
static int layout_heading(const char *title, int font, int left)
{
    /* A long title takes a smaller font; its capitals stay centred on the large font's line. */
    int centre = HEADING_BASELINE - gfx_font_cap_height(HOST_FONT_LARGE) / 2;
    int top = centre + gfx_font_cap_height(font) / 2 - gfx_font_ascent(font);
    int x = 0, spacing = gfx_font_cap_height(font) / 8;
    while (*title) {
        int n = 1;
        while (((unsigned char)title[n] & 0xc0) == 0x80) {
            n++;
        }
        host_text_ink_t ink = { 0 };
        gfx_text_ink(font, title, n, &ink);
        if (*title != ' ' && ink.end_x > ink.first_x) {
            if (left >= 0) {
                gfx_draw_text(left + x - ink.first_x, top, font, title, n);
            }
            x += ink.end_x - ink.first_x + spacing;
        } else {
            x += 4 * spacing;
        }
        title += n;
    }
    return x - spacing;
}

static void row_label(int left, int value_x, int mid, int text_y, const char *label)
{
    app_draw_text(left, text_y, HOST_FONT_SMALL, label);
    int start = left + app_text_width(HOST_FONT_SMALL, label) + 6;
    for (int x = value_x - 9; x >= start; x -= 5) {
        gfx_draw_rect(x, mid, 1, 1, HOST_RECT_FILLED);
    }
}

static void draw_metrics(const flight_card_t *card, int footer_y)
{
    enum { ALTITUDE_ROW, SPEED_ROW, TRACK_ROW, AIRLINE_ROW, AIRCRAFT_ROW, ROW_COUNT };
    static const int labels[] = { STR_ALTITUDE, STR_SPEED, STR_DIRECTION, STR_AIRLINE, STR_AIRCRAFT_TYPE };
    const int        readings[] = { card->info.altitude, card->info.speed, card->info.track };
    const char      *speed_unit = app_string(STR_KMH);
    const char      *units[] = { app_string(STR_METRES), speed_unit, APP_TEXT_DEGREE, "", "" };
    const int        small = HOST_FONT_SMALL, font = HOST_FONT_TEXT | HOST_FONT_TABULAR;
    const int        cap = gfx_font_cap_height(font), pitch = cap + 10;
    const int        route_bottom = ROUTE_TOP + gfx_font_height(small);
    int              mid = (route_bottom + footer_y - (ROW_COUNT - 1) * pitch) / 2;
    const int        small_offset = gfx_font_cap_height(small) / 2 - gfx_font_ascent(small);
    const int        width = gfx_width();
    const int        unit_gap = 4;
    const int numeric_width = app_text_width(font, "000") + unit_gap + app_text_width(small, speed_unit);
    /* The label column keeps its width; the block is centred on what the rows hold now. */
    const int   label_column = width - 2 * (width / 6) - numeric_width;
    const char *model = display_name(lookup_name(MODEL, card->info.type), card->info.type);
    if (app_text_width(font, model) > width - 2 * HOST_UI_MARGIN - label_column) {
        model = card->info.type[0] ? card->info.type : "-";
    }
    char        numbers[TRACK_ROW + 1][8]; /* Measurements fit in signed 16 bits. */
    const char *values[ROW_COUNT];
    int         widest = 0;
    for (int i = 0; i < ROW_COUNT; i++) {
        values[i] = "-";
        if (i == AIRCRAFT_ROW) {
            values[i] = model;
        } else if (i == AIRLINE_ROW) {
            values[i] = card->info.airline[0] ? card->info.airline : "-";
        } else if (card->ready && readings[i] != UNKNOWN_METRIC) {
            app_text_t text;
            app_text_start(&text, numbers[i], sizeof numbers[i]);
            app_text_add_number(&text, readings[i]);
            values[i] = numbers[i];
        } else {
            units[i] = "";
        }
        host_text_ink_t ink = { 0 };
        gfx_text_ink(font, values[i], app_text_length(values[i]), &ink);
        int row_width = ink.end_x - ink.first_x;
        if (units[i][0]) {
            row_width += i == TRACK_ROW ? 1 + app_text_width(font, units[i])
                                        : unit_gap + app_text_width(small, units[i]);
        }
        if (row_width > widest) {
            widest = row_width;
        }
    }
    int left = (width - label_column - widest) / 2;
    if (left < HOST_UI_MARGIN) {
        left = HOST_UI_MARGIN;
    }
    const int field_left = left + label_column;
    for (int i = 0; i < ROW_COUNT; i++, mid += pitch) {
        const char     *label = app_string(labels[i]), *value = values[i];
        host_text_ink_t ink = { 0 };
        int             n = app_text_length(value);
        gfx_text_ink(font, value, n, &ink);
        bool degree = i == TRACK_ROW;
        int  origin = field_left - ink.first_x;
        int  baseline = mid + cap / 2;
        int  number_y = baseline - gfx_font_ascent(font);
        row_label(left, field_left, mid, mid + small_offset, label);
        gfx_draw_text(origin, number_y, font, value, n);
        /* A unit stands on the number's baseline. */
        app_draw_text(origin + ink.end_x + (degree ? 1 : unit_gap),
                      degree ? number_y : baseline - gfx_font_ascent(small), degree ? font : small, units[i]);
    }
}

/* The data credit of every screen: its capitals are centred in the strip below MAP_H. */
void credit_draw(void)
{
    const int font = HOST_FONT_SMALL;
    /* One pixel above the centre: the parentheses hang below the line and pull the eye down. */
    int baseline = MAP_H + (gfx_height() - MAP_H + gfx_font_cap_height(font)) / 2 - 1;
    app_draw_centered(gfx_width() / 2, baseline - gfx_font_ascent(font), font, app_string(STR_FLIGHT_CREDIT));
}

/* Keep the detail layout out of the map renderer's compiled handler in the device arena. */
__attribute__((noinline)) void card_draw(const flight_card_t *card, int pending_message)
{
    const int              margin = HOST_UI_MARGIN, width = gfx_width() - 2 * margin;
    const flight_detail_t *info = &card->info;
    char                   title[48];
    app_text_t             text;
    char                   callsign[CALLSIGN_MAX + 1];
    flight_callsign(card->flight, callsign);
    app_text_start(&text, title, sizeof title);
    app_text_add(&text, callsign);
    if (info->registration[0]) {
        if (callsign[0]) {
            app_text_add(&text, " / ");
        }
        app_text_add(&text, info->registration);
    } else if (!callsign[0]) {
        app_text_add(&text, app_string(STR_UNNAMED));
    }
    int heading = HOST_FONT_LARGE, title_width;
    while ((title_width = layout_heading(title, heading, -1)) > width && heading != HOST_FONT_SMALL) {
        heading = heading == HOST_FONT_TEXT ? HOST_FONT_SMALL : heading - 1;
    }
    layout_heading(title, heading, (gfx_width() - title_width) / 2);
    if (card->ready) {
        route_draw(&info->route, -1, ROUTE_TOP, width);
    } else {
        app_draw_centered(gfx_width() / 2, ROUTE_TOP, HOST_FONT_SMALL, app_string(pending_message));
    }
    draw_metrics(card, MAP_H);
    credit_draw();
}
