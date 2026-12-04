/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GrakovNe
 *
 * A passive watch of MeshCore chats: the messages the node hears, newest
 * first, each with its channel and its author. OK opens a message; long UP
 * and DOWN switch between the messages and the node's state; long OK chooses
 * the chats to watch; BACK leaves a page, then the node page, and out of the
 * app from the message list. The messages and the node facts below are stubs
 * until the node answers.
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
#define VIEW_INCLUDED   2
#define CHATS_MAX       8
#define LINES_MAX       8
#define LINE_BYTES      104

/* ---- What the node tells us; stubs until the API is wired ---- */

/* One message as it arrives: where it was said, by whom, when, and how far
 * it came. The author is the contact name, or the key prefix when the node
 * does not know the sender. Hops are negative when the message came direct.
 * A channel whose name begins with "#" is a hashtag channel, not a plain one. */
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
static const char *const NODE_NAME = "MeshCore-01";
typedef struct {
    int32_t     label;
    const char *value;
} fact_t;
static const fact_t FACTS[] = {
    { STR_FIRMWARE, "1.12" },     { STR_MODEL, "T1000-E" },     { STR_VERSION, "2.5.3" },
    { STR_RADIO, "868.125 MHz" }, { STR_BANDWIDTH, "250 kHz" }, { STR_SPREADING, "9 / 4:5" },
    { STR_TX_POWER, "17 dBm" },   { STR_BATTERY, "4020 mV" },   { STR_STORAGE, "1234 / 1800 KB" },
};
#define FACT_COUNT COUNT_OF(FACTS)

/* ---- Where we are, kept in the session while the app waits in the stack ---- */

static app_nav_t   nav = { .screens = 2 }; /* the messages, then the node */
static int32_t     selected;               /* the chosen message on the list screen */
static int32_t     first;                  /* the top message of the list */
static int32_t     detail;                 /* the message the page shows */
static int32_t     included_mask;          /* the chats marked to watch; none: all of them */
static app_list_t  included = { .count = 0, .selected = -1 };
static const char *chat_names[CHATS_MAX];
static int32_t     chat_count;
static app_list_t  facts = { .count = FACT_COUNT, .selected = -1 };

typedef struct {
    app_nav_t  nav;
    int32_t    selected, first, detail, included_mask;
    app_list_t included, facts;
} session_t;
APP_SESSION_FITS(session_t);

void app_on_load(void)
{
    chat_count = 0; /* the chats the messages come from, in order of first hearing */
    for (int32_t i = 0; i < MESSAGE_COUNT && chat_count < CHATS_MAX; i++) {
        bool seen = false;
        for (int32_t c = 0; c < chat_count; c++) {
            seen = seen || chat_names[c] == MESSAGES[i].channel;
        }
        if (!seen) {
            chat_names[chat_count++] = MESSAGES[i].channel;
        }
    }
    included.count = chat_count;
}

void app_on_blur(void)
{
    session_t kept = { nav, selected, first, detail, included_mask, included, facts };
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
        included_mask = kept.included_mask;
        included = kept.included;
        facts = kept.facts;
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}

/* ---- Which messages are shown ---- */

static int32_t chat_of(const char *channel)
{
    for (int32_t c = 0; c < chat_count; c++) {
        if (chat_names[c] == channel) {
            return c;
        }
    }
    return -1;
}

static bool watched(const message_t *m)
{
    if (included_mask == 0) {
        return true; /* nothing marked: everything is shown */
    }
    int32_t c = chat_of(m->channel);
    return c >= 0 && (included_mask & (1 << c)) != 0;
}

static int32_t shown_count(void)
{
    int32_t n = 0;
    for (int32_t i = 0; i < MESSAGE_COUNT; i++) {
        n += watched(&MESSAGES[i]) ? 1 : 0;
    }
    return n;
}

/* The message at place `k` of the shown ones, or -1 past the end. */
static int32_t shown_at(int32_t k)
{
    int32_t n = 0;
    for (int32_t i = 0; i < MESSAGE_COUNT; i++) {
        if (watched(&MESSAGES[i])) {
            if (n == k) {
                return i;
            }
            n++;
        }
    }
    return -1;
}

/* ---- Buttons ---- */

