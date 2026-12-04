// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void test_scrolled_answers(bool return_to_map)
{
    test_open(true);
    test_flights(0, 30);
    test_airport_names();
    standin_press(BTN_OK);
    /* F00 is initially selected. Twelve DOWN presses select F12. */
    for (int i = 0; i < 12; i++) {
        standin_press(BTN_DOWN);
    }
    test_frame("Equator");
    test_text("F12\n");
    if (return_to_map) {
        standin_press(BTN_BACK);
    }
    test_flights(1, 30);
    test_airport_names();
    int samples = standin()->polls_run[SAMPLE_POLL];
    int airports = standin()->polls_run[AIRPORT_POLL];
    for (int tick = 2; tick <= 5; tick++) {
        test_flights(tick, 30);
        test_frame("Equator");
        test_text(return_to_map ? "F00\n" : "F12\n");
        test_credit();
        if (standin()->polls_run[SAMPLE_POLL] != samples) {
            fprintf(stderr, "%s after scrolling to F12: answer %d requested another sample (%d -> %d)\n",
                    return_to_map ? "map" : "list", tick, samples, standin()->polls_run[SAMPLE_POLL]);
        }
        assert(standin()->polls_run[SAMPLE_POLL] == samples);
        assert(standin()->polls_run[AIRPORT_POLL] == airports);
    }
    if (return_to_map) {
        standin_press(BTN_OK);
    }
    standin_press(BTN_OK);
    test_frame("Equator");
    test_heading("F12/N-TEST");
    test_text("2515\n");
    assert(standin()->polls_run[SAMPLE_POLL] == samples);
}

int main(void)
{
    test_scrolled_answers(true);
    test_scrolled_answers(false);
    return 0;
}
