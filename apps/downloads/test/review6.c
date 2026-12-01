/* SPDX-License-Identifier: MIT */
#include "app_draw.h"
#include <stdbool.h>
#include <stdlib.h>
static int32_t ink, values, value_top[4], value_ink[4];
static bool    jersey;
static void    capture_text(int32_t x, int32_t y, int32_t font, const char *text);
static int32_t capture_color(int32_t color);
static int32_t layout_cap_height(int32_t font);
static int32_t layout_ascent(int32_t font);
#define app_draw_text       capture_text
#define gfx_set_color       capture_color
#define gfx_font_cap_height layout_cap_height
#define gfx_font_ascent     layout_ascent
#include "support.h"
#undef app_draw_text
#undef gfx_set_color
#undef gfx_font_cap_height
#undef gfx_font_ascent

static void capture_text(int32_t x, int32_t y, int32_t font, const char *text)
{
    if (strchr(text, '%')) {
        assert(values < 4);
        value_top[values] = y;
        value_ink[values++] = ink;
    }
    app_draw_text(x, y, font, text);
}
static int32_t capture_color(int32_t color)
{
    ink = color;
    return gfx_set_color(color);
}
/* The stand-in has Departure metrics; supply the firmware's Jersey metrics
 * too, without rasterizing either font (gfx/fonts/jersey_15.h, jersey_10.h). */
