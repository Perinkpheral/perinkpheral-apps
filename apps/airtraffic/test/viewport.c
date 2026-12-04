// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../traffic.c"
#include "../card.c"
#include "../airtraffic.c"
#include "standin.h"

#define ANSWER (HOST_DATA_FIRST | HOST_DATA_LAST)
static void answer(const char *json)
{
    app_on_data(0, (const uint8_t *)json, (int)strlen(json), ANSWER, 200);
}

static void sample(int64_t at, int count, const char *rows)
{
    char json[512];
    int  n = snprintf(json, sizeof json, "{\"now\":%lld,\"total\":%d,\"ac\":[%s]}", (long long)at * 1000,
                      count, rows);
    assert(n > 0 && n < (int)sizeof json);
    answer(json);
}

static void open_equator(int64_t now)
{
    standin_reset();
    standin_set("place", "Equator");
    standin_set("lat", "0");
    standin_set("lon", "0");
    standin()->now = now;
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_draw = app_on_draw;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_handlers.on_picked = app_on_picked;
    standin_load();
    standin_focus();
}

static void test_card_refresh(void)
{
    const int64_t now = 1796327377;
    const char
        *initial = "{\"onGround\":false,\"lat\":0,\"lon\":0,\"callsign\":\"FIRST\",\"hex\":\"123abc\"}";
    const char
        *changed = "{\"onGround\":false,\"lat\":0,\"lon\":0,\"callsign\":\"FIRST\",\"hex\":\"aabbcc\"},"
                   "{\"onGround\":false,\"lat\":0,\"lon\":0,\"callsign\":\"SECOND\",\"hex\":\"123abc\"}";
    open_equator(now);
    sample(now, 1, initial);
    app_on_button(BTN_DOWN_PRESSED);
    sample(now + 1, 2, changed);
    assert(scene.view == LIST_VIEW && scene.selected == 1);
    sample(now + 2, 1, initial);
    assert(scene.selected == 0);
    app_on_button(BTN_OK_PRESSED);
    assert(scene.card.ready && !scene.card.missing);
    sample(now + 3, 2, changed);
    assert(scene.selected == 1 && !strcmp(scene.card.info.hex, "123abc"));
    flight_t selected = flight_decode(scene.card.flight, map.m_per_px);
    assert(!strcmp(selected.callsign, "SECOND"));
    standin_draw();
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));

    standin()->now += 300;
    standin_draw();
    /* Neither age nor a failed update is reported: the header keeps the place. */
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));
    app_on_data(0, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    standin_draw();
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));
    sample(now + 4, 0, "");
    standin_draw();
    assert(scene.card.ready && scene.card.missing);
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));

    sample(now + 300, 2, changed);
    standin_draw();
    assert(scene.selected == 1 && scene.card.ready && !scene.card.missing);
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));
}

/* Leave the final chunk for the caller so buttons can be pressed during the reply. */
static void start_flights(int64_t at, int shift, int base, int count)
{
    char buf[128];
    int  n = snprintf(buf, sizeof buf, "{\"now\":%lld,\"total\":%d,\"ac\":[", (long long)at * 1000, count);
    app_on_data(0, (const uint8_t *)buf, n, HOST_DATA_FIRST, 200);
    for (int i = 0; i < count; i++) {
        int id = base + (shift + i) % count;
        n = snprintf(buf, sizeof buf,
                     "%s{\"lat\":0,\"lon\":0,\"onGround\":false,\"callsign\":\"T%d\","
                     "\"hex\":\"%06x\"}",
                     i ? "," : "", id, (unsigned)id);
        app_on_data(0, (const uint8_t *)buf, n, 0, 200);
    }
}

static void start_ten_flights(int64_t at, int shift, int base)
{
    start_flights(at, shift, base, 10);
}

static void finish_ten_flights(void)
{
    app_on_data(0, (const uint8_t *)"]}", 2, HOST_DATA_LAST, 200);
}

