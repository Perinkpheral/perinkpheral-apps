# SPDX-License-Identifier: MIT
"""Run downloads scenarios and their actual mocks through the native host, without pixels.

Run from anywhere: python3 tests/fixtures/downloads/scenarios.py
"""

import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[3]
SDK = Path(os.environ.get("PERINKPHERAL", ROOT.parent / "perinkpheral-os"))


class MockObject(dict):
    """Retain repeated addresses as the simulator's ordered JSON children do."""

    def __init__(self, pairs):
        super().__init__(pairs)
        self.entries = pairs


def quoted(value):
    if value is None:
        return "NULL"
    return '"' + ''.join(
        chr(byte) if 32 <= byte < 127 and byte not in (34, 92) else f"\\{byte:03o}"
        for byte in value.encode("utf-8")
    ) + '"'


def main():
    declarations = []
    cases = []
    shots = 0
    english = json.loads((ROOT / "apps/downloads/strings/en.json").read_text())
    russian = json.loads((ROOT / "apps/downloads/strings/ru.json").read_text())
    for language, strings in (("en", english), ("ru", russian)):
        values = ",".join(quoted(strings[key]) for key in english)
        declarations.append(f"static const char *const words_{language}[] = {{{values}}};")
    paths = sorted((ROOT / "tests").glob("downloads-*/scenario.json"))
    for path in paths:
        scenario = json.loads(path.read_text())
        flow = any(step.startswith("press ") for step in scenario["steps"])
        index = len(cases)
        mocks_path = (path.parent / scenario["mocks"]).resolve()
        mocks = json.loads(mocks_path.read_text(), object_pairs_hook=MockObject)
        responses = []
        for number, (url, response) in enumerate(mocks.entries):
            headers = response.get("headers", {})
            header_name = f"headers_{index}_{number}"
            if headers:
                pairs = ",".join("{" + quoted(k) + "," + quoted(v) + "}" for k, v in headers.items())
                declarations.append(f"static const standin_pair_t {header_name}[] = {{{pairs}}};")
            body = response.get("body", "")
            if "file" in response:
                body = (mocks_path.parent / response["file"]).read_text()
            method = response.get("method")
            request_body = response.get("request_body")
            responses.append(
                "{" + ",".join((quoted(url), str(response.get("status", 200)), quoted(body),
                                quoted(request_body if isinstance(request_body, str) else None),
                                quoted(method if isinstance(method, str) else None),
                                header_name if headers else "NULL", str(len(headers)))) + "}"
            )
        if responses:
            declarations.append(f"static const mock_t mocks_{index}[] = {{{','.join(responses)}}};")
        state, first = (
            ("REFUSED", "Wrong login") if "-refused-" in path.parent.name else
            ("DAEMON_OFFLINE", "Client offline") if "-offline-" in path.parent.name else
            ("READY", "No downloads") if "-empty-" in path.parent.name else
            ("UNREACHABLE", "Client offline") if "-no-network-" in path.parent.name else
            ("NOT_FOUND", "No client") if "-not-found-" in path.parent.name else
            ("READY", None)
        )
        lines = ["standin_reset(); list_round = phase = handshake = 0; daemon_connected = false;"]
        language = scenario["language"]
        lines.append(f"load_words(words_{language}); russian = {'true' if language == 'ru' else 'false'};")
        lines.append(f"jersey = {'true' if scenario['font'] == 'jersey' else 'false'}; downloads_metrics_family(jersey);")
        lines.append("localization_checks();")
        lines.append(f"deluge_case = {'true' if mocks_path.name.startswith('mocks-deluge-') else 'false'};")
        lines += [f"standin_set({quoted(k)}, {quoted(v)});" for k, v in scenario["store"].items()]
        lines.append(f"mocks = {'mocks_' + str(index) if responses else 'NULL'}; mock_count = {len(responses)};")
        lines.append("standin_load(); app_on_intent(HOST_INTENT_STARTED); standin_focus(); drain();")
        for step in scenario["steps"]:
            if step.startswith("forward "):
                lines.append(f"advance({int(step.split()[1]) * 1000});")
            elif step.startswith("press "):
                for key in step.split()[1:]:
                    press = "standin_long_press" if key.endswith("L") else "standin_press"
                    lines.append(f"{press}({int(key[0])}); drain(); standin_draw();")
            elif step.startswith("shot "):
                shots += 1
                if flow:
                    lines.append(f"flow_shot({quoted(step.split()[1])});")
                    continue
                lines.append("assert(!count && !standin()->request_count); standin_draw();")
                if first is None:
                    lines.append("assert(!configured && standin()->visible_failure);")
                else:
                    lines.append(f"assert(connection.status == {state});")
                    key = next(key for key, value in english.items() if value == first)
                    lines.append(f"assert(strstr(standin()->draw_text, word(STR_{key.upper()})));")
                    if state == "NOT_FOUND":
                        lines.append("assert(!strcmp(drawn_notice.second, word(STR_AT_ADDRESS)));")
                    if mocks_path.name.startswith("mocks-deluge-"):
                        stage = {"READY": 10, "DAEMON_OFFLINE": 8, "REFUSED": 5}[state]
                        lines.append(f"assert(connection.client == DELUGE && handshake == {stage});")
                    if state == "READY":
                        lines.append("assert(snapshot.slot >= 0);")
            else:
                assert step.startswith("wait "), step
                lines.append(f"advance({int(step.split()[1]) * 1000});")
        cases.append(f"if (case_index == {index}) {{\n" + "\n".join(lines) + "\n}")

    source = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "standin.h"
