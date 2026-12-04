// SPDX-License-Identifier: MIT
#pragma once
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
/* Each native test is one translation unit, as required by app-check. */
#include "../traffic.c"
#include "../card.c"
#include "../airtraffic.c"
#include "standin.h"

/* Poll numbers are the externally visible order in manifest.json. */
enum { SAMPLE_POLL = 0, AIRPORT_POLL = 1, MODEL_POLL = 3 };
#define TEST_FLIGHT                                                                                          \
    "{\"lat\":0.05,\"lon\":0.5,\"onGround\":false,\"callsign\":\"TEST123\",\"hex\":\"123abc\","              \
    "\"registration\":\"N-TEST\",\"origin\":\"EXAA\",\"dest\":\"EXBB\",\"typecode\":\"E190\","               \
    "\"airlineIcao\":\"TST\",\"altBaro\":8250,\"gs\":217.5,\"track\":42,\"distanceKm\":56}"

static inline void test_load(bool foreground)
{
    standin_handlers = (standin_handlers_t){ .on_load = app_on_load,
                                             .on_focus = app_on_focus,
                                             .on_draw = app_on_draw,
                                             .on_blur = app_on_blur,
                                             .on_terminate = app_on_terminate,
                                             .on_button = app_on_button,
                                             .on_back = app_on_back,
                                             .on_settings = app_on_settings,
                                             .on_data = app_on_data,
                                             .on_picked = app_on_picked };
    standin_load();
    if (foreground) {
        standin_focus();
    }
}

static inline void test_open(bool with_place)
{
    standin_reset();
    standin_set("place", with_place ? "Equator" : "");
    standin_set("lat", "0");
    standin_set("lon", "0");
    test_load(true);
}

/* Call only from a parent that has never run an application handler. Each run gets
 * initial application memory; only the stand-in's host state survives between runs. */
static inline void test_run(void (*run)(void *), void *context)
{
    bool complete = standin_live(run, context);
    if (!complete) {
        fprintf(stderr, "AirTraffic run failed: %s\n", standin_fault());
    }
    assert(complete);
}

static inline void test_deliver(const char *json, int piece, int ending)
{
    standin_data(SAMPLE_POLL, -1, 200, json, (int)strlen(json), piece, ending, HOST_FAILED_NO_NETWORK);
}

static inline void test_sample(int tick, int total, const char *rows)
{
    char json[16384];
    int  n = snprintf(json, sizeof json, "{\"now\":%lld,\"total\":%d,\"ac\":[%s]}",
                      1773480000000LL + tick * 1000LL, total, rows);
    assert(n > 0 && n < (int)sizeof json);
    test_deliver(json, 17, STANDIN_WHOLE);
}

static inline void test_failed(void)
{
    standin_data(SAMPLE_POLL, -1, HOST_FAILED_NO_NETWORK, NULL, 0, 1, STANDIN_WHOLE, 0);
}

static inline void test_flights(int tick, int count)
{
    char rows[14000];
    int  used = 0;
    for (int i = 0; i < count; i++) {
        int n = snprintf(rows + used, sizeof rows - used,
                         "%s{\"lat\":0.05,\"lon\":0.%02d,\"onGround\":false,\"callsign\":\"F%02d\","
                         "\"hex\":\"%06x\",\"registration\":\"N-TEST\",\"origin\":\"EXAA\",\"dest\":\"EXBB\","
                         "\"typecode\":\"E190\",\"airlineIcao\":\"TST\",\"altBaro\":8250,"
                         "\"gs\":217.5,\"track\":42,\"distanceKm\":%d}",
                         i ? "," : "", 50 + i, i, (unsigned)i, 56 + i);
        assert(n > 0 && n < (int)sizeof rows - used);
        used += n;
    }
    rows[used] = 0;
    test_sample(tick, count, rows);
}

static inline void test_airport_names(void)
{
    const char *bodies[] = {
        "{\"airport\":{\"icao\":\"EXAA\",\"iata\":\"EXA\"},\"city\":{\"name\":\"Alpha\"}}",
        "{\"airport\":{\"icao\":\"EXBB\",\"iata\":\"EXB\"},\"city\":{\"name\":\"Bravo\"}}"
    };
    for (int i = 0; i < 2; i++) {
        standin_picked(AIRPORT_POLL, i, 200, bodies[i], (int)strlen(bodies[i]));
    }
}

static inline void test_model_name(void)
{
    const char body[] = "{\"typecode\":\"E190\",\"type\":{\"name\":\"Embraer 190\"}}";
    standin_picked(MODEL_POLL, -1, 200, body, sizeof body - 1);
}

static inline void test_url(int poll, int item, const char *expected)
{
    char url[256];
    assert(standin_poll_url(poll, item, url, sizeof url));
    assert(!strcmp(url, expected));
}

static inline void test_text(const char *expected)
{
    if (!strstr(standin()->draw_text, expected)) {
        fprintf(stderr, "Expected drawn text: %s\nRecorded drawing:\n%s", expected, standin()->draw_text);
    }
    assert(strstr(standin()->draw_text, expected));
}

/* Card headings are drawn one glyph at a time. Observe text regardless of call splitting. */
static inline void test_heading(const char *expected)
{
    char joined[STANDIN_DRAW_TEXT_BYTES];
    int  n = 0;
    for (const char *p = standin()->draw_text; *p; p++) {
        if (*p != '\n') {
            joined[n++] = *p;
        }
    }
    joined[n] = 0;
    assert(strstr(joined, expected));
}

static inline uint64_t test_frame(const char *place)
{
    uint64_t frame = standin_draw();
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], place));
    assert(!standin()->header_text[HOST_HEADER_RIGHT][0]);
    assert(!standin()->visible_failure);
    assert(!standin()->status_text[0][0] && !standin()->status_text[1][0]);
    char   lower[STANDIN_DRAW_TEXT_BYTES];
    size_t i = 0;
    for (; standin()->draw_text[i]; i++) {
        lower[i] = (char)tolower((unsigned char)standin()->draw_text[i]);
    }
    lower[i] = 0;
    const char *forbidden[] = { "offline", "failed", "updated", "loading", "partial", "no longer" };
    for (i = 0; i < sizeof forbidden / sizeof forbidden[0]; i++) {
        assert(!strstr(lower, forbidden[i]));
    }
    return frame;
}

static inline void test_credit(void)
{
    test_text("(c) map.flights, adsb.fi");
}
