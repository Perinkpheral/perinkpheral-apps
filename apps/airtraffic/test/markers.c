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
    return 0;
}