static void test_open_during_refresh(bool ready, bool still_visible)
{
    const int64_t now = 1796327377;
    /* More aircraft than the detail rows kept: the last one is outside them from the first row. */
    enum { COUNT = DETAIL_ROWS + 6 };
    open_equator(now);
    start_flights(now, 0, 0, COUNT);
    finish_ten_flights();
    start_flights(now + 1, 1, 0, COUNT);
    app_on_button(BTN_DOWN_PRESSED);
    if (!ready) {
        for (int i = 0; i < COUNT - 1; i++) {
            app_on_button(BTN_DOWN_PRESSED);
        }
    }
    app_on_button(BTN_OK_PRESSED);
    assert(scene.card.ready == ready && !scene.card.missing);
    int polls = standin()->polls_run[0];
    finish_ten_flights();
    standin_draw();
    assert(!scene.card.missing && scene.card.ready == ready && standin()->polls_run[0] == polls + 1);
    /* A card being confirmed keeps the place in the header. */
    assert(ready ? !strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator")
                 : strstr(standin()->draw_text, app_string(STR_LOADING)) != NULL);
    start_flights(now + 2, 1, still_visible ? 0 : COUNT, COUNT);
    finish_ten_flights();
    standin_draw();
    assert(scene.card.missing == !still_visible && standin()->polls_run[0] == polls + 1);
    if (still_visible) {
        char last[8];
        snprintf(last, sizeof last, "%06x", (unsigned)(COUNT - 1));
        assert(scene.card.ready && scene.selected == (ready ? COUNT - 1 : COUNT - 2));
        assert(!strcmp(scene.card.info.hex, ready ? "000000" : last));
    } else {
        /* The header keeps the place; only a card without data names the loss. */
        assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));
        assert(ready || strstr(standin()->draw_text, app_string(STR_GONE)));
    }
}