#include "app_draw.h"
static host_notice_t drawn_notice;
static char drawn_action[32];
static int32_t capture_notice(const host_notice_t *notice);
static void capture_actions(const char *ok, const char *back);
int downloads_text_width(int font, const char *text, int length);
int downloads_value_width(int font, const char *value, int value_length, const char *unit, int unit_length);
void downloads_metrics_init(const char *path);
void downloads_metrics_family(int jersey);
static int32_t measured_width(int32_t font, const char *text);
static int32_t capture_value(int32_t x, int32_t y, int32_t font, const char *value, int32_t value_length,
                              const char *unit, int32_t unit_length);
static int32_t capture_text(int32_t x, int32_t y, int32_t font, const char *text);
static int32_t layout_width(void);
#define app_text_width measured_width
#define ui_value_width downloads_value_width
#define ui_draw_value capture_value
#define app_draw_text capture_text
#define app_draw_right(right, y, font, text) capture_text((right) - measured_width((font), (text)), (y), (font), (text))
#define gfx_width layout_width
#define ui_draw_notice capture_notice
#define app_draw_actions capture_actions
#include "SIM_SOURCE"
#undef ui_draw_notice
#undef app_draw_actions
#undef app_text_width
#undef ui_value_width
#undef ui_draw_value
#undef app_draw_text
#undef app_draw_right
#undef gfx_width
static int32_t capture_notice(const host_notice_t *notice)
{
    drawn_notice = *notice;
    return ui_draw_notice(notice);
}
static void capture_actions(const char *ok, const char *back)
{
    app_text_copy(drawn_action, sizeof drawn_action, ok);
    app_draw_actions(ok, back);
}
static const char *const ALLOWED_HOSTS[] = { "{{address}}" };
static const standin_setting_t SETTINGS[] = {
    { "address", STANDIN_SETTING_USERS, NULL, NULL },
    { "login", STANDIN_SETTING_PLAIN, NULL, NULL },
    { "password", STANDIN_SETTING_PLAIN, NULL, NULL },
    { "every", STANDIN_SETTING_PLAIN, "5 min", NULL }
};
const standin_subject_t standin_subject = {
    .name = "downloads", .writes_files = true, .hosts = ALLOWED_HOSTS, .host_count = 1,
    .settings = SETTINGS, .setting_count = 4, .at = 1794832200
};
typedef struct {
    const char *url;
    int status;
    const char *body, *request_body;
    const char *method;
    const standin_pair_t *headers;
    int header_count;
} mock_t;
static const mock_t *mocks;
static int mock_count, piece, handshake, unmatched;
static bool deluge_case;
static bool russian, jersey;
static const char *const METHODS[] = { "GET", "POST", "PUT", "DELETE", "PATCH", "HEAD", "PROPFIND", "REPORT" };
DECLARATIONS
/* Load the real app_string buffer, with the same key order as the SDK headers.
 * Reset it for English too: a preceding scenario may have installed Russian. */