void app_on_button(int32_t event)
{
    if (app_nav_button(&nav, event) != APP_NAV_IGNORED) { /* a screen changed or a page closed */
        screen_redraw(REDRAW);
        return;
    }
    if (app_nav_view(&nav) == VIEW_INCLUDED) {
        if (event == BTN_OK_PRESSED && included.selected >= 0 && included.selected < chat_count) {
            included_mask ^= 1 << included.selected;
            screen_redraw(REDRAW);
        } else if (app_list_button(&included, event) != APP_UI_IGNORED) {
            screen_redraw(REDRAW);
        }
        return;
    }
    if (nav.depth) {
        return; /* the message page: only BACK moves it, and that is above */
    }
    if (nav.screen == 0) {
        int32_t shown = shown_count();
        if (event == BTN_UP_PRESSED || event == BTN_DOWN_PRESSED) {
            int32_t by = event == BTN_DOWN_PRESSED ? 1 : -1;
            selected = shown > 0 ? (selected + by + shown) % shown : 0; /* wraps, like the OS lists */
            screen_redraw(REDRAW);
        } else if (event == BTN_OK_PRESSED && shown > 0) {
            detail = shown_at(selected);
            app_nav_open(&nav, VIEW_MESSAGE);
            screen_redraw(REDRAW);
        } else if (event == BTN_OK_LONG_PRESSED) {
            app_nav_open(&nav, VIEW_INCLUDED);
            if (included.count > 0 && (included.selected < 0 || included.selected >= included.count)) {
                included.selected = 0; /* a list without a selection would only scroll */
            }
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

/* ---- The screens ---- */

/* The messages: two small lines each - the channel and the author with the
 * time, then the text, cut with "..." at the edge. The chosen message sits
 * on an inverted bar. */
static void draw_chats(void)
{
    int32_t width = gfx_width(), height = gfx_height();
    int32_t top = app_nav_draw_title(&nav, app_string(STR_TITLE), false);
    int32_t shown = shown_count();
    if (shown == 0) {
        app_draw_centered(width / 2, height / 2, HOST_FONT_MEDIUM, app_string(STR_NO_MESSAGES));
        return;
    }
    int32_t line_h = gfx_font_height(HOST_FONT_SMALL);
    int32_t row_h = 2 * line_h + 3 + 7;
    int32_t content_top = top + 8;
    int32_t visible = (height - content_top) / row_h;
    if (visible < 1) {
        visible = 1;
    }
    int32_t bar = shown > visible ? 8 : 0; /* a scrolling list gives its right edge away */
    int32_t right = width - MARGIN - bar;
    /* The top message: kept, moved only as far as the chosen one needs to be seen. */
    int32_t last_first = shown > visible ? shown - visible : 0;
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
        int32_t k = first + slot;
        if (k >= shown) {
            break;
        }
        const message_t *m = &MESSAGES[shown_at(k)];
        int32_t          y = content_top + slot * row_h;
        if (k == selected) {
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
        /* Two: the message itself, in the same small size. */
        n = gfx_fit_text(HOST_FONT_SMALL, m->text, app_text_length(m->text), right - MARGIN, fitted,
                         sizeof fitted);
        if (n > 0) {
            gfx_draw_text(MARGIN, y + line_h + 3, HOST_FONT_SMALL, fitted, n);
        }
        gfx_set_color(HOST_INK);
    }

    if (bar) { /* a thumb where the list is, on the right edge */
        int32_t track_h = visible * row_h;
        int32_t thumb_h = track_h * visible / shown;
        if (thumb_h < 16) {
            thumb_h = 16;
        }
        int32_t span = shown - visible;
        int32_t thumb_y = content_top + (span > 0 ? (track_h - thumb_h) * first / span : 0);
        gfx_draw_rect(width - 6, thumb_y, 3, thumb_h, HOST_RECT_FILLED);
    }
}

/* The largest number of characters from `start` that fit in `width`, cut
 * between characters. */
static int32_t fit_prefix(const char *text, int32_t start, int32_t len, int32_t width)
{
    int32_t lo = 0, hi = len - start;
    while (lo < hi) {
        int32_t mid = (lo + hi + 1) / 2;
        if (ui_text_width(HOST_UI_TEXT, text + start, mid) <= width) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    while (lo > 0 && ((unsigned char)text[start + lo] & 0xC0) == 0x80) {
        lo--;
    }
    return lo;
}

/* The message in full, in the style of the MeshCore chat: the sender with a
 * colon above, then the text centred on the surface; where and when it was
 * said and how far it came in a small line under the sender. */
static void draw_detail(void)
{
    const message_t *m = &MESSAGES[detail];
    int32_t          width = gfx_width();
    char             sender[80];
    app_text_t       built;
    app_text_start(&built, sender, sizeof sender);
    app_text_add(&built, m->author);
    app_text_add(&built, ":");
    int32_t top = app_nav_draw_title(&nav, sender, false);

    char meta[192], part[32];
    app_text_start(&built, meta, sizeof meta);
    app_text_add(&built, m->channel);
    app_text_add(&built, DOT);
    app_time_text(m->at, HOST_TIME_DATE, part, sizeof part);
    app_text_add(&built, part);
    app_text_add(&built, " ");
    app_time_text(m->at, HOST_TIME_CLOCK, part, sizeof part);
    app_text_add(&built, part);
    app_text_add(&built, DOT);
    if (m->hops < 0) {
        app_text_add(&built, app_string(STR_DIRECT));
    } else {
        app_text_add_number(&built, m->hops);
        app_text_add(&built, " ");
        app_text_add(&built, app_string(hops_string(m->hops)));
    }
    if (m->has_snr) {
        app_text_add(&built, DOT);
        app_text_add(&built, "SNR ");
        snr_text(m->snr_x4, part, sizeof part);
        app_text_add(&built, part);
        app_text_add(&built, " ");
        app_text_add(&built, app_string(STR_DECIBEL));
    }
    ui_draw_text(MARGIN, top, HOST_UI_CAPTION, meta, app_text_length(meta), width - 2 * MARGIN);

    /* The text: wrapped at the margins, each line centred, the block centred
     * between the small line and the buttons. */
    int32_t line_h = ui_text_height(HOST_UI_TEXT);
    int32_t body_top = top + ui_text_height(HOST_UI_CAPTION) + 6;
    int32_t body_bottom = gfx_height() - HOST_UI_ACTIONS_HEIGHT - 8;
    int32_t max_lines = (body_bottom - body_top) / line_h;
    if (max_lines < 1) {
        max_lines = 1;
    }
    if (max_lines > LINES_MAX) {
        max_lines = LINES_MAX;
    }
    int32_t wrap_width = width - 2 * MARGIN;
    char    lines[LINES_MAX][LINE_BYTES];
    int32_t count = 0;
    int32_t at = 0;
    int32_t len = app_text_length(m->text);
    while (at < len && count < max_lines) {
        int32_t room = len - at;
        int32_t take = fit_prefix(m->text, at, len, wrap_width);
        if (take < room) { /* a space to break at, when there is one */
            for (int32_t i = take - 1; i > 0; i--) {
                if (m->text[at + i] == ' ') {
                    take = i;
                    break;
                }
            }
        }
        if (take == 0) {
            take = fit_prefix(m->text, at, len, wrap_width); /* a word longer than the line */
            if (take == 0) {
                break;
            }
        }
        int32_t copy = take < LINE_BYTES - 1 ? take : LINE_BYTES - 1;
        for (int32_t i = 0; i < copy; i++) {
            lines[count][i] = m->text[at + i];
        }
        lines[count][copy] = '\0';
        count++;
        at += take;
        while (at < len && m->text[at] == ' ') {
            at++;
        }
        if (at < len && count == max_lines) { /* what is left is cut with dots */
            count--;
            char   *last = lines[count];
            int32_t last_len = app_text_length(last);
            int32_t dots_w = ui_text_width(HOST_UI_TEXT, "...", 3);
            if (last_len + 3 < LINE_BYTES &&
                ui_text_width(HOST_UI_TEXT, last, last_len) + dots_w <= wrap_width) {
                last[last_len] = '.';
                last[last_len + 1] = '.';
                last[last_len + 2] = '.';
                last[last_len + 3] = '\0';
            }
            at = len;
        }
    }
    int32_t block = count * line_h;
    int32_t y = body_top + (body_bottom - body_top - block) / 2;
    for (int32_t i = 0; i < count; i++) {
        app_draw_centered(width / 2, y, HOST_FONT_TEXT, lines[i]);
        y += line_h;
    }
    app_draw_actions(NULL, app_string(STR_BACK));
}

/* The chats to watch: a mark on the ones chosen, none marked: all of them. */
static void draw_included(void)
{
    int32_t top = app_nav_draw_title(&nav, app_string(STR_INCLUDED), false);
    included.top = top;
    included.height = 0; /* to the bottom */
    int32_t first_row = app_list_first(&included);
    int32_t visible = ui_list_visible(&included);
    for (int32_t i = first_row; i < first_row + visible && i < chat_count; i++) {
        ui_draw_list_row(&included, i, chat_names[i], app_text_length(chat_names[i]), NULL, 0,
                         (included_mask & (1 << i)) != 0 ? HOST_ICON_CHECK : HOST_ICON_NONE);
    }
}

/* The node: what it is, how it hears, and what is left of it. */
static void draw_node(void)
{
    int32_t top = app_nav_draw_title(&nav, NODE_NAME, false);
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
    int32_t view = app_nav_view(&nav);
    if (view == VIEW_MESSAGE) {
        draw_detail();
    } else if (view == VIEW_INCLUDED) {
        draw_included();
    } else if (nav.screen == 0) {
        draw_chats();
    } else {
        draw_node();
    }
}
