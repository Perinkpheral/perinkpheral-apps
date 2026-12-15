// SPDX-License-Identifier: MIT
#include "behaviour.h"

int main(void)
{
    test_open(true);
    test_sample(0, 3,
                "{\"lat\":0.5,\"lon\":0.5,\"onGround\":false,\"callsign\":\"ONE\"},"
                "{\"lat\":0.5,\"lon\":0.51,\"onGround\":false,\"callsign\":\"TWO\",\"est\":true},"
                "{\"lat\":0.5,\"lon\":0.49,\"onGround\":false,\"callsign\":\"THREE\"}");
    test_frame("Equator");
    test_text("ONE\n~TWO\n1 more\n");
    assert(!strstr(standin()->draw_text, "THREE"));

    test_sample(1, 3,
                "{\"lat\":0.5,\"lon\":0.5,\"onGround\":false,\"callsign\":\"ONE\"},"
                "{\"lat\":0.5,\"lon\":-1,\"onGround\":false,\"callsign\":\"TWO\",\"est\":true},"
                "{\"lat\":-1,\"lon\":0.5,\"onGround\":false,\"callsign\":\"THREE\"}");
    test_frame("Equator");
    test_text("ONE\n");
    test_text("~TWO\n");
    test_text("THREE\n");
    assert(!strstr(standin()->draw_text, "more"));

    /* A group counts all flights and names its nearest, whatever the list has selected. */
    test_flights(2, 30);
    test_frame("Equator");
    test_text("28 more\n");
    standin_press(BTN_OK);
    for (int i = 0; i < 12; i++) {
        standin_press(BTN_DOWN);
    }
    standin_press(BTN_BACK);
    test_frame("Equator");
    test_text("F00\n");
    test_text("28 more\n");
    assert(!strstr(standin()->draw_text, "F12"));
    test_credit();
    test_sample(3, 2,
                "{\"lat\":0.5,\"lon\":0.5,\"onGround\":false},"
                "{\"lat\":0.5,\"lon\":0.51,\"onGround\":false}");
    test_frame("Equator");
    test_text("No callsign\nNo callsign\n");

    /* The marker bitmap follows the directions of the anchor flight: the plane of
     * its turn while they are known, the ring while they are not. */
    marker_t anchor = { .x = 200, .y = 120, .count = 1, .names = { 0, -1 } };
    int      size = 0;
    test_sample(4, 1, TEST_FLIGHT); /* track 42: nearest the nose up-right */
    assert(headings_valid);
    assert(!memcmp(marker_bits(&anchor, &size), plane_masters[1], PLANE_BYTES) && size == PLANE_SIZE);
    headings_valid = false; /* the directions of the kept sample are not in memory */
    assert(marker_bits(&anchor, &size) == ring && size == RING_SIZE);
    headings_valid = true;
    test_sample(5, 1, "{\"lat\":0.5,\"lon\":0.5,\"onGround\":false,\"callsign\":\"ONE\"}");
    assert(headings_valid);
    assert(marker_bits(&anchor, &size) == ring && size == RING_SIZE);

    /* A stored track picks the nearest of the eight directions. */
    assert(plane_direction(0) == 0 && plane_direction(11) == 0);    /* 0 and 22 degrees */
    assert(plane_direction(12) == 1 && plane_direction(22) == 1);   /* 24 and 44 degrees */
    assert(plane_direction(45) == 2 && plane_direction(90) == 4);   /* east and south */
    assert(plane_direction(157) == 7 && plane_direction(179) == 0); /* 314 and 358 degrees */

    /* Each master is symmetric about its own axis, so its turns are too. */
    for (int y = 0; y < PLANE_SIZE; y++) {
        for (int x = 0; x < PLANE_SIZE; x++) {
            assert(plane_bit(plane_masters[0], x, y) == plane_bit(plane_masters[0], 15 - x, y));
            assert(plane_bit(plane_masters[1], x, y) == plane_bit(plane_masters[1], 15 - y, 15 - x));
        }
    }
    /* Even directions turn the nose-up master, odd ones the nose-up-right one, by
     * whole quarter turns: every pixel lands on a pixel. */
    uint8_t turned[PLANE_COUNT][PLANE_BYTES];
    for (int d = 0; d < PLANE_COUNT; d++) {
        plane_turn(d, turned[d]);
    }
    assert(!memcmp(turned[0], plane_masters[0], PLANE_BYTES));
    assert(!memcmp(turned[1], plane_masters[1], PLANE_BYTES));
    for (int d = 2; d < PLANE_COUNT; d++) {
        for (int y = 0; y < PLANE_SIZE; y++) {
            for (int x = 0; x < PLANE_SIZE; x++) {
                assert(plane_bit(turned[d], x, y) == plane_bit(turned[d - 2], y, 15 - x));
            }
        }
    }
    return 0;
}
