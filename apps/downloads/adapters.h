/* SPDX-License-Identifier: MIT */
/* Protocol reducers use the shared streamed reader and scalar helpers. */
#pragma once

/* Byte schemas share compact storage instead of repeated 16-byte alignment padding. */
#define BYTE_TABLE __attribute__((aligned(1)))

/* Tokens have already passed the JSON number grammar. Scale without floating point;
 * reject an overflowing mantissa and round the final discarded decimal once. */
__attribute__((noinline)) static bool scaled_number(const char *text, int32_t decimals, int64_t *out)
{
    if (!text) {
        return false;
    }
    bool        negative = *text == '-';
    const char *at = text + negative;
    uint64_t    value = 0;
    int32_t     shift = decimals;
    bool        fraction = false;
    while ((*at >= '0' && *at <= '9') || *at == '.') {
        char c = *at++;
        if (c == '.') {
            fraction = true;
            continue;
        }
        uint32_t digit = (uint32_t)(c - '0');
        if (value > ((uint64_t)INT64_MAX - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
        shift -= fraction;
    }
    if (*at == 'e' || *at == 'E') {
        at++;
        bool down = *at == '-';
        if (*at == '-' || *at == '+') {
            at++;
        }
        int32_t power = 0;
        while (*at >= '0' && *at <= '9') {
            if (power < 128) {
                power = power * 10 + (*at - '0');
            }
            at++;
        }
        shift += down ? -power : power;
    }
    if (*at) {
        return false;
    }
    while (shift > 0 && value) {
        if (value > (uint64_t)INT64_MAX / 10) {
            return false;
        }
        value *= 10;
        shift--;
    }
    uint32_t round = 0;
    while (shift < 0 && value) {
        round = (uint32_t)(value % 10);
        value /= 10;
        shift++;
    }
    if (!shift && round >= 5) {
        value++;
    }
    *out = negative ? -(int64_t)value : (int64_t)value;
    return true;
}
static bool hash_id(const char *text, torrent_t *t)
{
    if (!text || app_text_length(text) != 40) {
        return false;
    }
    for (int32_t i = 0; i < 40; i++) {
        if (hex_digit(text[i]) < 0) {
            return false;
        }
    }
    memcpy(t->id, text, sizeof t->id);
    return true;
}
static bool named(torrent_t *t, record_fields_t *p)
{
    if (p->types[0] != 's' || !p->name[0]) {
        return false;
    }
    memcpy(t->name, p->name, sizeof t->name);
    return true;
}
static bool dimensions(torrent_t *t, record_fields_t *p)
{
    const int64_t *n = p->numbers;
    for (int32_t i = 1; i <= 5; i++) {
        if (p->types[i] != 'n') {
            return false;
        }
    }
    bool unknown = connection.client == TRANSMISSION && n[2] == -1;
    if (n[1] < (unknown ? -1 : 0) || (!unknown && n[1] > n[2]) ||
        (!unknown && (uint64_t)n[2] > 9007199254740991ULL) || (uint64_t)n[3] > UINT32_MAX ||
        (uint64_t)n[4] > UINT32_MAX || n[5] > (int64_t)UINT32_MAX) {
        return false;
    }
    t->complete = !unknown && n[2] > 0 && n[1] == 0;
    if (connection.client == DELUGE) {
        if (p->types[8] != 't' && p->types[8] != 'f') {
            return false;
        }
        t->complete |= p->types[8] == 't';
    }
    if (!unknown && n[2]) {
        uint64_t total = (uint64_t)n[2], done = total - (uint64_t)n[1];
        uint32_t percent = 0;
        /* Four decimal digits without rounding or a potentially overflowing *10000. */
        for (int32_t i = 0; i < 4; i++) {
            done *= 10;
            percent = percent * 10 + (uint32_t)(done / total);
            done %= total;
        }
        t->percent = (uint16_t)percent;
    }
    if (t->complete) {
        t->percent = 10000;
    }
    t->size = (uint64_t)n[2];
    t->down = (uint32_t)n[3];
    t->up = (uint32_t)n[4];
    t->eta = n[5] < 0 || n[5] >= 8640000 ? -1 : (int32_t)n[5];
    return true;
}
__attribute__((noinline)) static void error_value(torrent_t *t, record_fields_t *p, int32_t field)
{
    const char *message = p->detail[field == 9];
    int32_t     room = gfx_width() - 175, split = 0;
    for (int32_t i = 0; message[i]; i++) {
        if (message[i] == ' ' && gfx_text_width(HOST_FONT_TEXT, message, i) <= room) {
            split = i + 1;
        }
    }
    text_copy(t->error, sizeof t->error,
              p->types[field] == 's' && !p->cut[field] && message[0] &&
                      app_text_length(message) < (int32_t)sizeof t->error &&
                      app_text_width(HOST_FONT_TEXT, message + split) <= room
                  ? message
                  : "Client error");
}
static const char QB_FIELDS[] BYTE_TABLE =
    "[\"name\",\"amount_left\",\"size\",\"dlspeed\",\"upspeed\",\"eta\",\"state\",\"hash\"]";
static const char QB_STATES[] BYTE_TABLE =
    "[\"downloading\",\"forcedDL\",\"allocating\",\"stalledDL\",\"metaDL\",\"forcedMetaDL\","
    "\"stalledMetaDL\",\"queuedDL\",\"queuedUP\",\"pausedDL\",\"stoppedDL\",\"pausedUP\",\"stoppedUP\","
    "\"checkingDL\",\"checkingUP\",\"checkingResumeData\",\"moving\",\"uploading\",\"stalledUP\","
    "\"forcedUP\",\"error\",\"missingFiles\"]";
static const uint8_t QB_VALUES[] BYTE_TABLE = { DOWNLOADING, DOWNLOADING, DOWNLOADING, STALLED,  DOWNLOADING,
                                                DOWNLOADING, STALLED,     QUEUED,      QUEUED,   PAUSED | 16,
                                                PAUSED | 16, PAUSED | 16, PAUSED | 16, CHECKING, CHECKING,
                                                CHECKING,    CHECKING,    SEEDING,     SEEDING,  SEEDING,
                                                ERROR,       ERROR };
static const char    TRANSMISSION_FIELDS[] BYTE_TABLE =
    "{\"fields\":[\"name\",\"leftUntilDone\",\"sizeWhenDone\",\"rateDownload\",\"rateUpload\",\"eta\","
    "\"status\",\"hashString\",\"error\",\"errorString\"]}";
static const char MODERN_FIELDS[] BYTE_TABLE =
    "{\"fields\":[\"name\",\"left_until_done\",\"size_when_done\",\"rate_download\",\"rate_upload\",\"eta\","
    "\"status\",\"hash_string\",\"error\",\"error_string\"]}";
static const char DELUGE_FIELDS[] BYTE_TABLE =
    "[[\"name\",\"total_remaining\",\"total_wanted\",\"download_payload_rate\",\"upload_payload_rate\","
    "\"eta\",\"state\",\"message\",\"is_finished\"],{}]";
static const char DELUGE_STATES[] BYTE_TABLE =
    "[\"Downloading\",\"Queued\",\"Paused\",\"Checking\",\"Allocating\",\"Moving\",\"Seeding\",\"Error\"]";
static const uint8_t DELUGE_VALUES[] BYTE_TABLE = { DOWNLOADING, QUEUED,   PAUSED | 16, CHECKING,
                                                    CHECKING,    CHECKING, SEEDING,     ERROR };
/* Parsing and requests use the same selected wire schema. */
__attribute__((noinline)) static const char *list_fields(void)
{
    connection_t *c = connection_base;
    return c->client == TRANSMISSION && c->modern ? MODERN_FIELDS : adapters[c->client].fields;
}
/* All clients share error and stalled-state reduction after decoding their state. */
static bool parse_record(torrent_t *t, record_fields_t *p)
{
    int32_t          client = connection.client;
    const adapter_t *adapter = &adapters[client];
    uint8_t          value;
    if (client == TRANSMISSION) {
        int64_t status = p->numbers[6], error = p->numbers[8];
        if (p->types[6] != 'n' || (uint64_t)status > INT32_MAX || p->types[8] != 'n' || (uint64_t)error > 3) {
            return false;
        }
        static const uint8_t states[] = {
            PAUSED | 16, QUEUED, CHECKING, QUEUED, DOWNLOADING, QUEUED, SEEDING
        };
        value = status <= 6 ? states[status] : UNKNOWN;
        if (error) {
            value = ERROR | (value & 16);
        }
    } else {
        if (p->types[6] != 's') {
            return false;
        }
        int32_t i = field_index(adapter->states, p->detail[1]);
        value = i >= 0 ? adapter->state_values[i] : UNKNOWN;
    }
    t->paused = value >> 4;
    t->state = value & 15;
    if (t->state == ERROR) {
        if (client == QB) {
            text_copy(t->error, sizeof t->error,
                      same_text(p->detail[1], "missingFiles") ? "Missing files" : "Client error");
        } else {
            error_value(t, p, client == TRANSMISSION ? 9 : 7);
        }
    } else if (t->state == DOWNLOADING && !t->down) {
        t->state = STALLED;
    }
    return true;
}
static bool basic_auth(const char *login, const char *password, char *out, int32_t capacity)
{
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int32_t           a = app_text_length(login), b = app_text_length(password), length = a + b + 1;
    int32_t           encoded = ((length + 2) / 3) * 4;
    if (encoded + 6 > 255 || capacity <= encoded) {
        return false;
    }
    uint32_t bits = 0;
    int32_t  held = 0, n = 0;
    for (int32_t i = 0; i < length; i++) {
        uint8_t c = (uint8_t)(i < a ? login[i] : i == a ? ':' : password[i - a - 1]);
        bits = bits << 8 | c;
        held += 8;
        while (held >= 6) {
            held -= 6;
            out[n++] = B64[(bits >> held) & 63];
        }
    }
    if (held) {
        out[n++] = B64[(bits << (6 - held)) & 63];
    }
    while (n < encoded) {
        out[n++] = '=';
    }
    out[n] = '\0';
    return true;
}

/* Settings are printable ASCII; reject oversized escaped credentials instead of truncating them. */
static bool escaped_setting(app_text_t *out, const char *key, bool json)
{
    static const char HEX[] = "0123456789ABCDEF";
    char              value[256];
    app_setting(key, value, sizeof value);
    for (int32_t i = 0; value[i]; i++) {
        uint8_t c = (uint8_t)value[i];
        uint8_t lower = c | 32;
        bool    safe = (lower >= 'a' && lower <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                       c == '.' || c == '~';
        int32_t need = json ? (c == '"' || c == '\\' ? 2 : 1) : safe ? 1 : 3;
        if (out->last - out->next < need) {
            return false;
        }
        if (json) {
            if (need == 2) {
                *out->next++ = '\\';
            }
            *out->next++ = (char)c;
        } else if (safe) {
            *out->next++ = (char)c;
        } else {
            *out->next++ = '%';
            *out->next++ = HEX[c >> 4];
            *out->next++ = HEX[c & 15];
        }
        *out->next = '\0';
    }
    return true;
}
static void credentials_error(void)
{
    set_status(CREDENTIALS_LONG);
}
__attribute__((noinline)) static void rpc_call(int32_t operation, const char *args)
{
    static const char *const methods[3][8] = {
        { "session-get", "torrent-get", "torrent-get", "torrent-stop", "torrent-start" },
        { "session_get", "torrent_get", "torrent_get", "torrent_stop", "torrent_start" },
        { "auth.check_session", "auth.login", "web.update_ui", "core.pause_torrent", "core.resume_torrent",
          "web.get_hosts", "web.connect", "web.connected" }
    };
    connection_t *c = connection_base;
    bool          deluge = c->client == DELUGE;
    uint8_t       modern = c->modern;
    char          body[513];
    app_text_t    text;
    text_start(&text, body, sizeof body);
    text_parts(&text,
               deluge   ? "{\"id\":1,\"method\":\""
               : modern ? "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\""
                        : "{\"method\":\"",
               methods[deluge ? 2 : modern][operation],
               deluge || modern ? "\",\"params\":" : "\",\"arguments\":");
    text_parts(&text, args, "}", "");
    request(operation, HOST_HTTP_POST,
            deluge         ? "/json"
            : c->route & 1 ? "/rpc"
                           : "/transmission/rpc",
            body, "application/json");
}
/* Both cookie clients assemble escaped credentials with the same bounded writer. */
static void cookie_login(void)
{
    bool       deluge = connection.client == DELUGE;
    char       params[513];
    app_text_t text;
    text_start(&text, params, deluge ? 460 : sizeof params);
    app_text_add(&text, deluge ? "[\"" : "username=");
    if (!deluge) {
        if (!escaped_setting(&text, "login", false) || text.last - text.next < 10) {
            credentials_error();
            return;
        }
        app_text_add(&text, "&password=");
    }
    if (!escaped_setting(&text, "password", deluge) || (deluge && text.last - text.next < 2)) {
        credentials_error();
        return;
    }
    if (deluge) {
        app_text_add(&text, "\"]");
        rpc_call(LOGIN, params);
    } else {
        request(LOGIN, HOST_HTTP_POST, "/api/v2/auth/login", params, "application/x-www-form-urlencoded");
    }
}
static void torrent_action(const char target[41], bool resume)
{
    connection_t *c = connection_base;
    if (c->client == QB && c->qb5 >= 2) {
        client_request(PROBE);
        return;
    }
    if (before_deadline(c->retry_at)) {
        return;
    }
    static const char *const begins[] = { "hashes=", "{\"ids\":[\"", "[[\"" };
    static const char *const ends[] = { "", "\"]}", "\"]]" };
    static const char *const qb_paths[2][2] = { { "/api/v2/torrents/pause", "/api/v2/torrents/resume" },
                                                { "/api/v2/torrents/stop", "/api/v2/torrents/start" } };
    char                     args[64];
    text_join(args, sizeof args, begins[c->client], target, ends[c->client]);
    int32_t operation = resume ? RESUME : PAUSE;
    if (!c->pending) {
        c->reauth = 0;
        c->boot = time_boot_id();
        c->action_at = time_uptime_ms();
        c->expected = (uint8_t)operation;
        c->checks = 0;
    }
    c->pending = (uint8_t)operation;
    if (target != c->target) {
        memcpy(c->target, target, sizeof c->target);
    }
    save_connection();
    if (c->client == QB) {
        request(operation, HOST_HTTP_POST, qb_paths[c->qb5 != 0][resume], args,
                "application/x-www-form-urlencoded");
    } else {
        rpc_call(operation, args);
    }
    action_schedule();
}
static const adapter_t adapters[CLIENTS] = { { QB_FIELDS, QB_STATES, QB_VALUES },
                                             { TRANSMISSION_FIELDS, NULL, NULL },
                                             { DELUGE_FIELDS, DELUGE_STATES, DELUGE_VALUES } };
/* Share dispatch and RPC list construction instead of per-client wrappers. */
__attribute__((noinline)) static void client_request(int32_t operation)
{
    connection_t *c = connection_base;
    bool          deluge = c->client == DELUGE;
    if (operation == LOGIN && c->client != TRANSMISSION) {
        cookie_login();
    } else if (c->client == QB) {
        operation = c->qb5 >= 2 ? PROBE : operation;
        request(operation, HOST_HTTP_GET,
                operation == PROBE ? "/api/v2/app/version" : "/api/v2/torrents/info", "", NULL);
    } else {
        rpc_call(operation == PROBE ? PROBE : LIST,
                 operation == PROBE ? (deluge ? "[]" : "{}") : list_fields());
    }
}
__attribute__((noinline)) static void continue_request(void)
{
    connection_t *c = connection_base;
    if (c->pending) {
        torrent_action(c->target, c->pending == RESUME);
    } else {
        client_request(LIST);
    }
}
