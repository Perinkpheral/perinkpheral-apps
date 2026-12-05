/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GrakovNe
 *
 * A passive watch of MeshCore chats: the messages the node hears, newest
 * first, each with its channel and its text. OK opens a message; long UP
 * and DOWN switch between the messages and the node's state; BACK leaves a
 * page, then the node page, and out of the app from the message list. Which
 * chats are watched is a setting, kept on the device's web page; with none
 * marked, all of them are shown.
 *
 * The node is a MeshCore companion radio on the local network, reached with
 * one raw_tcp_send() exchange per refresh: all the framed commands go out in
 * one write and the framed answers come back in the same exchange. The
 * companion protocol frames every packet: 0x3E, a uint16 little-endian
 * length and the payload when the node talks, 0x3C and a length when the app
 * does (docs/decisions/0014-tcp-exchange.md in perinkpheral-os).
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The application is linked without a C library; the OS provides these. */
void *memcpy(void *to, const void *from, size_t count);
void *memmove(void *to, const void *from, size_t count);
void *memset(void *to, int value, size_t count);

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
#define SLASH           " / "        /* between a channel and its sender */
#define VIEW_MESSAGE    1
#define MSG_MAX         8 /* the messages kept for the list, newest first */
#define CHATS_MAX       8 /* the chats the watch setting may mark */
#define MSG_ASK         8 /* GET_MESSAGE commands in one exchange */
#define CH_MAX          8 /* the channel slots asked for and cached */
#define LINES_MAX       8
#define LINE_BYTES      104
#define WATCH_BYTES     256
#define SENDER_GAP      18 /* the air between the top of the page and the sender */
#define BODY_GAP        10 /* between the sender and the centred text */
#define QUIET_MS        400
#define LISTEN_MS       3000
#define RX_CAP          8192 /* the bytes one exchange may bring, kept to parse */
#define REQUEST_NODE    HOST_REQUEST_FIRST
#define ANSWER_KEY      "rx" /* the last answer, kept in the store */
#define ANSWER_VERSION  1    /* the shape of the kept answer below */
#define ANSWER_BYTES    992  /* the answer bytes that fit the store with its header */

/* The companion protocol codes this app uses, from the MeshCore docs. */
#define CMD_APP_START       0x01
#define CMD_GET_MESSAGE     0x0A
#define CMD_DEVICE_QUERY    0x16
#define CMD_BATTERY         0x14
#define CMD_GET_CHANNEL     0x1F
#define RESP_SELF_INFO      0x05
#define RESP_BATTERY        0x0C
#define RESP_DEVICE_INFO    0x0D
#define RESP_CHANNEL_MSG    0x08
#define RESP_CHANNEL_INFO   0x12
#define RESP_CHANNEL_MSG_V3 0x11
#define RESP_CONTACT_MSG    0x07
#define RESP_CONTACT_MSG_V3 0x10
#define FRAME_MARK          0x3E /* the node frames its packets with this byte */
#define FRAME_MAX           300  /* no companion frame is longer than this */

/* ---- What the node tells us ---- */

/* One message as it arrives: where it was said, when, and how far it came.
 * A channel message has no sender field on the air; a private message
 * carries the key prefix of its sender, and its channel is empty. Hops are
 * negative when the message came direct. */
typedef struct {
    int32_t channel_idx; /* the slot it arrived on, -1 for a private message */
    int32_t hops;
    int32_t snr_x4; /* the signal in dB times four, as it arrives */
    bool    has_snr;
    int64_t at;
    char    channel[20];
    char    author[14];
    char    text[168];
} message_t;

static message_t messages[MSG_MAX]; /* newest first */
static int32_t   message_count;

static char channels[CH_MAX][20]; /* the names as the node knows them */

