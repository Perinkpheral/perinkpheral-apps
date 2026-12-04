// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void test_map_and_list_restore(void *context)
{
    int step = *(const int *)context;
    if (step == 0) {
        test_open(true);
        test_flights(0, 30);
        test_airport_names();
    } else {
        test_load(true);
        assert(test_frame("Equator") == standin()->marks[0]);
    }

    if (step == 1) {
        standin_press(BTN_OK);
        for (int i = 0; i < 12; i++) {
            standin_press(BTN_DOWN);
        }
        test_flights(1, 30);
        test_frame("Equator");
        test_text("F12\n");
    } else if (step == 2) {
        /* Opening the restored row confirms the selection, beyond the visible page. */
        standin_press(BTN_OK);
        test_flights(2, 30);
        test_model_name();
        test_frame("Equator");
        test_heading("F12/N-TEST");
    } else if (step == 3) {
        test_heading("F12/N-TEST");
        test_text("2515\n");
        test_credit();
        standin_press(BTN_BACK);
        standin_press(BTN_BACK);
        test_frame("Equator");
        test_text("F12\n");
    }
    standin()->marks[0] = test_frame("Equator");
    standin_leave();
}

static void test_fresh_stack(void *context)
{
    (void)context;
    /* No retained session and no network answer: only the persisted aircraft remain. */
    test_load(true);
    test_frame("Equator");
    test_text("F00\n");
    assert(!strstr(standin()->draw_text, "Altitude"));
    standin_leave();
}

static void test_prepare_background(void *context)
{
    test_open(true);
    test_sample(0, 1, TEST_FLIGHT);
    test_airport_names();
    if (*(const int *)context) {
        standin_press(BTN_OK);
    }
    test_frame("Equator");
    standin_leave();
}

static void test_background_sample(void *context)
{
    (void)context;
    /* Load without focus, just as the host does to deliver a background poll. */
    test_load(false);
    test_sample(1, 1,
                "{\"lat\":0,\"lon\":-0.5,\"onGround\":false,\"callsign\":\"NEW123\","
                "\"origin\":\"EXAA\",\"dest\":\"EXBB\"}");
    standin_terminate();
}

static void test_updated_frame(void *context)
{
    (void)context;
    test_load(true);
    standin()->marks[0] = test_frame("Equator");
    test_text("NEW123\n");
    assert(!strstr(standin()->draw_text, "TEST123"));
    test_credit();
    standin_leave();
}

static void test_background_failure(void *context)
{
    (void)context;
    test_load(false);
    test_failed();
    standin_terminate();
}

static void test_kept_frame(void *context)
{
    (void)context;
    test_load(true);
    assert(test_frame("Equator") == standin()->marks[0]);
    test_text("NEW123\n");
    standin_leave();
}

int main(void)
{
    /* The parent never calls a handler, so each child starts with initial app memory. */
    for (int step = 0; step <= 4; step++) {
        test_run(test_map_and_list_restore, &step);
    }
    standin_forget_session();
    test_run(test_fresh_stack, NULL);
    for (int leave_list = 0; leave_list <= 1; leave_list++) {
        test_run(test_prepare_background, &leave_list);
        test_run(test_background_sample, NULL);
        test_run(test_updated_frame, NULL);
        test_run(test_background_failure, NULL);
        test_run(test_kept_frame, NULL);
    }
    puts("airtraffic: map, list, card, new-stack and background restores passed with fresh app memory");
    return 0;
}
