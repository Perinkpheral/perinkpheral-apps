// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../traffic.c"
#include "../card.c"
#include "../airtraffic.c"
#include "standin.h"

/* The synthetic reply below contains 8,250 ft and 217.5 kt. */
enum { EXPECTED_ALTITUDE_M = 2515, EXPECTED_SPEED_KMH = 403 };

static void nearby(int64_t now, bool moved)
{
    char part[350];
    int  n = snprintf(part, sizeof part, "{\"now\":%lld,\"total\":20,\"ac\":[", (long long)now * 1000);
    app_on_data(0, (const uint8_t *)part, n, HOST_DATA_FIRST, 200);
    for (int row = 0; row < 20; row++) {
        int id = moved ? 19 - row : row;
        n = snprintf(part, sizeof part,
                     "%s{\"lat\":0.04,\"lon\":0.05,\"onGround\":false,\"callsign\":\"F%d\",\"hex\":\"%06x\","
                     "\"registration\":%s,\"origin\":\"EXAA\",\"dest\":\"EXBB\",\"typecode\":\"E190\","
                     "\"airlineIcao\":%s,\"altBaro\":8250,"
                     "\"gs\":217.5,\"track\":42,\"distanceKm\":7.1}",
                     row ? "," : "", id, id,
                     id == 0    ? "null"
                     : id == 16 ? "\"TEST-16\""
                                : "\"TEST-01\"",
                     id == 0    ? "\"TST\""
                     : id == 16 ? "\"DUM\""
                     : id == 2  ? "\"AB1\""
                     : id == 3  ? "\"TOOLONG\""
                                : "null");
        app_on_data(0, (const uint8_t *)part, n, 0, 200);
    }
    app_on_data(0, (const uint8_t *)"]}", 2, HOST_DATA_LAST, 200);
}

static void airport_reply(const char *code)
{
    char body[120];
    int  length = snprintf(body, sizeof body, "{\"airport\":{\"icao\":\"%s\"},\"city\":{\"name\":\"City\"}}",
                           code);
    standin_picked(AIRPORT_EN, 0, 200, body, length);
}

static void late_airport_reply(void)
{
    const route_t flights[] = {
        { "KJFK", "EGLL" }, { "RJTT", "LFPG" }, { "OMDB", "ULLI" }, { "VIDP", "VABB" }
    };
    const route_t *rows[LIST_ROWS];
    for (int i = 0; i < LIST_ROWS; i++) {
        rows[i] = &flights[i];
    }
    assert(!routes_request_names(rows, LIST_ROWS));
    for (int i = 0; i < LIST_ROWS; i++) {
        airport_reply(flights[i].origin);
        airport_reply(flights[i].dest);
    }
    airport_reply("LATE");
    for (int i = 0; i < LIST_ROWS; i++) {
        assert(lookup_name(AIRPORT_EN, flights[i].origin) && lookup_name(AIRPORT_EN, flights[i].dest));
    }
    assert(!lookup_name(AIRPORT_EN, "LATE"));
}

