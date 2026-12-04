// SPDX-License-Identifier: MIT
#include "behaviour.h"

int main(void)
{
    const int buttons[] = { BTN_OK, BTN_UP, BTN_DOWN };
    for (size_t button = 0; button < sizeof buttons / sizeof buttons[0]; button++) {
        test_open(true);
        /* The provider's nearest-first answer stays ordered by distance in the list. */
        test_sample(
            0, 3,
            "{\"lat\":0,\"lon\":0.1,\"onGround\":false,\"callsign\":\"NEAR\",\"distanceKm\":11}," TEST_FLIGHT
            ","
            "{\"lat\":0,\"lon\":1,\"onGround\":false,\"callsign\":\"FAR\",\"distanceKm\":111}");
        test_airport_names();
        uint64_t map_picture = test_frame("Equator");
        standin_press(buttons[button]);
        uint64_t first_row = test_frame("Equator");
        assert(first_row != map_picture);
        test_credit();
        const char *near = strstr(standin()->draw_text, "NEAR\n");
        const char *middle = strstr(standin()->draw_text, "TEST123\n");
        const char *far = strstr(standin()->draw_text, "FAR\n");
        assert(near && middle && far && near < middle && middle < far);
        test_text("11 km\n");
        test_text("56 km\n");
        test_text("111 km\n");
        standin_press(BTN_DOWN);
        assert(test_frame("Equator") != first_row); /* The selection is drawn differently. */
        standin_press(BTN_UP);
        assert(test_frame("Equator") == first_row);
        standin_press(BTN_DOWN);
        int samples = standin()->polls_run[SAMPLE_POLL];
        standin_press(BTN_OK);
        test_frame("Equator");
        test_heading("TEST123/N-TEST");
        test_text("2515\n");
        assert(standin()->polls_run[SAMPLE_POLL] == samples);
        standin_press(BTN_BACK);
        test_frame("Equator");
        test_text("NEAR\n");
        standin_press(BTN_BACK);
        /* The map labels the nearest aircraft, whatever the list had selected. */
        test_frame("Equator");
        test_text("TEST123\n");
        standin_press(BTN_OK);
        standin_press(BTN_OK);
        test_frame("Equator");
        test_heading("TEST123/N-TEST");
    }
    return 0;
}