static void test_write_recovery(void)
{
    const int64_t now = 1796327377;
    open_equator(now);
    start_ten_flights(now, 0, 0);
    finish_ten_flights();
    assert(standin()->file_writes == 0);
    standin_leave();
    assert(standin()->file_writes == 1 && !dirty);
    standin_load();
    standin_focus();
    int saved = bank;
    standin()->refuse_writes = HOST_ERR_FAILED;
    standin()->write_failure_mode = STANDIN_WRITE_PARTIAL;
    for (int i = 1; i <= 3; i++) {
        start_ten_flights(now + i, 0, 10 * i);
        finish_ten_flights();
        char callsign[8];
        snprintf(callsign, sizeof callsign, "T%d", 10 * i);
        standin_draw();
        assert(strstr(standin()->draw_text, callsign));
        assert(bank == saved && dirty && cache.header.at == now + i);
        assert(standin()->file_writes == 1 && standin()->refused_writes == 0);
    }
    app_on_button(BTN_DOWN_PRESSED);
    app_on_button(BTN_OK_PRESSED);
    standin_draw();
    assert(!strcmp(standin()->header_text[HOST_HEADER_LEFT], "Equator"));
    assert(!strcmp(flight_decode(scene.card.flight, map.m_per_px).callsign, "T30"));

    start_ten_flights(now + 4, 0, 40);
    app_on_back();
    standin_draw();
    assert(strstr(standin()->draw_text, "T30") && !strstr(standin()->draw_text, "T40"));
    app_on_data(0, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    assert(cache.header.at == now + 3 && cache.header.status == HOST_FAILED_NO_NETWORK);
    standin_draw();
    assert(strstr(standin()->draw_text, "T30"));
    int logs = standin()->logs;
    standin_leave();
    assert(standin()->refused_writes == 1 && standin()->logs == logs + 1);
    standin_load();
    standin_focus();
    assert(cache.header.at == now && bank == saved);

    start_ten_flights(now + 5, 0, 50);
    finish_ten_flights();
    assert(dirty && cache.header.at == now + 5);
    start_ten_flights(now + 6, 0, 60);
    standin()->refuse_writes = 0;
    standin_leave();
    standin_load();
    standin_focus();
    assert(cache.header.at == now + 5 && cache.header.status == 200);
    standin_draw();
    assert(strstr(standin()->draw_text, "T50") && !strstr(standin()->draw_text, "T60"));

    standin()->refuse_writes = HOST_ERR_FAILED;
    start_ten_flights(now + 7, 0, 70);
    finish_ten_flights();
    standin_leave();
    standin_load();
    standin_focus();
    assert(cache.header.at == now + 5);
    standin()->refuse_writes = 0;
    start_ten_flights(now + 8, 0, 80);
    finish_ten_flights();
    assert(dirty && cache.header.at == now + 8 && cache.header.status == 200);
    standin_leave();
    standin_load();
    standin_focus();
    assert(cache.header.at == now + 8);
    standin_draw();
    assert(strstr(standin()->draw_text, "T80"));
    int writes = standin()->file_writes;
    start_ten_flights(now + 8, 0, 80);
    finish_ten_flights();
    standin_leave();
    assert(standin()->file_writes == writes);
}

static void test_background_delivery(void)
{
    const int64_t now = 1796327377;
    open_equator(now);
    sample(now, 1,
           "{\"lat\":0,\"lon\":0,\"onGround\":false,\"callsign\":\"FIRST\","
           "\"origin\":\"KJFK\",\"dest\":\"EGLL\"}");
    assert(standin()->polls_run[AIRPORT_EN] == 1);
    standin_leave();
    /* Off the screen, with the map left open, a sample is kept and saved once and no
     * names are requested. */
    int files = standin()->file_writes, stores = standin()->store_writes;
    int polls[4];
    memcpy(polls, standin()->polls_run, sizeof polls);
    standin_load();
    start_ten_flights(now + 1, 0, 10);
    finish_ten_flights();
    assert(!on_screen && !receiving && dirty && cache.header.at == now + 1 && cache.header.count == 10);
    assert(standin()->file_writes == files);
    standin_terminate();
    assert(standin()->file_writes == files + 1 && standin()->store_writes == stores);
    assert(!memcmp(polls, standin()->polls_run, sizeof polls));
    /* A changed query radius waits for the screen: the answer for the previous one is ignored. */
    standin_set("width", "200");
    stores = standin()->store_writes;
    files = standin()->file_writes;
    standin_load();
    start_ten_flights(now + 2, 0, 20);
    finish_ten_flights();
    assert(!dirty && !cache.header.count);
    standin_terminate();
    assert(standin()->file_writes == files && standin()->store_writes == stores);
    standin_load();
    standin_focus();
    assert(on_screen && reach_ready && app_setting_is("reach", "120"));
    assert(standin()->polls_run[0] == polls[0] + 1);
}

static void test_focus_refresh(void)
{
    const int64_t now = 1796327377;
    open_equator(now);
    assert(standin()->polls_run[0] == 1); /* No snapshot yet. */
    sample(now, 0, "");
    standin_leave();
    int         writes = standin()->file_writes;
    const char *choices[] = { "1 min", "5 min", "15 min" };
    const int   seconds[] = { 60, 300, 900 };
    for (int i = 0; i < 3; i++) {
        standin_set("every", choices[i]);
        for (int extra = 0; extra <= 1; extra++) {
            standin()->now = now + seconds[i] + extra;
            int polls = standin()->polls_run[0];
            standin_load();
            standin_focus();
            /* Every opening requests a sample: the snapshot carries no aircraft details. */
            assert(standin()->polls_run[0] == polls + 1);
            standin_leave();
            assert(standin()->file_writes == writes);
        }
    }
}

int main(void)
{
    open_equator(1796327377);
    const char *choices[] = { "200", "400", "600", "800" };
    const int   radii[] = { 120, 239, 358, 478 };
    for (int i = 0; i < 4; i++) {
        standin_set("width", choices[i]);
        app_on_settings();
        char url[128], expected[128];
        snprintf(expected, sizeof expected, "https://map.flights/api/v1/near/0/0/%d?limit=500", radii[i]);
        assert(standin_poll_url(0, -1, url, sizeof url) && !strcmp(url, expected));
        assert(map.m_per_px == 500 * (i + 1));
        int details = HOST_MAP_RELIEF | HOST_MAP_RIVERS | HOST_MAP_LAKES;
        assert(map.flags == (HOST_MAP_COASTLINE | (i < 2 ? details : 0)));
        int r = radii[i] * 1000;
        assert((int64_t)r * r >= (int64_t)map.m_per_px * map.m_per_px * (200 * 200 + 130 * 130));
    }
    /* All four corners are beyond the old 250 km circle. A point still
     * inside the API radius but north of the viewport must stay off the list. */
    const char corners[] =
        "{\"now\":1796327377000,\"total\":5,\"ac\":["
        "{\"lat\":2.15,\"lon\":3.5,\"callsign\":\"NE123456\",\"onGround\":false,\"distanceKm\":463},"
        "{\"lat\":2.15,\"lon\":-3.5,\"callsign\":\"NW\",\"onGround\":false},"
        "{\"lat\":-2.15,\"lon\":3.5,\"callsign\":\"SE\",\"onGround\":false},"
        "{\"lat\":-2.15,\"lon\":-3.5,\"callsign\":\"SW\",\"onGround\":false},"
        "{\"lat\":3,\"lon\":0,\"callsign\":\"OUT\",\"onGround\":false}]}";
    answer(corners);
    assert(cache.header.count == 4 && cache.header.status == 200);
    for (int i = 0; i < 4; i++) {
        flight_t f = flight_decode(cache.flights[i], map.m_per_px);
        assert(i % 2 ? f.x < 10 : f.x > 390);
        assert(i < 2 ? f.y < 10 : f.y > MAP_H - 10);
    }
    const flight_t first = flight_decode(cache.flights[0], map.m_per_px);
    assert(!strcmp(first.callsign, "NE123456") && first.distance_km == 463);
    standin_leave();
    standin_load();
    standin_focus();
    int old_bank = bank;
    /* A torn write of the next snapshot leaves the last one usable. */
    standin()->refuse_writes = HOST_ERR_FAILED;
    standin()->write_failure_mode = STANDIN_WRITE_PARTIAL;
    answer("{\"now\":1796327378000,\"total\":0,\"ac\":[]}");
    standin_leave();
    assert(bank == old_bank);
    standin()->refuse_writes = 0;
    standin_load();
    standin_focus();
    assert(cache.header.count == 4 && bank == old_bank);
    standin_set("width", "200");
    app_on_settings();
    assert(!cache.header.count && !cache.header.at);
    answer(corners);
    assert(!cache.header.count && cache.header.status == 200);
    /* All 500 provider records survive an unload after leaving the screen. */
    const char header[] = "{\"now\":1796327380000,\"total\":504,\"ac\":[";
    app_on_data(0, (const uint8_t *)header, sizeof header - 1, HOST_DATA_FIRST, 200);
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        char row[100];
        int n = snprintf(row, sizeof row, "%s{\"onGround\":false,\"lat\":0,\"lon\":0,\"callsign\":\"A%03d\"}",
                         i ? "," : "", i);
        app_on_data(0, (const uint8_t *)row, n, 0, 200);
    }
    app_on_data(0, (const uint8_t *)"]}", 2, HOST_DATA_LAST, 200);
    standin_leave();
    standin_load();
    standin_focus();
    assert(cache.header.count == FLIGHTS_MAX && cache.header.limited && page_count() == 100);
    flight_t last = flight_decode(cache.flights[FLIGHTS_MAX - 1], map.m_per_px);
    assert(!strcmp(last.callsign, "A499"));
    test_card_refresh();
    test_open_during_refresh(true, true);
    test_open_during_refresh(true, false);
    test_open_during_refresh(false, true);
    test_open_during_refresh(false, false);
    test_write_recovery();
    test_background_delivery();
    test_focus_refresh();
    return 0;
}