int main(void)
{
    standin_reset();
    standin_set("place", "Test");
    standin_set("lat", "0");
    standin_set("lon", "0");
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_draw = app_on_draw;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_handlers.on_picked = app_on_picked;
    standin_load();
    standin_focus();
    const char named[] =
        "{\"airport\":{\"icao\":\"EXBB\",\"iata\":\"EXB\"},\"city\":{\"name\":\"Example City\"}}";
    standin_picked(AIRPORT_EN, 0, 200, named, sizeof named - 1);
    const lookup_t *port = lookup_name(AIRPORT_EN, "EXBB");
    assert(port && !strcmp(port->iata, "EXB"));
    const char missing[] = "{\"airport\":{\"icao\":\"EGXX\",\"iata\":null},\"city\":{\"name\":\"Town\"}}";
    standin_picked(AIRPORT_EN, 1, 200, missing, sizeof missing - 1);
    port = lookup_name(AIRPORT_EN, "EGXX");
    assert(port && !port->iata[0] && !strcmp(port->name, "Town"));
    route_t        outgoing = { .origin = "EXAA", .dest = "EXBB" };
    route_t        incoming = { .dest = "EXCC" };
    const route_t *rows[] = { &outgoing, &incoming, &outgoing, NULL };
    assert(routes_request_names(rows, LIST_ROWS));
    assert(app_setting_is("ports", "EXAA\nEXCC"));
    const int64_t now = 1773480000;
    nearby(now, false);
    assert(scene.view == MAP_VIEW && app_setting_is("ports", "EXAA"));
    airport_reply("EXAA");
    int airport_polls = standin()->polls_run[AIRPORT_EN];
    /* OK opens the list from the map, as UP and DOWN do. */
    app_on_button(BTN_OK_PRESSED);
    assert(scene.view == LIST_VIEW && scene.selected == 0);
    app_on_back();
    assert(scene.view == MAP_VIEW);
    app_on_button(BTN_DOWN_PRESSED);
    assert(scene.view == LIST_VIEW && scene.selected == 0);
    standin_draw();
    assert(strstr(standin()->draw_text, "City - Example City"));
    assert(!strcmp(list_route(1)->origin, "EXAA"));
    app_on_button(BTN_OK_PRESSED);
    assert(scene.view == CARD_VIEW && scene.card.ready);
    assert(standin()->polls_run[AIRPORT_EN] == airport_polls);
    standin_draw();
    assert(strstr(standin()->draw_text, "City - Example City"));
    assert(scene.card.info.altitude == EXPECTED_ALTITUDE_M && scene.card.info.speed == EXPECTED_SPEED_KMH &&
           scene.card.info.track == 42);
    assert(!strcmp(scene.card.info.airline, "TST"));
    assert(!traffic_detail(1, now)->airline[0]);
    assert(!traffic_detail(2, now)->airline[0]);
    assert(!traffic_detail(3, now)->airline[0]);
    assert(!strcmp(scene.card.info.route.origin, "EXAA"));
    assert(!scene.card.info.registration[0]);
    assert(!strcmp(traffic_detail(1, now)->registration, "TEST-01"));
    app_on_back();
    for (int i = 0; i < 16; i++) {
        app_on_button(BTN_DOWN_PRESSED);
    }
    /* As after a load from the snapshot: no details are held until the next answer. */
    traffic_reset();
    app_on_button(BTN_OK_PRESSED);
    assert(scene.view == CARD_VIEW && !scene.card.ready);
    /* The selected aircraft moved to another row before the reply. */
    nearby(now + 1, true);
    assert(scene.card.ready && !strcmp(scene.card.info.hex, "000010") && scene.selected == 3);
    assert(!strcmp(scene.card.info.registration, "TEST-16"));
    standin_leave();
    standin_load();
    standin_focus();
    assert(scene.view == CARD_VIEW && !strcmp(scene.card.info.hex, "000010") &&
           scene.card.info.speed == EXPECTED_SPEED_KMH);
    assert(!strcmp(scene.card.info.registration, "TEST-16"));
    app_on_data(0, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    assert(scene.card.ready && scene.card.info.altitude == EXPECTED_ALTITUDE_M);
    assert(!strcmp(scene.card.info.airline, "DUM"));
    app_on_back();
    assert(scene.view == LIST_VIEW && scene.selected == 3);
    app_on_back();
    assert(scene.view == MAP_VIEW);
    app_on_button(BTN_UP_PRESSED);
    assert(scene.view == LIST_VIEW && scene.selected == 3);
    char address[8];
    read_address(address, "~ABCDEF");
    assert(!strcmp(address, "~abcdef"));
    read_address(address, "12345x");
    assert(!address[0]);
    read_address(address, "null");
    assert(!address[0]);
    late_airport_reply();
    scene.view = CARD_VIEW;
    scene.card = (flight_card_t){ .ready = true };
    standin_draw();
    assert(strstr(standin()->draw_text, app_string(STR_NO_ROUTE)));
    scene.card.ready = false;
    standin_draw();
    assert(!strstr(standin()->draw_text, app_string(STR_NO_ROUTE)));
    return 0;
}
