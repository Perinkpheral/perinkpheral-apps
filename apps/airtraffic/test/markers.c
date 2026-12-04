// SPDX-License-Identifier: MIT
#include <assert.h>
#include <string.h>
#include "../traffic.c"
#include "../water.c"
#include "../card.c"
#include "../airtraffic.c"
#include "standin.h"

static void expect_label(const marker_t *m, int rows, const char *first, const char *second,
                         const char *third)
{
    char        lines[3][48];
    const char *expected[] = { first, second, third };
    assert(label_lines(m, lines) == rows);
    for (int i = 0; i < rows; i++) {
        assert(!strcmp(lines[i], expected[i]));
    }
}

int main(void)
{
    standin_reset();
    map.m_per_px = 2000;
    cache.header.count = FLIGHTS_MAX;
    for (int i = 0; i < 3; i++) {
        const char *names[] = { "ONE", "TWO", "THREE" };
        flight_t    f = { .x = 100, .y = 100, .estimated = i == 1, .distance_km = -1 };
        app_text_copy(f.callsign, sizeof f.callsign, names[i]);
        cache.flights[i] = flight_pack(&f, map.m_per_px);
    }
    marker_t groups[FLIGHTS_MAX] = { 0 };
    int      count = 0;
    group_flight(groups, &count, 100, 100, 0);
    expect_label(&groups[0], 1, "ONE", NULL, NULL);
    group_flight(groups, &count, 100 + 2 * CROSSHAIR_RADIUS, 100, 1);
    assert(count == 1);
    expect_label(&groups[0], 2, "ONE", "~TWO", NULL);
    group_flight(groups, &count, 99, 102, 2);
    expect_label(&groups[0], 3, "ONE", "~TWO", "1 more");
    group_flight(groups, &count, 100, 100 + 2 * CROSSHAIR_RADIUS + 1, 3);
    assert(count == 2);
    expect_label(&groups[1], 0, NULL, NULL, NULL);
    group_flight(groups, &count, 100, 100 + 2 * CROSSHAIR_RADIUS - 1, 4);
    assert(groups[1].count == 2 && groups[0].count == 3);
    expect_label(&groups[1], 2, app_string(STR_UNNAMED), app_string(STR_UNNAMED), NULL);

    /* On another page keep the whole group and surface the flight picked from the list. */
    scene.page = 1;
    scene.selected = 8;
    count = 0;
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        app_text_t name;
        flight_t   flight = { .x = 205, .y = 140, .distance_km = -1 };
        app_text_start(&name, flight.callsign, sizeof flight.callsign);
        app_text_add_number(&name, i);
        cache.flights[i] = flight_pack(&flight, map.m_per_px);
        group_flight(groups, &count, 205, 140, i);
    }
    assert(count == 1 && groups[0].count == FLIGHTS_MAX);
    expect_label(&groups[0], 3, "8", "5", "498 more");
    return 0;
}