static void load_words(const char *const *words)
{
    memset(app_strings, 0, sizeof app_strings);
    app_strings[0] = sizeof app_strings & 255;
    app_strings[1] = sizeof app_strings >> 8;
    app_strings[2] = APP_STRING_COUNT & 255;
    app_strings[3] = APP_STRING_COUNT >> 8;
    size_t at = 4 + 2 * APP_STRING_COUNT;
    for (int id = 0; id < APP_STRING_COUNT; id++) {
        size_t length = strlen(words[id]) + 1;
        assert(at + length <= sizeof app_strings);
        app_strings[4 + 2 * id] = at & 255;
        app_strings[5 + 2 * id] = at >> 8;
        memcpy(app_strings + at, words[id], length);
        at += length;
    }
}
static void localization_checks(void)
{
    torrent_t torrent = { .state = DOWNLOADING, .eta = 240 };
    char text[48];
    left_text(&torrent, text);
    assert(!strcmp(text, russian ? "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321\214 4 \320\274\320\270\320\275" : "4 min left"));
    torrent.eta = 7800;
    left_text(&torrent, text);
    assert(!strcmp(text, russian ? "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321\214 2 \321\207 10 \320\274\320\270\320\275" : "2 h 10 min left"));
    torrent.eta = -1;
    left_text(&torrent, text);
    assert(!strcmp(text, word(STR_DOWNLOADING)));
    torrent.paused = true;
    left_text(&torrent, text);
    assert(!strcmp(text, word(STR_PAUSED)));
    size_text(6000000000ULL, text, sizeof text);
    assert(!strcmp(text, russian ? "6,0 \320\223\320\221" : "6.0 GB"));
    assert(!strcmp(rate_parts(4200000, text), word(STR_RATE_UNIT_2)));
    assert(!strcmp(text, russian ? "4,2" : "4.2"));
    assert(!*size_parts(UINT64_MAX, text, sizeof text));
    assert(!strcmp(text, word(STR_UNKNOWN)));
}
#include "LAYOUT_SOURCE"
/* Keep the same first-match rule as tools/simulator/sim.c:mock_for. */
static const mock_t *mock_for(const standin_request_t *request)
{
    for (int i = 0; i < mock_count; i++) {
        size_t n = strlen(mocks[i].url);
        bool fits = n && mocks[i].url[n - 1] == '*'
            ? !strncmp(request->url, mocks[i].url, n - 1) : !strcmp(request->url, mocks[i].url);
        bool matches_request = (!mocks[i].method || !strcmp(mocks[i].method, METHODS[request->method])) &&
            (!mocks[i].request_body ||
             (strlen(mocks[i].request_body) == (size_t)request->body_length &&
              (!request->body_length || !memcmp(mocks[i].request_body, request->body, (size_t)request->body_length))));
        if (fits && matches_request) return &mocks[i];
    }
    return NULL;
}
static void mock_rule_checks(void)
{
    static const mock_t addresses[] = {
        { .url = "http://torrent.test:8080*" },
        { .url = "http://torrent.test:8080/json?fixture=probe" },
        { .url = "http://torrent.test:8080/j*son?fixture=probe" }
    };
    standin_request_t request = { .method = HOST_HTTP_POST, .url = "http://torrent.test:8080/json?fixture=probe",
                                  .body = "{}", .body_length = 2 };
    mocks = addresses;
    mock_count = 3;
    assert(mock_for(&request) == &addresses[0]); /* file order, not longest prefix */
    mocks++;
    mock_count--;
    assert(mock_for(&request) == &addresses[1]);
    strcpy(request.url, "http://torrent.test:8080/json");
    assert(!mock_for(&request)); /* the query is part of an exact address */
    mocks++;
    mock_count--;
    strcpy(request.url, addresses[1].url);
    assert(!mock_for(&request)); /* only a trailing star has meaning */

    static const mock_t conditions[] = {
        { .url = "*", .method = "GET" },
        { .url = "*", .method = "post" },
        { .url = "*", .method = "POST", .request_body = "{ }" },
        { .url = "*", .method = "POST", .request_body = "{}" },
        { .url = "*", .request_body = "" }
    };
    mocks = conditions;
    mock_count = 5;
    assert(mock_for(&request) == &conditions[3]); /* skip method/body mismatches */
    request.body_length = 3;
    assert(!mock_for(&request)); /* embedded NUL differs even with the same strcmp result */
    memcpy(request.body, "{} ", 3);
    assert(!mock_for(&request)); /* no JSON or whitespace normalization */
    request.body_length = 0;
    assert(mock_for(&request) == &conditions[4]); /* an empty body still constrains length */
}
static void flow_shot(const char *shot)
{
    if (!strcmp(shot, "long-eta") || !strcmp(shot, "longest-eta")) {
        bool longest = !strcmp(shot, "longest-eta");
        assert(count == 2 && connection.client == QB && connection.status == READY);
        assert(!standin()->request_count && place.card == 1);
        assert(place.selected == (longest ? 1 : 0));
        torrent_t selected;
        assert(raw_record(place.selected, &selected));
        assert(selected.size == (longest ? 9007199254740991ULL : 100000000000ULL));
        assert(selected.eta == (longest ? 8639940 : 360600));
        standin_draw();
        assert(!strcmp(drawn_size, longest ? (russian ? "9007,1" : "9007.1") : (russian ? "100,0" : "100.0")));
        assert(!strcmp(drawn_unit, longest ? (russian ? "\320\242\320\221" : "TB") : (russian ? "\320\223\320\221" : "GB")));
        const char *eta = longest
            ? (russian ? (jersey ? "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321\214 2399 \321\207 59 \320\274\320\270\320\275" : "2399 \321\207 59 \320\274\320\270\320\275")
                       : (jersey ? "2399 h 59 min left" : "2399 h 59 min"))
            : (russian ? (jersey ? "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321\214 100 \321\207 10 \320\274\320\270\320\275" : "100 \321\207 10 \320\274\320\270\320\275")
                       : "100 h 10 min left");
        assert(!strcmp(drawn_eta, eta));
        assert(size_end == (longest ? (jersey ? 101 : 119) : (jersey ? (russian ? 88 : 90) : 105)));
        assert(eta_start == (longest ? (jersey ? (russian ? 137 : 206) : 202)
                                    : (jersey ? (russian ? 149 : 218) : (russian ? 216 : 146))));
        assert(eta_start - size_end >= 16);
        assert(!strcmp(drawn_action, word(STR_PAUSE)));
        return;
    }
    assert(count == 6 && connection.status == READY && !standin()->request_count);
    if (connection.client == DELUGE) assert(handshake == 10);
    if (!strcmp(shot, "downloaded")) {
        /* Unlike a manual draw, the real panel needs SOON to bypass the data interval. */
        assert(standin()->redraw_flags & HOST_REDRAW_SOON);
    }
    memset(&drawn_notice, 0, sizeof drawn_notice);
    drawn_action[0] = 0;
    standin_draw();
    if (!strcmp(shot, "error") || !strcmp(shot, "downloaded")) {
        bool error = !strcmp(shot, "error");
        assert(notices.header.count == (error ? 1 : 2));
        assert(!strcmp(drawn_notice.first, word(error ? STR_ERROR : STR_DOWNLOADED)));
        assert(strstr(drawn_notice.second, error ? "Blender" : "Ubuntu"));
        assert(!strcmp(drawn_notice.detail, error
                      ? (connection.client == QB ? word(STR_CLIENT_ERROR) : "Disk full")
                      : (russian ? "6,0 \320\223\320\221" : "6.0 GB")));
        assert(drawn_notice.icon == (error ? HOST_ICON_WARNING : HOST_ICON_CHECK));
        assert(!strcmp(drawn_notice.ok, word(STR_CLOSE)));
        return;
    }
    assert(!notices.header.count && !drawn_notice.first[0]);
    struct expected {
        const char *shot, *name, *action;
        int selected, first, card, state, percent, paused, complete;
    };
    static const struct expected expected[] = {
        { "list", "Ubuntu Desktop 24.04.1 LTS amd64", "", 0, 0, 0, DOWNLOADING, 6700, 0, 0 },
        { "selected", "Blender Open Movies Collection 4K, director's cuts", "", 1, 0, 0, DOWNLOADING, 3200, 0, 0 },
        { "card", "Blender Open Movies Collection 4K, director's cuts", "Pause", 1, 0, 1, DOWNLOADING, 3200, 0, 0 },
        { "paused", "Blender Open Movies Collection 4K, director's cuts", "Resume", 1, 0, 1, PAUSED, 3200, 1, 0 },
        { "resumed", "Blender Open Movies Collection 4K, director's cuts", "Pause", 1, 0, 1, DOWNLOADING, 3200, 0, 0 },
        { "scrolled", "Sintel", "", 5, 2, 0, SEEDING, 10000, 0, 1 },
        { "changed", "Sintel", "", 5, 2, 0, SEEDING, 10000, 0, 1 },
        { "error-card", "Blender Open Movies Collection 4K, director's cuts", "Resume", 2, 1, 1, ERROR, 3200, 0, 0 },
        { "seeding-card", "Ubuntu Desktop 24.04.1 LTS amd64", "Pause", 4, 1, 1, SEEDING, 10000, 0, 1 }
    };
    const struct expected *want = NULL;
    for (size_t i = 0; i < sizeof expected / sizeof *expected; i++) {
        if (!strcmp(shot, expected[i].shot)) want = &expected[i];
    }
    assert(want);
    assert(place.selected == want->selected && place.first == want->first && place.card == want->card);
    torrent_t selected;
    assert(raw_record(place.selected, &selected));
    assert(!strcmp(selected.name, want->name));
    assert(selected.state == want->state && selected.percent == want->percent);
    assert(selected.paused == want->paused && selected.complete == want->complete);
    const char *action = !*want->action ? "" : word(!strcmp(want->action, "Pause") ? STR_PAUSE : STR_RESUME);
    assert(!strcmp(drawn_action, action));
    assert(connection.pending == 0 && connection.expected == 0);

}
static void drain(void)
{
    int rounds = 0;
    while (standin()->request_count) {
        assert(++rounds < 32);
        standin_request_t request = standin()->requests[0];
        memmove(standin()->requests, standin()->requests + 1,
                (size_t)(--standin()->request_count) * sizeof request);
        const mock_t *match = mock_for(&request);
        standin_answer_method(request.method);
        if (!match) {
            unmatched++;
            fprintf(stderr, "no mock matches %s %s; body[%d]=%.*s\n", METHODS[request.method],
                    request.url, request.body_length, request.body_length, (char *)request.body);
            standin_data(request.tag, -1, HOST_FAILED_NO_ANSWER, NULL, 0, piece, STANDIN_WHOLE, 0);
            continue;
        }
        if (deluge_case && handshake < 3) {
            assert(connection.client == (handshake ? TRANSMISSION : QB));
            assert(connection.route == (handshake == 2));
            assert(request.tag == request_tag(PROBE));
            handshake++;
        } else if (deluge_case) {
            assert(connection.client == DELUGE);
            /* The login's connected check succeeds; the first list then detects
             * a daemon disconnect and exercises hosts/connect recovery. */
            const char *body = (char *)request.body;
            if (strstr(body, "auth.check_session")) { assert(handshake == 3); handshake = 4; }
            else if (strstr(body, "auth.login")) { assert(handshake == 4 || handshake == 5); handshake = 5; }
            else if (strstr(body, "web.connected")) { assert(handshake == 5); handshake = 6; }
            else if (strstr(body, "web.get_hosts")) { assert(handshake == 7); handshake = 8; }
            else if (strstr(body, "web.connect\"")) { assert(handshake == 8); handshake = 9; }
            else if (strstr(body, "web.update_ui")) {
                if (strstr(request.url, "fixture=list-disconnected")) {
                    assert(handshake == 6 || (handshake == 8 && connection.status == DAEMON_OFFLINE));
                    handshake = 7;
                } else {
                    assert(handshake == 9 || handshake == 10);
                    handshake = 10;
                }
            } else {
                assert(handshake == 10);
            }
        }
        if (match->status == 404) {
            fprintf(stderr, "%s %s; body[%d]=%.*s -> %s (404)\n", METHODS[request.method],
                    request.url, request.body_length, request.body_length, (char *)request.body, match->url);
        }
        standin_answer_headers(match->headers, match->header_count);
        standin_data(request.tag, -1, match->status, match->body, (int32_t)strlen(match->body),
                      piece, STANDIN_WHOLE, 0);
    }
}
static void advance(int milliseconds)
{
    while (milliseconds > 0) {
        int step = milliseconds < 1000 ? milliseconds : 1000;
        standin_pass(step);
        milliseconds -= step;
        if (standin_timer_left(1) == 0 && connection.expected) standin_timer(1);
        if (time_uptime_ms() >= connection.next_refresh) standin_timer(0);
        drain();
    }
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    int case_index = atoi(argv[1]);
    downloads_metrics_init("GLYPH_PACK");
    if (case_index == 0) layout_checks();
    mock_rule_checks();
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_handlers.on_button = app_on_button;
    standin_handlers.on_back = app_on_back;
    standin_handlers.on_timer = app_on_timer;
    standin_handlers.on_data = app_on_data;
    standin_handlers.on_draw = app_on_draw;
    for (piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
CASES
    }
    assert(!unmatched);
    return 0;
}
'''.replace("SIM_SOURCE", str(ROOT / "tests/fixtures/downloads/sim/downloads.c"))
    source = source.replace("LAYOUT_SOURCE", str(ROOT / "tests/fixtures/downloads/layout.h"))
    source = source.replace("GLYPH_PACK", str(ROOT / "glyphs/cyrillic.glyphs"))
    source = source.replace("DECLARATIONS", "\n".join(declarations)).replace("CASES", "\n".join(cases))
    with tempfile.TemporaryDirectory(prefix="downloads-state-check-") as folder:
        scratch = Path(folder)
        subprocess.run([str(SDK / "tools/perinkpheral"), "headers", str(ROOT / "apps/downloads"), folder], check=True)
        made = scratch / "states.c"
        made.write_text(source)
        app_sys = SDK / "firmware/components/appsys"
        map_dir = SDK / "firmware/components/map"
        includes = [SDK / "sdk", SDK / "sdk/lib", SDK / "sdk/check", app_sys / "include",
                    SDK / "firmware/components/appstore/include", map_dir / "include", scratch]
        sources = [made, scratch / "strings.c", SDK / "sdk/check/standin.c", map_dir / "map_geo.c"]
        sources += [app_sys / name for name in ("answer_headers.c", "xml_query.c", "document_reader.c", "json_document.c")]
        sources += [p for p in (SDK / "sdk/lib").glob("*.c") if p.name not in ("app_alloc.c", "app_runtime.c")]
        binary = scratch / "states"
        command = shlex.split(os.environ.get("CC", "cc")) + [
            "-std=c11", "-D_DEFAULT_SOURCE", "-D_DARWIN_C_SOURCE", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
            "-Wno-attributes", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer",
            "-DHOST_IMPORT(name,...)=__VA_ARGS__", "-DAPP_EXPORT(name,...)=__VA_ARGS__",
        ]
        gfx = SDK / "firmware/components/gfx"
        ui = SDK / "firmware/components/ui"
        words = SDK / "firmware/components/words"
        metrics = [ROOT / "tests/fixtures/downloads/measure.c", gfx / "gfx.c", gfx / "font_square.c",
                   gfx / "gfx_icons.c", gfx / "gfx_icon_art.c", ui / "kit.c", words / "words.c"]
        metrics_flags = ["-D" + name + "=firmware_" + name for name in
                         ("gfx_fit_text", "gfx_font_ascent", "gfx_font_height", "gfx_font_cap_height",
                          "gfx_draw_icon", "gfx_icon_ink", "gfx_draw_picture", "gfx_draw_line")]
        metrics_flags += ["-I" + str(p) for p in (gfx / "include", gfx / "fonts", ui / "include", words / "include")]
        objects = []
        for number, metric in enumerate(metrics):
            obj = scratch / f"metrics-{number}.o"
            subprocess.run(command + metrics_flags + ["-c", str(metric), "-o", str(obj)], check=True)
            objects.append(obj)
        sources += objects
        command += ["-I" + str(p) for p in includes] + [str(p) for p in sources] + ["-lm", "-o", str(binary)]
        subprocess.run(command, check=True)
        failed = []
        for index, path in enumerate(paths):
            result = subprocess.run([str(binary), str(index)], capture_output=True, text=True)
            if result.returncode:
                failed.append(path.parent.name)
                print(f"FAIL {path.parent.name}\n{result.stderr}", file=sys.stderr)
        if failed:
            print(f"{len(failed)}/{len(cases)} scenarios failed; no pixels rendered", file=sys.stderr)
            return 1
    print(f"{len(cases)} scenarios, {shots * 3} captures checked; chunks 1, 7, 1000; no pixels rendered")


if __name__ == "__main__":
    sys.exit(main())
