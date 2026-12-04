/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GrakovNe
 *
 * A passive watch of MeshCore chats: the messages the node hears, newest
 * first, each with its channel and its author. OK opens a message; long UP
 * and DOWN switch between the messages and the node's state; BACK leaves the
 * message page, then the node page, and out of the app from the message list.
 * The messages and the node facts below are stubs until the node answers.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_draw.h"
#include "app_nav.h"
#include "app_state.h"
#include "app_text.h"
#include "app_ui.h"
#include "host_api.h"
#include "strings.h" /* generated from the `strings` folder by tools/perinkpheral */

#define COUNT_OF(array) ((int32_t)(sizeof(array) / sizeof(array)[0]))
#define REDRAW          HOST_REDRAW_NO_BLINK
#define MARGIN          HOST_UI_MARGIN
#define DOT             " \xC2\xB7 " /* the middot between the facts of one line */
#define VIEW_MESSAGE    1

/* ---- What the node tells us; stubs until the API is wired ---- */

/* One message as it arrives: where it was said, by whom, when, and how far
 * it came. The author is the contact name, or the key prefix when the node
 * does not know the sender. Hops are negative when the message came direct. */
typedef struct {
    const char *channel;
    const char *author;
    int64_t     at;
    const char *text;
    int32_t     hops;
    int32_t     snr_x4; /* the signal in dB times four, as it arrives */
    bool        has_snr;
} message_t;

static const message_t MESSAGES[] = {
    { "#Public", "Alice", 1779999760, "Hey everyone, what's up? Anyone near the station?", 2, 30, true },
    { "#moscow", "Bob", 1779999000, "The repeater on the roof is back up", 1, 37, true },
    { "#Public", "c3d4e5f6", 1779998100, "Hello from Taganrog, the signal is weak here", 3, -20, true },
    { "#test", "Carol", 1779997100, "Testing firmware 1.12, all good so far", -1, 48, true },
    { "#Public", "Dave", 1779996100, "Storm is coming, check your antennas", 2, 19, true },
    { "#moscow", "Alice", 1779994600, "Copy that, see you on the air", 1, 32, true },
    { "#Public", "Bob", 1779992800, "Good morning everyone", -1, 44, true },
};
#define MESSAGE_COUNT COUNT_OF(MESSAGES)

/* One fact about the node: a label in the device language and its value,
 * which is the same everywhere. */
typedef struct {
    int32_t     label;
    const char *value;
} fact_t;

static const char *const NODE_NAME = "MeshCore-01";
static const fact_t      FACTS[] = {
    { STR_FIRMWARE, "1.12" },     { STR_MODEL, "T1000-E" },     { STR_VERSION, "2.5.3" },
    { STR_RADIO, "868.125 MHz" }, { STR_BANDWIDTH, "250 kHz" }, { STR_SPREADING, "9 / 4:5" },
    { STR_TX_POWER, "17 dBm" },   { STR_BATTERY, "4020 mV" },   { STR_STORAGE, "1234 / 1800 KB" },
};
#define FACT_COUNT COUNT_OF(FACTS)

/* ---- Where we are, kept in the session while the app waits in the stack ---- */

static app_nav_t  nav = { .screens = 2 }; /* the messages, then the node */
static int32_t    selected;               /* the chosen message on the list screen */
static int32_t    first;                  /* the top message of the list */
static int32_t    detail;                 /* the message the page shows */
static app_list_t facts = { .count = FACT_COUNT, .selected = -1 };

typedef struct {
    app_nav_t  nav;
    int32_t    selected, first, detail;
    app_list_t facts;
} session_t;
APP_SESSION_FITS(session_t);

void app_on_blur(void)
{
    session_t kept = { nav, selected, first, detail, facts };
    if (!app_session_save(&kept, sizeof kept)) {
        static const char message[] = "Could not save resume state; returning may reset this screen.";
        log_write(HOST_LOG_WARN, message, sizeof message - 1);
    }
}