/* The node facts, filled by the exchange; "-" until the node answers. */
static char node_name[40];
static char fact_firmware[13] = "-";
static char fact_model[41] = "-";
static char fact_version[21] = "-";
static char fact_radio[16] = "-";
static char fact_bandwidth[16] = "-";
static char fact_spreading[12] = "-";
static char fact_tx_power[12] = "-";
static char fact_battery[12] = "-";
static char fact_storage[24] = "-";

typedef struct {
    int32_t label;
    char   *value; /* one of the fact buffers below */
} fact_t;
static const fact_t FACTS[] = {
    { STR_FIRMWARE, fact_firmware }, { STR_MODEL, fact_model },         { STR_VERSION, fact_version },
    { STR_RADIO, fact_radio },       { STR_BANDWIDTH, fact_bandwidth }, { STR_SPREADING, fact_spreading },
    { STR_TX_POWER, fact_tx_power }, { STR_BATTERY, fact_battery },     { STR_STORAGE, fact_storage },
};
#define FACT_COUNT COUNT_OF(FACTS)

/* ---- Where we are, kept in the session while the app waits in the stack ---- */

static app_nav_t  nav = { .screens = 2 }; /* the messages, then the node */
static int32_t    selected;               /* the chosen message on the list screen */
static int32_t    first;                  /* the top message of the list */
static int32_t    detail;                 /* the message the page shows */
static app_list_t facts = { .count = FACT_COUNT, .selected = -1 };

/* The chats marked to watch, as the setting gives them: names cut from one
 * buffer at its newlines. None marked: everything is shown. */
static char        watch_buf[WATCH_BYTES];
static const char *watch_names[CHATS_MAX];
static int32_t     watch_count;

typedef struct {
    app_nav_t  nav;
    int32_t    selected, first, detail;
    app_list_t facts;
} session_t;
APP_SESSION_FITS(session_t);

static void restore_answer(void); /* the last answer from the store, parsed again */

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
    /* The setting is read again on every focus: the web page may change it. */
    watch_count = 0;
    int32_t len = app_setting("included", watch_buf, sizeof watch_buf);
    for (int32_t i = 0; i < len && watch_count < CHATS_MAX;) {
        int32_t j = i;
        while (j < len && watch_buf[j] != '\n') {
            j++;
        }
        watch_buf[j] = '\0';
        if (j > i) {
            watch_names[watch_count++] = &watch_buf[i];
        }
        i = j + 1;
    }
    restore_answer();
    if (app_nav_view(&nav) == VIEW_MESSAGE && message_count == 0) {
        app_nav_go(&nav, 0); /* a message was open but none came back: the list stands */
    }
    screen_redraw(HOST_REDRAW_NORMAL);
    poll_run(0); /* ask the node now, and not only at the poll's pace */
}

/* ---- Which messages are shown ---- */

static bool watched(const message_t *m)
{
    if (watch_count == 0) {
        return true; /* nothing marked: everything is shown */
    }
    for (int32_t c = 0; c < watch_count; c++) {
        int32_t w = 0;
        while (watch_names[c][w] != '\0' && m->channel[w] != '\0' && watch_names[c][w] == m->channel[w]) {
            w++;
        }
        if (watch_names[c][w] == '\0' && m->channel[w] == '\0') {
            return true;
        }
    }
    return false;
}

static int32_t shown_count(void)
{
    int32_t n = 0;
    for (int32_t i = 0; i < message_count; i++) {
        n += watched(&messages[i]) ? 1 : 0;
    }
    return n;
}

