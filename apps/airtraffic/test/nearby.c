// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../traffic.c"
#include "../card.c"
#include "../airtraffic.c"
#include "standin.h"

#define SNAPSHOT "{\"now\":1796317097560,\"total\":4,\"ac\":["
#define GROUND   "{\"onGround\":true,\"callsign\":\"PARKED\"}"
#define OBSERVED                                                                                             \
    "{\"lon\":30.1,\"lat\":60.2,\"onGround\":false,\"callsign\":\" ABC12  \",\"distanceKm\":32.1}"
#define ESTIMATED "{\"est\":true,\"callsign\":\"CDE34\",\"lat\":60,\"lon\":30,\"onGround\":false}"
#define UNNAMED   "{\"onGround\":false,\"callsign\":null,\"lon\":31,\"lat\":59}"
static const char sample[] = SNAPSHOT GROUND "," OBSERVED "," ESTIMATED "," UNNAMED "]}";

int main(void)
{
    map = (host_map_t){ .w = MAP_W,
                        .h = MAP_H,
                        .lat_e6 = 59934300,
                        .lon_e6 = 30335100,
                        .m_per_px = 2000,
                        .projection = HOST_MAP_AEQD };
    const traffic_t *tracks;
    for (size_t stride = 1; stride <= sizeof sample; stride++) {
        traffic_begin(&map, cache.flights);
        for (size_t at = 0; at < strlen(sample); at += stride) {
            size_t left = strlen(sample) - at;
            traffic_feed(sample + at, (int32_t)(left < stride ? left : stride));
        }
        tracks = traffic_finish();
        assert(tracks && tracks->count == 3);
        flight_t first = flight_decode(tracks->flights[0], map.m_per_px);
        flight_t second = flight_decode(tracks->flights[1], map.m_per_px);
        flight_t third = flight_decode(tracks->flights[2], map.m_per_px);
        assert(!strcmp(first.callsign, "ABC12") && !first.estimated);
        assert(!strcmp(second.callsign, "CDE34") && second.estimated);
        assert(!third.callsign[0] && !third.estimated);
    }
    traffic_watch(12, 0, "");
    traffic_begin(&map, cache.flights);
    const char busy[] = "{\"now\":1796317097560,\"total\":500,\"ac\":[";
    traffic_feed(busy, sizeof busy - 1);
    for (int i = 0; i < 500; i++) {
        if (i) {
            traffic_feed(",", 1);
        }
        const char *row = i < 400 ? GROUND : OBSERVED;
        traffic_feed(row, (int32_t)strlen(row));
    }
    traffic_feed("]}", 2);
    tracks = traffic_finish();
    assert(tracks && tracks->count == 100);
    traffic_publish();
    assert(!traffic_detail(12 - PREFETCH_ROWS - 1, tracks->at) &&
           traffic_detail(12 - PREFETCH_ROWS, tracks->at));
    int beyond = 12 - PREFETCH_ROWS + DETAIL_ROWS;
    assert(traffic_detail(beyond - 1, tracks->at) && !traffic_detail(beyond, tracks->at));
    standin_reset();
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_draw = app_on_draw;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_set("place", "Saint Petersburg");
    standin_set("lat", "59.9343");
    standin_set("lon", "30.3351");
    standin_load();
    standin_focus();
    app_on_data(0, (const uint8_t *)sample, sizeof sample - 1, HOST_DATA_FIRST | HOST_DATA_LAST, 200);
    assert(cache.header.count == 3 && cache.header.status == 200);
    assert(flight_decode(cache.flights[0], map.m_per_px).distance_km == 32);
    assert(flight_decode(cache.flights[2], map.m_per_px).distance_km == -1);
    const char broken_rows[] = "{\"now\":1796317197560,\"total\":1,\"ac\":[false]}";
    int64_t    last_update = cache.header.at;
    app_on_data(0, (const uint8_t *)broken_rows, sizeof broken_rows - 1, HOST_DATA_FIRST | HOST_DATA_LAST,
                200);
    assert(cache.header.status == HOST_FAILED_NO_ANSWER && cache.header.at == last_update);
    assert(cache.header.count == 3 && flight_decode(cache.flights[0], map.m_per_px).distance_km == 32);
    standin_draw();
    assert(strstr(standin()->draw_text, "ABC12"));
    standin_leave();
    standin_load();
    standin_focus();
    assert(cache.header.count == 3 && cache.header.at == last_update);
    /* A partially received replacement must never change the aircraft on screen. */
    packed_flight_t first = cache.flights[0];
    const char      partial[] = SNAPSHOT ESTIMATED ",";
    app_on_data(0, (const uint8_t *)partial, sizeof partial - 1, HOST_DATA_FIRST, 200);
    assert(receiving && staging.flights[0] != first && cache.flights[0] == first);
    app_on_data(0, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    assert(!receiving && cache.flights[0] == first);
    app_on_button(BTN_UP_PRESSED);
    assert(scene.view == LIST_VIEW && scene.selected == 0);
    for (int i = 0; i < 5; i++) {
        app_on_button(BTN_DOWN_PRESSED);
    }
    assert(scene.selected == 2);
    app_on_back();
    assert(scene.view == MAP_VIEW);
    app_on_data(0, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    assert(cache.header.count == 3 && cache.header.status == HOST_FAILED_NO_NETWORK);
    app_on_data(0, (const uint8_t *)partial, sizeof partial - 1, HOST_DATA_FIRST, 200);
    assert(receiving);
    standin_set("place", "Tokyo");
    standin_set("lat", "35.6762");
    standin_set("lon", "139.6503");
    app_on_settings();
    assert(!receiving && placed && !cache.header.count && !cache.header.at);
    app_on_data(0, (const uint8_t *)"]}", 2, HOST_DATA_LAST, 200);
    assert(!cache.header.count && !cache.header.at);
    standin_leave();
    standin_load();
    standin_focus();
    assert(!cache.header.count && !cache.header.at);
    const char empty[] = "{\"now\":1796317097560,\"total\":0,\"ac\":[]}";
    app_on_data(0, (const uint8_t *)empty, sizeof empty - 1, HOST_DATA_FIRST | HOST_DATA_LAST, 200);
    assert(cache.header.status == 200 && cache.header.at && !cache.header.count);
    standin_leave();
    standin()->refuse_reads = HOST_ERR_FAILED;
    standin_load();
    standin_focus();
    assert(!readable);
    standin()->refuse_reads = 0;
    app_on_data(0, (const uint8_t *)empty, sizeof empty - 1, HOST_DATA_FIRST | HOST_DATA_LAST, 200);
    assert(readable && placed && cache.header.status == 200 && cache.header.at);
    standin_set("place", "");
    app_on_settings();
    assert(!placed);
    return 0;
}