void app_on_focus(void)
{
    session_t kept;
    if (app_session_load(&kept, sizeof kept)) {
        nav = kept.nav;
        app_nav_check(&nav, 2);
        selected = kept.selected;
        first = kept.first;
        detail = kept.detail;
        facts = kept.facts;
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}

/* ---- Buttons ---- */

void app_on_button(int32_t event)
{
    if (app_nav_button(&nav, event) != APP_NAV_IGNORED) { /* a screen changed or a page closed */
        screen_redraw(REDRAW);
        return;
    }
    if (nav.depth) {
        return; /* the message page: only BACK moves it, and that is above */
    }
    if (nav.screen == 0) {
        if (event == BTN_UP_PRESSED || event == BTN_DOWN_PRESSED) {
            int32_t by = event == BTN_DOWN_PRESSED ? 1 : -1;
            selected = (selected + by + MESSAGE_COUNT) % MESSAGE_COUNT; /* wraps, like the OS lists */
            screen_redraw(REDRAW);
        } else if (event == BTN_OK_PRESSED && MESSAGE_COUNT > 0) {
            detail = selected;
            app_nav_open(&nav, VIEW_MESSAGE);
            screen_redraw(REDRAW);
        }
    } else if (app_list_button(&facts, event) != APP_UI_IGNORED) {
        screen_redraw(REDRAW);
    }
}

void app_on_back(void)
{
    if (app_nav_button(&nav, BTN_BACK_PRESSED) != APP_NAV_IGNORED) {
        screen_redraw(REDRAW);
        return;
    }
    if (nav.screen == 1) {
        app_nav_go(&nav, 0); /* the node page: back to the messages */
        screen_redraw(REDRAW);
    } else {
        screen_leave(); /* the message list: out to the menu */
    }
}

/* ---- Words ---- */

/* The word for a hop count in the device language: one, a few, many. */
static int32_t hops_string(int32_t hops)
{
    int32_t ten = hops % 10, hundred = hops % 100;
    if (ten == 1 && hundred != 11) {
        return STR_HOP_ONE;
    }
    if (ten >= 2 && ten <= 4 && (hundred < 12 || hundred > 14)) {
        return STR_HOP_FEW;
    }
    return STR_HOP_MANY;
}

/* The signal as "7.5", "7.25" or "-5": dB times four, without floats. */
static void snr_text(int32_t snr_x4, char *buf, int32_t size)
{
    app_text_t line;
    app_text_start(&line, buf, size);
    int32_t value = snr_x4 < 0 ? -snr_x4 : snr_x4;
    if (snr_x4 < 0) {
        app_text_add(&line, "-");
    }
    app_text_add_number(&line, value / 4);
    int32_t fraction = (value % 4) * 25;
    if (fraction == 50) {
        app_text_add(&line, ".5");
    } else if (fraction == 25) {
        app_text_add(&line, ".25");
    } else if (fraction == 75) {
        app_text_add(&line, ".75");
    }
}

/* ---- The three screens ---- */

/* The messages: two lines each - the channel and the author with the time,
 * then the text. The chosen message sits on an inverted bar. */
static void draw_chats(void)
{
    int32_t width = gfx_width(), height = gfx_height();
    int32_t top = app_nav_draw_title(&nav, app_string(STR_CHATS), true);
    if (MESSAGE_COUNT == 0) {
        app_draw_centered(width / 2, height / 2, HOST_FONT_MEDIUM, app_string(STR_NO_MESSAGES));
        return;
    }
    int32_t small_h = gfx_font_height(HOST_FONT_SMALL);
    int32_t text_h = gfx_font_height(HOST_FONT_TEXT);
    int32_t row_h = small_h + 4 + text_h + 8;
    int32_t content_top = top + 8;
    int32_t visible = (height - content_top) / row_h;
    if (visible < 1) {
        visible = 1;
    }
    int32_t bar = MESSAGE_COUNT > visible ? 8 : 0; /* a scrolling list gives its right edge away */
    int32_t right = width - MARGIN - bar;
    /* The top message: kept, moved only as far as the chosen one needs to be seen. */
    int32_t last_first = MESSAGE_COUNT > visible ? MESSAGE_COUNT - visible : 0;
    if (selected < first) {
        first = selected;
    } else if (selected >= first + visible) {
        first = selected - visible + 1;
    }
    if (first > last_first) {
        first = last_first;
    }
    if (first < 0) {
        first = 0;
    }

    for (int32_t slot = 0; slot < visible; slot++) {
        int32_t i = first + slot;
        if (i >= MESSAGE_COUNT) {
            break;
        }
        const message_t *m = &MESSAGES[i];
        int32_t          y = content_top + slot * row_h;
        if (i == selected) {
            gfx_set_color(HOST_INK);
            gfx_draw_rect(MARGIN - 8, y - 2, width - 2 * (MARGIN - 8), row_h - 6, HOST_RECT_FILLED);
            gfx_set_color(HOST_PAPER);
        }
        /* One line: the channel and the author, the time at the right edge. */
        char       who[96], time_buf[24], fitted[160];
        app_text_t line;
        app_text_start(&line, who, sizeof who);
        app_text_add(&line, m->channel);
        app_text_add(&line, DOT);
        app_text_add(&line, m->author);
        app_time_text(m->at, HOST_TIME_NEAR, time_buf, sizeof time_buf);
        int32_t time_w = app_text_width(HOST_FONT_SMALL, time_buf);
        int32_t n = gfx_fit_text(HOST_FONT_SMALL, who, app_text_length(who), right - MARGIN - time_w - 14,
                                 fitted, sizeof fitted);
        if (n > 0) {
            gfx_draw_text(MARGIN, y, HOST_FONT_SMALL, fitted, n);
        }
        app_draw_right(right, y, HOST_FONT_SMALL, time_buf);
        /* Two: the message itself, cut with "..." at the edge. */
        n = gfx_fit_text(HOST_FONT_TEXT, m->text, app_text_length(m->text), right - MARGIN, fitted,
                         sizeof fitted);
        if (n > 0) {
            gfx_draw_text(MARGIN, y + small_h + 4, HOST_FONT_TEXT, fitted, n);
        }
        gfx_set_color(HOST_INK);
    }

    if (bar) { /* a thumb where the list is, on the right edge */
        int32_t track_h = visible * row_h;
        int32_t thumb_h = track_h * visible / MESSAGE_COUNT;
        if (thumb_h < 16) {
            thumb_h = 16;
        }
        int32_t span = MESSAGE_COUNT - visible;
        int32_t thumb_y = content_top + (span > 0 ? (track_h - thumb_h) * first / span : 0);
        gfx_draw_rect(width - 6, thumb_y, 3, thumb_h, HOST_RECT_FILLED);
    }
}

/* One message in full: the author above, then where and when it was said and
 * how far it came, then the text as much as fits above the buttons. */
static void draw_detail(void)
{
    const message_t *m = &MESSAGES[detail];
    int32_t          width = gfx_width();
    int32_t          top = app_nav_draw_title(&nav, m->author, false);
    char             meta[192], part[32];
    app_text_t       line;
    app_text_start(&line, meta, sizeof meta);
    app_text_add(&line, m->channel);
    app_text_add(&line, DOT);
    app_time_text(m->at, HOST_TIME_DATE, part, sizeof part);
    app_text_add(&line, part);
    app_text_add(&line, " ");
    app_time_text(m->at, HOST_TIME_CLOCK, part, sizeof part);
    app_text_add(&line, part);
    app_text_add(&line, DOT);
    if (m->hops < 0) {
        app_text_add(&line, app_string(STR_DIRECT));
    } else {
        app_text_add_number(&line, m->hops);
        app_text_add(&line, " ");
        app_text_add(&line, app_string(hops_string(m->hops)));
    }
    if (m->has_snr) {
        app_text_add(&line, DOT);
        app_text_add(&line, "SNR ");
        snr_text(m->snr_x4, part, sizeof part);
        app_text_add(&line, part);
        app_text_add(&line, " ");
        app_text_add(&line, app_string(STR_DECIBEL));
    }
    ui_draw_text(MARGIN, top, HOST_UI_CAPTION, meta, app_text_length(meta), width - 2 * MARGIN);
    int32_t body_top = top + ui_text_height(HOST_UI_CAPTION) + 10;
    int32_t room = gfx_height() - HOST_UI_ACTIONS_HEIGHT - 8 - body_top;
    int32_t lines = room / ui_text_height(HOST_UI_TEXT);
    if (lines > HOST_UI_LINES_MAX) {
        lines = HOST_UI_LINES_MAX;
    }
    if (lines < 1) {
        lines = 1;
    }
    ui_draw_text_lines(MARGIN, body_top, HOST_UI_TEXT, m->text, app_text_length(m->text), width - 2 * MARGIN,
                       lines);
    app_draw_actions(NULL, app_string(STR_BACK));
}

/* The node: what it is, how it hears, and what is left of it. */
static void draw_node(void)
{
    int32_t top = app_nav_draw_title(&nav, NODE_NAME, true);
    facts.top = top;
    facts.height = 0; /* to the bottom */
    int32_t first_row = app_list_first(&facts);
    int32_t visible = ui_list_visible(&facts);
    for (int32_t i = first_row; i < first_row + visible && i < FACT_COUNT; i++) {
        const char *label = app_string(FACTS[i].label);
        ui_draw_list_row(&facts, i, label, app_text_length(label), FACTS[i].value,
                         app_text_length(FACTS[i].value), HOST_ICON_NONE);
    }
}

void app_on_draw(void)
{
    if (nav.depth) {
        draw_detail();
    } else if (nav.screen == 0) {
        draw_chats();
    } else {
        draw_node();
    }
}