/* The message at place `k` of the shown ones. */
static int32_t shown_at(int32_t k)
{
    int32_t n = 0;
    for (int32_t i = 0; i < message_count; i++) {
        if (watched(&messages[i])) {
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

/* ---- Reading the node ---- */

/* A field of a frame, cut at its first NUL and never between two bytes of
 * one character. */
static void copy_field(char *dst, int32_t size, const uint8_t *src, int32_t max)
{
    int32_t i = 0;
    while (i < max && i < size - 1 && src[i] != '\0') {
        i++;
    }
    while (i > 0 && ((src[i] & 0xC0) == 0x80)) {
        i--;
    }
    memcpy(dst, src, (size_t)i);
    dst[i] = '\0';
}

/* A value stored in thousandths, shown with three decimals and a unit. */
static void fmt_thousandths(char *buf, int32_t size, uint32_t raw, const char *unit)
{
    app_text_t line;
    app_text_start(&line, buf, size);
    app_text_add_number(&line, raw / 1000);
    uint32_t frac = raw % 1000;
    app_text_add(&line, ".");
    if (frac < 100) {
        app_text_add(&line, "0");
    }
    if (frac < 10) {
        app_text_add(&line, "0");
    }
    app_text_add_number(&line, frac);
    app_text_add(&line, " ");
    app_text_add(&line, unit);
}

static void fmt_number_unit(char *buf, int32_t size, int32_t value, const char *unit)
{
    app_text_t line;
    app_text_start(&line, buf, size);
    app_text_add_number(&line, value);
    app_text_add(&line, " ");
    app_text_add(&line, unit);
}

static void hex_prefix(char *dst, const uint8_t *src)
{
    static const char digits[] = "0123456789abcdef";
    for (int32_t i = 0; i < 6; i++) {
        dst[2 * i] = digits[src[i] >> 4];
        dst[2 * i + 1] = digits[src[i] & 0x0F];
    }
    dst[12] = '\0';
}

/* The bytes left of a frame, one step at a time, every read bounded. */
typedef struct {
    const uint8_t *p;
    int32_t        left;
} frame_t;

static bool take_u8(frame_t *f, uint8_t *out)
{
    if (f->left < 1) {
        return false;
    }
    *out = *f->p++;
    f->left--;
    return true;
}

static bool take_u32(frame_t *f, uint32_t *out)
{
    if (f->left < 4) {
        return false;
    }
    *out = (uint32_t)f->p[0] | ((uint32_t)f->p[1] << 8) | ((uint32_t)f->p[2] << 16) |
           ((uint32_t)f->p[3] << 24);
    f->p += 4;
    f->left -= 4;
    return true;
}

static bool take_bytes(frame_t *f, int32_t n)
{
    if (f->left < n) {
        return false;
    }
    f->p += n;
    f->left -= n;
    return true;
}

/* The same, keeping the bytes: the key of a private message is read, not passed over. */
static bool take_into(uint8_t *out, frame_t *f, int32_t n)
{
    if (!take_bytes(f, n)) {
        return false;
    }
    memcpy(out, f->p - n, (size_t)n);
    return true;
}

/* The path byte of a received frame: 0xFF is a direct arrival, otherwise the
 * low six bits are the hop count the packet travelled through. */
static int32_t hops_of(uint8_t path_len)
{
    return path_len == 0xFF ? -1 : (int32_t)(path_len & 0x3F);
}

/* Two strings are the same when they end together. */
static bool same_text(const char *a, const char *b)
{
    int32_t i = 0;
    while (a[i] != '\0' && a[i] == b[i]) {
        i++;
    }
    return a[i] == '\0' && b[i] == '\0';
}

/* Two kept messages are the same when every field they carry is the same;
 * the OS gives no memcmp, so the texts are walked a character at a time. */
static bool same_message(const message_t *a, const message_t *b)
{
    return a->channel_idx == b->channel_idx && a->hops == b->hops && a->snr_x4 == b->snr_x4 &&
           a->has_snr == b->has_snr && a->at == b->at && same_text(a->channel, b->channel) &&
           same_text(a->author, b->author) && same_text(a->text, b->text);
}

static void add_message(const message_t *m)
{
    for (int32_t i = 0; i < message_count; i++) {
        if (same_message(m, &messages[i])) {
            return; /* the node answered the same message twice: the list keeps it once */
        }
    }
    int32_t shift = message_count < MSG_MAX ? message_count : MSG_MAX - 1;
    if (message_count < MSG_MAX) {
        message_count++;
    }
    memmove(&messages[1], &messages[0], (size_t)shift * sizeof messages[0]);
    messages[0] = *m;
}

static void handle_self_info(frame_t *f)
{
    uint8_t  byte;
    uint32_t raw;
    if (!take_u8(f, &byte) || !take_u8(f, &byte) || !take_u8(f, &byte)) { /* adv, tx, max tx */
        return;
    }
    fmt_number_unit(fact_tx_power, sizeof fact_tx_power, byte, "dBm");
    uint8_t key[32];
    if (!take_bytes(f, (int32_t)sizeof key)) {
        return;
    }
    take_u32(f, &raw); /* latitude */
    take_u32(f, &raw); /* longitude */
    take_u8(f, &byte); /* multi acks */
    take_u8(f, &byte); /* location policy */
    take_u8(f, &byte); /* telemetry mode */
    take_u8(f, &byte); /* manual add contacts */
    if (!take_u32(f, &raw)) {
        return;
    }
    fmt_thousandths(fact_radio, sizeof fact_radio, raw, "MHz");
    take_u32(f, &raw);
    fmt_thousandths(fact_bandwidth, sizeof fact_bandwidth, raw, "kHz");
    if (!take_u8(f, &byte)) { /* the spreading factor */
        return;
    }
    app_text_t line;
    app_text_start(&line, fact_spreading, sizeof fact_spreading);
    app_text_add_number(&line, byte);
    app_text_add(&line, " / ");
    if (!take_u8(f, &byte)) { /* the coding rate */
        return;
    }
    if (byte >= 5 && byte <= 8) {
        app_text_add(&line, "4:");
        app_text_add_number(&line, byte);
    } else {
        app_text_add_number(&line, byte);
    }
    copy_field(node_name, sizeof node_name, f->p, f->left);
}

static void handle_device_info(frame_t *f)
{
    uint8_t  fw, byte;
    uint32_t pin;
    if (!take_u8(f, &fw) || fw < 3) {
        return;
    }
    take_u8(f, &byte); /* max contacts */
    take_u8(f, &byte); /* max channels */
    if (!take_u32(f, &pin)) {
        return;
    }
    if (f->left < 72) { /* the build, the model and the version, 12, 40 and 20 bytes */
        return;
    }
    copy_field(fact_firmware, sizeof fact_firmware, f->p, 12);
    f->p += 12;
    f->left -= 12;
    copy_field(fact_model, sizeof fact_model, f->p, 40);
    f->p += 40;
    f->left -= 40;
    copy_field(fact_version, sizeof fact_version, f->p, 20);
}

static void handle_battery(frame_t *f)
{
    uint8_t  lo, hi;
    uint32_t used, total;
    if (!take_u8(f, &lo) || !take_u8(f, &hi) || !take_u32(f, &used) || !take_u32(f, &total)) {
        return;
    }
    fmt_number_unit(fact_battery, sizeof fact_battery, (int32_t)(lo | (hi << 8)), "mV");
    app_text_t line;
    app_text_start(&line, fact_storage, sizeof fact_storage);
    app_text_add_number(&line, (int32_t)used);
    app_text_add(&line, " / ");
    app_text_add_number(&line, (int32_t)total);
    app_text_add(&line, " KB");
}

static void handle_channel_info(frame_t *f)
{
    uint8_t idx;
    if (!take_u8(f, &idx) || idx >= CH_MAX || f->left < 32) {
        return;
    }
    copy_field(channels[idx], sizeof channels[idx], f->p, 32);
}

/* A channel name the node has not filled in is shown by its slot. */
static void name_channel(char *dst, int32_t size, int32_t idx)
{
    if (idx >= 0 && idx < CH_MAX && channels[idx][0] != '\0') {
        copy_field(dst, size, (const uint8_t *)channels[idx], (int32_t)sizeof channels[0]);
        return;
    }
    app_text_t line;
    app_text_start(&line, dst, size);
    app_text_add(&line, "ch ");
    app_text_add_number(&line, idx);
}

static void handle_channel_message(frame_t *f, bool v3)
{
    uint8_t  snr = 0, path, txt, idx;
    uint32_t stamp = 0;
    if (v3 && (!take_u8(f, &snr) || !take_bytes(f, 2))) { /* the signal and the reserved bytes */
        return;
    }
    if (!take_u8(f, &idx) || !take_u8(f, &path) || !take_u8(f, &txt) || !take_u32(f, &stamp)) {
        return;
    }
    message_t m;
    memset(&m, 0, sizeof m);
    m.channel_idx = idx;
    m.hops = hops_of(path);
    m.has_snr = v3;
    m.snr_x4 = (int8_t)snr;
    m.at = (int64_t)stamp;
    name_channel(m.channel, sizeof m.channel, idx);
    copy_field(m.text, sizeof m.text, f->p, f->left);
    add_message(&m);
}

static void handle_contact_message(frame_t *f, bool v3)
{
    uint8_t  snr = 0, path, txt, key[6];
    uint32_t stamp = 0;
    if (v3 && (!take_u8(f, &snr) || !take_bytes(f, 2))) {
        return;
    }
    if (!take_into(key, f, (int32_t)sizeof key) || !take_u8(f, &path) || !take_u8(f, &txt) ||
        !take_u32(f, &stamp)) {
        return;
    }
    if (txt == 2 && !take_bytes(f, 4)) { /* the signature of a signed message */
        return;
    }
    message_t m;
    memset(&m, 0, sizeof m);
    m.channel_idx = -1;
    m.hops = hops_of(path);
    m.has_snr = v3;
    m.snr_x4 = (int8_t)snr;
    m.at = (int64_t)stamp;
    hex_prefix(m.author, key);
    copy_field(m.text, sizeof m.text, f->p, f->left);
    add_message(&m);
}

static void handle_frame(const uint8_t *frame, int32_t len)
{
    frame_t f = { frame + 1, len - 1 };
    switch (frame[0]) {
    case RESP_SELF_INFO:
        handle_self_info(&f);
        break;
    case RESP_DEVICE_INFO:
        handle_device_info(&f);
        break;
    case RESP_BATTERY:
        handle_battery(&f);
        break;
    case RESP_CHANNEL_INFO:
        handle_channel_info(&f);
        break;
    case RESP_CHANNEL_MSG:
        handle_channel_message(&f, false);
        break;
    case RESP_CHANNEL_MSG_V3:
        handle_channel_message(&f, true);
        break;
    case RESP_CONTACT_MSG:
        handle_contact_message(&f, false);
        break;
    case RESP_CONTACT_MSG_V3:
        handle_contact_message(&f, true);
        break;
    default: /* NO_MORE_MSGS, MESSAGES_WAITING, RF log, OK: nothing to keep */
        break;
    }
}

/* ---- The exchange ---- */

static uint8_t tx_request[512];

/* One command in its frame, the way the node expects it on the wire. */
static int32_t wrap(uint8_t *buf, int32_t cap, const uint8_t *frame, int32_t len)
{
    if (3 + len > cap) {
        return 0;
    }
    buf[0] = 0x3C;
    buf[1] = (uint8_t)(len & 0xFF);
    buf[2] = (uint8_t)(len >> 8);
    memcpy(buf + 3, frame, (size_t)len);
    return 3 + len;
}

static int32_t build_request(void)
{
    uint8_t frame[32];
    int32_t n = 0;
    frame[0] = CMD_APP_START;
    memset(frame + 1, 0, 7);
    memcpy(frame + 8, "perinkpheral", 11);
    n += wrap(tx_request + n, (int32_t)sizeof tx_request - n, frame, 19);
    frame[0] = CMD_DEVICE_QUERY;
    frame[1] = 3;
    n += wrap(tx_request + n, (int32_t)sizeof tx_request - n, frame, 2);
    for (int32_t i = 0; i < CH_MAX; i++) {
        frame[0] = CMD_GET_CHANNEL;
        frame[1] = (uint8_t)i;
        n += wrap(tx_request + n, (int32_t)sizeof tx_request - n, frame, 2);
    }
    for (int32_t k = 0; k < MSG_ASK; k++) {
        frame[0] = CMD_GET_MESSAGE;
        n += wrap(tx_request + n, (int32_t)sizeof tx_request - n, frame, 1);
    }
    frame[0] = CMD_BATTERY;
    n += wrap(tx_request + n, (int32_t)sizeof tx_request - n, frame, 1);
    return n;
}

static void request_exchange(void)
{
    static const char address[] = "{{node}}";
    raw_tcp_send(REQUEST_NODE, address, (int32_t)sizeof address - 1, tx_request, build_request(), QUIET_MS,
                 LISTEN_MS);
}

static uint8_t rx[RX_CAP];
static int32_t rx_length;

/* The frames the kept answer is made of: the ones the app acts on. The node
 * also pushes advertisements and radio logs between its answers; they change
 * no screen, so they are left out of the kept answer to leave it room. */
static bool frame_is_kept(uint8_t op)
{
    return op == RESP_SELF_INFO || op == RESP_BATTERY || op == RESP_DEVICE_INFO || op == RESP_CHANNEL_MSG ||
           op == RESP_CHANNEL_INFO || op == RESP_CHANNEL_MSG_V3 || op == RESP_CONTACT_MSG ||
           op == RESP_CONTACT_MSG_V3;
}

/* The framed answers as they lie in one buffer: every frame the mark opens,
 * held to its length, and past that nothing is kept. When `keep` is given,
 * the frames the app acts on are copied into it, framed as they arrived and
 * whole: what no longer fits is left out and `cut` is raised. */
static void parse_answer(const uint8_t *bytes, int32_t length, uint8_t *keep, int32_t *kept, int32_t keep_cap,
                         bool *cut)
{
    int32_t pos = 0;
    while (pos + 3 <= length) {
        if (bytes[pos] != FRAME_MARK) {
            pos++;
            continue;
        }
        int32_t len = (int32_t)(bytes[pos + 1] | (bytes[pos + 2] << 8));
        if (len > FRAME_MAX) {
            pos++;
            continue;
        }
        if (pos + 3 + len > length) {
            break; /* the answer was cut: the rest is lost with it */
        }
        if (keep != NULL && frame_is_kept(bytes[pos + 3])) {
            if (3 + len <= keep_cap - *kept) {
                keep[(*kept)++] = FRAME_MARK;
                keep[(*kept)++] = (uint8_t)len;
                keep[(*kept)++] = (uint8_t)((uint32_t)len >> 8);
                memcpy(keep + *kept, bytes + pos + 3, (size_t)len);
                *kept += len;
            } else {
                *cut = true;
            }
        }
        handle_frame(bytes + pos + 3, len);
        pos += 3 + len;
    }
}

/* The last answer as the store keeps it: the frames the app acts on, framed
 * as they arrived, so that a screen restored from the stack shows what the
 * screen before the unload showed, parsed by the same code as a live one. */
typedef struct {
    int32_t version;
    int32_t length;
    uint8_t bytes[ANSWER_BYTES];
} kept_answer_t;
_Static_assert(sizeof(kept_answer_t) <= HOST_KV_VALUE_MAX, "the kept answer is larger than the store allows");

/* Forgets what an answer filled, so that a restored one replaces it instead
 * of joining it. */
static void clear_answered(void)
{
    message_count = 0;
    node_name[0] = '\0';
    for (int32_t i = 0; i < CH_MAX; i++) {
        channels[i][0] = '\0';
    }
    for (int32_t i = 0; i < FACT_COUNT; i++) {
        FACTS[i].value[0] = '-';
        FACTS[i].value[1] = '\0';
    }
}

static void restore_answer(void)
{
    kept_answer_t kept;
    if (app_state_load(ANSWER_KEY, &kept, sizeof kept, ANSWER_VERSION) != HOST_OK) {
        return;
    }
    int32_t len = kept.length >= 0 && kept.length <= ANSWER_BYTES ? kept.length : 0;
    clear_answered();
    parse_answer(kept.bytes, len, NULL, NULL, 0, NULL);
}

/* The answer as it arrives, piece by piece; parsed once the last one comes,
 * and kept in the store for the screen that follows an unload. */
void app_on_data(int32_t request, const uint8_t *data, int32_t length, int32_t flags, int32_t status)
{
    (void)status;
    if (request == 0) { /* the refresh poll is due: ask the node */
        request_exchange();
        return;
    }
    if (request != REQUEST_NODE) {
        return;
    }
    if (flags & HOST_DATA_FAILED) {
        rx_length = 0; /* a cut answer is no answer */
        return;
    }
    if (flags & HOST_DATA_FIRST) {
        rx_length = 0; /* a new answer starts a clean buffer */
    }
    int32_t room = RX_CAP - rx_length;
    int32_t take = length < room ? length : room;
    if (take > 0) {
        memcpy(rx + rx_length, data, (size_t)take);
        rx_length += take;
    }
    if (flags & HOST_DATA_LAST) {
        static uint8_t kept_stream[ANSWER_BYTES];
        int32_t        kept_length = 0;
        bool           cut = false;
        parse_answer(rx, rx_length, kept_stream, &kept_length, ANSWER_BYTES, &cut);
        if (kept_length > 0 && !cut) {
            kept_answer_t kept = { .version = ANSWER_VERSION, .length = kept_length, .bytes = { 0 } };
            memcpy(kept.bytes, kept_stream, (size_t)kept_length);
            if (!app_state_save(ANSWER_KEY, &kept, sizeof kept)) {
                /* The cache is a convenience: without it the screen simply
                 * starts over after an unload. An answer too large for the
                 * store is left out of it without a word. */
                static const char warning[] =
                    "The answer cache could not be stored; the screen may start over.";
                log_write(HOST_LOG_WARN, warning, sizeof warning - 1);
            }
        }
        rx_length = 0;
        screen_redraw(REDRAW);
    }
}

/* ---- The screens ---- */

/* The messages: two small lines each - the channel and the sender, then the
 * text, cut with "..." at the edge. The chosen message sits on an inverted
 * bar. */
static void draw_chats(void)
{
    int32_t     width = gfx_width(), height = gfx_height();
    const char *title = app_string(STR_TITLE);
    header_set_text(HOST_HEADER_LEFT, title, app_text_length(title));
    int32_t shown = shown_count();
    if (shown == 0) {
        app_draw_centered(width / 2, height / 2, HOST_FONT_MEDIUM, app_string(STR_NO_MESSAGES));
        return;
    }
    if (selected >= shown) { /* the watch setting may have shrunk the list */
        selected = shown - 1;
    }
    int32_t line_h = gfx_font_height(HOST_FONT_SMALL);
    int32_t row_h = 2 * line_h + 3 + 7;
    int32_t content_top = 4; /* a little air below the OS header */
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
        const message_t *m = &messages[shown_at(k)];
        int32_t          y = content_top + slot * row_h;
        if (k == selected) {
            gfx_set_color(HOST_INK);
            gfx_draw_rect(MARGIN - 8, y - 2, width - 2 * (MARGIN - 8), row_h - 6, HOST_RECT_FILLED);
            gfx_set_color(HOST_PAPER);
        }
        /* One line: the channel and its sender, the time at the right edge. */
        char       who[96], time_buf[24], fitted[160];
        app_text_t line;
        app_text_start(&line, who, sizeof who);
        if (m->channel[0] != '\0') {
            app_text_add(&line, m->channel);
        }
        if (m->author[0] != '\0') {
            if (m->channel[0] != '\0') {
                app_text_add(&line, SLASH);
            }
            app_text_add(&line, m->author);
        }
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

/* The message in full, in the style of the MeshCore chat: the channel as the
 * header, the sender with a colon in line with the left edge of the text, the
 * text centred in the area below the sender and above the buttons, and the
 * facts at the bottom just above the buttons. A private message has no
 * channel: the app title stands in the header and the sender line names it. */
static void draw_detail(void)
{
    const message_t *m = &messages[detail];
    int32_t          width = gfx_width();
    app_text_t       built;
    /* The header names the channel; a private message has none, so the app
     * title stands there and the sender line below names the speaker. */
    const char *head = m->channel[0] != '\0' ? m->channel : app_string(STR_TITLE);
    header_set_text(HOST_HEADER_LEFT, head, app_text_length(head));

    char meta[160], part[32];
    app_text_start(&built, meta, sizeof meta);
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

    bool    has_author = m->author[0] != '\0';
    int32_t meta_h = ui_text_height(HOST_UI_CAPTION);
    int32_t top = 4; /* a little air below the OS header */
    int32_t line_h = ui_text_height(HOST_UI_TEXT);
    int32_t sender_top = top + meta_h + SENDER_GAP;
    /* The area the text is centred in: below the sender when there is one. */
    int32_t area_top = has_author ? sender_top + line_h + BODY_GAP : top + BODY_GAP;
    int32_t area_bottom = gfx_height() - HOST_UI_ACTIONS_HEIGHT - 8;
    int32_t max_lines = (area_bottom - area_top) / line_h;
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
    /* The sender starts where the text block starts, so that the sender and
     * the message are read as one block. */
    int32_t widest = 0;
    for (int32_t i = 0; i < count; i++) {
        int32_t w = ui_text_width(HOST_FONT_TEXT, lines[i], app_text_length(lines[i]));
        if (w > widest) {
            widest = w;
        }
    }
    if (has_author) {
        char sender[80];
        app_text_start(&built, sender, sizeof sender);
        app_text_add(&built, m->author);
        app_text_add(&built, ":");
        app_draw_text((width - widest) / 2, sender_top, HOST_FONT_TEXT, sender);
    }

    /* The message itself is centred in the area below the sender and above
     * the buttons; a tall message never rises above the sender. */
    int32_t block = count * line_h;
    int32_t y = area_top + (area_bottom - area_top - block) / 2;
    if (y < area_top) {
        y = area_top;
    }
    for (int32_t i = 0; i < count; i++) {
        app_draw_centered(width / 2, y, HOST_FONT_TEXT, lines[i]);
        y += line_h;
    }
    /* The facts sit at the bottom, centred, just above the button row; the
     * caption style is HOST_FONT_SMALL. */
    int32_t foot = gfx_height() - HOST_UI_ACTIONS_HEIGHT;
    app_draw_centered(width / 2, foot - meta_h - 6, HOST_FONT_SMALL, meta);
    app_draw_actions(NULL, app_string(STR_BACK));
}

/* The node: what it is, how it hears, and what is left of it. */
static void draw_node(void)
{
    const char *title = app_string(STR_TITLE);
    header_set_text(HOST_HEADER_LEFT, title, app_text_length(title));
    int32_t top = app_nav_draw_title(&nav, node_name[0] != '\0' ? node_name : title, false);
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
    if (app_nav_view(&nav) == VIEW_MESSAGE && message_count > 0) {
        if (detail >= message_count) {
            detail = 0;
        }
        draw_detail();
    } else if (nav.screen == 0) {
        draw_chats();
    } else {
        draw_node();
    }
}
