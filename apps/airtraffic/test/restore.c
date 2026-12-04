// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void test_map_and_list_restore(void)
{
    test_open(true);
    test_flights(0, 30);
    test_airport_names();
    uint64_t map_picture = test_frame("Equator");
    test_reload();
    assert(test_frame("Equator") == map_picture);
    standin_press(BTN_OK);
    for (int i = 0; i < 12; i++) {
        standin_press(BTN_DOWN);
    }
    test_flights(1, 30);
    uint64_t list_picture = test_frame("Equator");
    test_text("F12\n");
    test_reload();
    assert(test_frame("Equator") == list_picture);
    /* Opening the restored row confirms the selection, beyond just the visible page. */
    standin_press(BTN_OK);
    test_flights(2, 30);
    test_model_name();
    test_frame("Equator");
    test_heading("F12/N-TEST");
    uint64_t card_picture = standin()->picture;
    test_reload();
    assert(test_frame("Equator") == card_picture);
    test_heading("F12/N-TEST");
    test_text("2515\n");
    test_credit();
    standin_press(BTN_BACK);
    standin_press(BTN_BACK);
    map_picture = test_frame("Equator");
    test_text("F12\n");
    test_reload();
    assert(test_frame("Equator") == map_picture);
    /* A fresh stack still restores the persisted aircraft without a network answer. */
    standin_leave();
    standin_forget_session();
    standin_load();
    standin_focus();
    test_frame("Equator");
    test_text("F00\n");
    assert(!strstr(standin()->draw_text, "Altitude"));
}

static void test_background_delivery(void)
{
    for (int leave_list = 0; leave_list <= 1; leave_list++) {
        test_open(true);
        test_sample(0, 1, TEST_FLIGHT);
        test_airport_names();
        if (leave_list) {
            standin_press(BTN_OK);
        }
        test_frame("Equator");
        standin_leave();
        /* Load without focus, just as the host does to deliver a background poll. */
        standin_load();
        test_sample(1, 1,
                    "{\"lat\":0,\"lon\":-0.5,\"onGround\":false,\"callsign\":\"NEW123\","
                    "\"origin\":\"EXAA\",\"dest\":\"EXBB\"}");
        standin_terminate();
        standin_load();
        standin_focus();
        uint64_t updated = test_frame("Equator");
        test_text("NEW123\n");
        assert(!strstr(standin()->draw_text, "TEST123"));
        test_credit();
        standin_leave();
        standin_load();
        test_failed();
        standin_terminate();
        standin_load();
        standin_focus();
        assert(test_frame("Equator") == updated);
        test_text("NEW123\n");
    }
}

int main(void)
{
    test_map_and_list_restore();
    test_background_delivery();
    return 0;
}