static int32_t layout_cap_height(int32_t font)
{
    return jersey ? (font == HOST_FONT_SMALL ? 10 : 15) : gfx_font_cap_height(font);
}
static int32_t layout_ascent(int32_t font)
{
    return jersey ? (font == HOST_FONT_SMALL ? 15 : 21) : gfx_font_ascent(font);
}
static standin_request_t take(int operation, const char *url)
{
    assert(standin()->request_count == 1);
    standin_request_t sent = standin()->requests[0];
    standin()->request_count = 0;
    assert(sent.tag == request_tag(operation));
    assert(!strcmp(sent.url, url));
    return sent;
}
static void answer(standin_request_t sent, int status, const char *body, const char *name, const char *value,
                   int piece)
{
    standin_pair_t header = { name, value };
    standin_answer_headers(name ? &header : NULL, name ? 1 : 0);
    standin_data(sent.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
/* sdk/host/net.h: switching screens, background unload and saving settings can
 * interrupt FIRST without LAST or FAILED. The dropped action must not be resent. */
static void interrupted_action(void)
{
    for (int interruption = 0; interruption < 3; interruption++) {
        setup(TRANSMISSION, false);
        fixture("transmission", 7);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        take(LIST, "http://torrent.test:8080/transmission/rpc");
        fixture("transmission", 7);
        open_card();
        app_on_button(BTN_OK_PRESSED);
        standin_request_t sent = take(PAUSE, "http://torrent.test:8080/transmission/rpc");
        assert(!strcmp((char *)sent.body, "{\"method\":\"torrent-stop\",\"arguments\":{\"ids\":["
                                          "\"0000000000000000000000000000000000000001\"]}}"));
        app_on_data(sent.tag, (const uint8_t *)"{\"arguments\":", 13, HOST_DATA_FIRST, 200);
        assert(receiving && connection.pending == PAUSE && connection.expected == PAUSE);
        if (interruption == 2) {
            app_on_settings();
            due(); /* Perinkpheral OS asks the refresh poll */
        } else {
            if (!interruption) {
                app_on_blur();
            }
            app_on_terminate();
            app_on_load();
            app_on_focus();
            due(); /* Perinkpheral OS asks the refresh poll */
        }
        assert(connection.pending == 0 && connection.expected == 0 && !receiving);
        if (interruption == 2 || standin()->request_count) {
            /* Saving settings, or a visit without the kept session, asks a fresh list, never the action. */
            take(LIST, "http://torrent.test:8080/transmission/rpc");
            fixture("transmission", 7);
        }
        assert(standin()->request_count == 0 && count == 6);
        standin_pass(300000);
        due();
        sent = take(LIST, "http://torrent.test:8080/transmission/rpc");
        assert(!strcmp((char *)sent.body,
                       "{\"method\":\"torrent-get\",\"arguments\":{\"fields\":[\"name\",\"leftUntilDone\","
                       "\"sizeWhenDone\",\"rateDownload\",\"rateUpload\",\"eta\",\"status\",\"hashString\","
                       "\"error\",\"errorString\"]}}"));
        fixture("transmission", 7);
        assert(connection.status == READY && record(0).state == DOWNLOADING);
        assert(connection.pending == 0 && connection.expected == 0);
    }
}
/* https://github.com/qbittorrent/qBittorrent/wiki/WebUI-API-(qBittorrent-5.0)#authentication
 * Cookie authentication applies to app/version too. */
static void expired_probe_cookie(void)
{
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        setup(-1, false);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        answer(take(PROBE, "http://torrent.test:8080/api/v2/app/version"), 403, "Forbidden", NULL, NULL,
               piece);
        answer(take(LOGIN, "http://torrent.test:8080/api/v2/auth/login"), 204, "", "Set-Cookie",
               "SID=expired; Path=/", piece);
        standin_request_t sent = take(PROBE, "http://torrent.test:8080/api/v2/app/version");
        app_on_data(sent.tag, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_TIMEOUT);
        assert(connection.qb5 == 2);
        for (int round = 0; round < 2; round++) {
            standin_pass(300000);
            due();
            answer(take(PROBE, "http://torrent.test:8080/api/v2/app/version"), 403, "Forbidden", NULL, NULL,
                   piece);
            sent = take(LOGIN, "http://torrent.test:8080/api/v2/auth/login");
            assert(!strcmp((char *)sent.body, "username=owner&password=pass"));
            answer(sent, 204, "", "Set-Cookie", "SID=renewed; Path=/", piece);
            sent = take(PROBE, "http://torrent.test:8080/api/v2/app/version");
            assert(strstr(sent.headers, "Cookie: SID=renewed\n"));
            answer(sent, round ? 200 : 403, round ? "v5.3.1" : "Forbidden", NULL, NULL, piece);
            if (!round) {
                assert(connection.status == UNREACHABLE && standin()->request_count == 0);
                assert(connection.qb5 == 2 && connection.reauth == 1);
            }
        }
        take(LIST, "http://torrent.test:8080/api/v2/torrents/info");
        fixture("qbittorrent", piece);
        assert(connection.status == READY && connection.qb5 == 1 && count == 6);
    }
}
/* https://github.com/qbittorrent/qBittorrent/wiki/WebUI-API-(qBittorrent-5.0)#pause-torrents
 * The 5.x verbs are stop/start; no version means no action verbs. */
static void failed_first_probe(void)
{
    for (int client = QB; client <= DELUGE; client++) {
        for (int failure = 0; failure < 3; failure++) {
            setup(client, false);
            if (failure == 2) {
                standin()->refuse_requests = HOST_ERR_NO_SPACE;
            }
            client_request(PROBE);
            if (failure != 2) {
                assert(standin()->request_count == 1);
                standin_request_t sent = standin()->requests[0];
                standin()->request_count = 0;
                if (failure == 1) {
                    app_on_data(sent.tag, NULL, 0, HOST_DATA_FIRST, 200);
                }
                app_on_data(sent.tag, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
            }
            assert(connection.client == -1 && connection.status == UNREACHABLE);
        }
    }
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    standin_request_t sent = take(PROBE, "http://torrent.test:8080/api/v2/app/version");
    app_on_data(sent.tag, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    standin_pass(300000);
    due();
    answer(take(PROBE, "http://torrent.test:8080/api/v2/app/version"), 403, "Forbidden", NULL, NULL, 7);
    answer(take(LOGIN, "http://torrent.test:8080/api/v2/auth/login"), 204, "", "Set-Cookie",
           "SID=connected; Path=/", 7);
    answer(take(PROBE, "http://torrent.test:8080/api/v2/app/version"), 200, "v5.3.1", NULL, NULL, 7);
    take(LIST, "http://torrent.test:8080/api/v2/torrents/info");
    fixture("qbittorrent", 7);
    torrent_t t = record(0);
    torrent_action(t.id, false);
    sent = take(PAUSE, "http://torrent.test:8080/api/v2/torrents/stop");
    assert(!strcmp((char *)sent.body, "hashes=0000000000000000000000000000000000000001"));
    answer(sent, 204, "", NULL, NULL, 7);
    take(LIST, "http://torrent.test:8080/api/v2/torrents/info");
    fixture("qbittorrent-paused", 7);
    connection.expected = 0;
    torrent_action(t.id, true);
    sent = take(RESUME, "http://torrent.test:8080/api/v2/torrents/start");
    assert(!strcmp((char *)sent.body, "hashes=0000000000000000000000000000000000000001"));
}
/* https://github.com/BiglySoftware/BiglyBT/blob/master/core/src/com/biglybt/ui/webplugin/WebPlugin.java
 * https://github.com/BiglySoftware/BiglyBT/blob/master/core/src/com/biglybt/core/util/Constants.java
 * https://github.com/BiglySoftware/BiglyBT-plugin-xmwebui/blob/master/plugin.properties
 * https://github.com/svn2github/vuze/blob/master/trunk/azureus2/src/org/gudy/azureus2/ui/webplugin/WebPlugin.java
 * https://github.com/svn2github/vuze/blob/master/trunk/azureus2/src/org/gudy/azureus2/core3/util/Constants.java
 * https://github.com/svn2github/vuze-plugins/blob/master/xmwebui/plugin.properties
 * WebPlugin creates APP_NAME + " - " + plugin.name; the tracker sends it as
 * the Basic realm. A generic proxy realm still does not identify a client. */
static void realms(void)
{
    static const char *const challenges[] = { "Basic realm=\"BiglyBT - BiglyBT Web Remote\"",
                                              "Basic realm=\"Vuze - Vuze Web Remote\"",
                                              "Basic realm=\"Transmission\"" };
    for (size_t i = 0; i < sizeof challenges / sizeof *challenges; i++) {
        for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
            setup(-1, false);
            app_on_focus();
            due(); /* Perinkpheral OS asks the refresh poll */
            answer(take(PROBE, "http://torrent.test:8080/api/v2/app/version"), 401, "Access Denied",
                   "WWW-Authenticate", challenges[i], piece);
            standin_request_t sent = take(PROBE, "http://torrent.test:8080/transmission/rpc");
            assert(strstr(sent.headers, "Authorization: Basic b3duZXI6cGFzcw==\n"));
            answer(sent, 401, "Access Denied", "WWW-Authenticate", challenges[i], piece);
            assert(connection.client == TRANSMISSION && connection.status == REFUSED);
            assert(standin()->request_count == 0);
            standin_draw();
            assert(!strcmp(standin()->draw_text, "Wrong login\n"));
            app_on_load();
            standin_pass(300000);
            app_on_focus();
            due(); /* Perinkpheral OS asks the refresh poll */
            answer(take(LIST, "http://torrent.test:8080/transmission/rpc"), 401, "Access Denied",
                   "WWW-Authenticate", challenges[i], piece);
            assert(connection.status == REFUSED && standin()->request_count == 0);
        }
    }
    setup(TRANSMISSION, false);
    client_request(PROBE);
    answer(take(PROBE, "http://torrent.test:8080/transmission/rpc"), 401, "Unauthorized", "WWW-Authenticate",
           "Basic realm=\"Reverse proxy\"", 7);
    assert(connection.status != REFUSED);
    take(PROBE, "http://torrent.test:8080/rpc");
}
static void centred_percent(void)
{
    for (int font = 0; font < 2; font++) {
        jersey = font;
        setup(QB, false);
        fixture("qbittorrent", 7);
        for (int selected = 0; selected < 4; selected++) {
            place.selected = selected;
            values = 0;
            ink = HOST_INK;
            standin_draw();
            assert(values == 4);
            /* Departure: title cap top 25, caption baseline 56; value cap 16,
             * ascent 22. Centred baseline 48, text top 26 (rounded down).
             * Jersey: title cap top 25, caption baseline 57; value cap 15,
             * ascent 21. Centred baseline 48, text top 27. */
            if (jersey) {
                assert(value_top[0] == 27 && value_top[1] == 87);
                assert(value_top[2] == 147 && value_top[3] == 207);
            } else {
                assert(value_top[0] == 26 && value_top[1] == 86);
                assert(value_top[2] == 146 && value_top[3] == 206);
            }
            for (int row = 0; row < 4; row++) {
                assert(value_ink[row] == (row == selected ? HOST_PAPER : HOST_INK));
            }
        }
    }
    jersey = false;
}
int main(int argc, char **argv)
{
    static void (*const tests[])(void) = { interrupted_action, expired_probe_cookie, failed_first_probe,
                                           realms, centred_percent };
    for (int i = 0; i < 5; i++) {
        if (argc == 1 || atoi(argv[1]) == i + 1) {
            tests[i]();
        }
    }
    return 0;
}
