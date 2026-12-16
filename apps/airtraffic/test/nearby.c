// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void test_opening(void *context)
{
    (void)context;
    test_open(true);
    assert(standin()->polls_run[SAMPLE_POLL] == 1);
    test_url(SAMPLE_POLL, -1, "https://map.flights/api/v1/near/0/0/478?limit=500");
    test_frame("Equator");
    test_credit();

    test_open(false);
    assert(standin()->polls_run[SAMPLE_POLL] == 0 && standin()->sends == 0);
    test_frame("");
    /* The host masks an unset required place with its own unrecorded setup notice.
     * Incomplete coordinates let the application's choose-place prompt be observed. */
    standin_set("place", "Equator");
    standin_set("lat", "");
    standin_settings();
    assert(standin()->polls_run[SAMPLE_POLL] == 0 && standin()->sends == 0);
    test_frame("Equator");
    test_text("Choose a location in settings");
}

static void test_complete_and_interrupted_answers(void *context)
{
    (void)context;
    test_open(true);
    uint64_t empty = test_frame("Equator");
    int      redraws = standin()->redraws;
    test_sample(0, 1, TEST_FLIGHT);
    assert(standin()->redraws > redraws);
    uint64_t complete = test_frame("Equator");
    assert(complete != empty);
    test_text("TEST123");
    test_credit();

    test_sample(1, 3,
                "false," TEST_FLIGHT ", {\"lat\":null,\"lon\":0,"
                "\"onGround\":false,\"callsign\":\"BROKEN\"}");
    assert(test_frame("Equator") == complete);
    assert(!strstr(standin()->draw_text, "BROKEN"));
    test_sample(2, 2, "false, {\"lat\":null,\"lon\":0,\"onGround\":false}");
    assert(test_frame("Equator") == complete);
    /* A complete but shorter-than-total answer adds no partial-list label. */
    test_sample(2, 50, TEST_FLIGHT);
    assert(test_frame("Equator") == complete);
    standin_press(BTN_OK);
    test_frame("Equator");
    test_text("TEST123\n");
    test_credit();
    test_failed();
    test_frame("Equator");
    test_text("TEST123\n");
    standin_press(BTN_BACK);

    const char replacement[] = "{\"now\":1773480003000,\"total\":1,\"ac\":[{\"lat\":0,\"lon\":-1,"
                               "\"onGround\":false,\"callsign\":\"NEW\"}]}";
    test_deliver(replacement, 1, STANDIN_CUT);
    assert(test_frame("Equator") == complete);
    test_failed();
    assert(test_frame("Equator") == complete);
    test_deliver(replacement, 11, STANDIN_FAILED);
    assert(test_frame("Equator") == complete);
    standin()->marks[0] = complete;
    standin()->marks[1] = empty;
    standin_leave();
}

static void test_restored_complete(void *context)
{
    (void)context;
    test_load(true);
    assert(test_frame("Equator") == standin()->marks[0]);
    test_sample(4, 0, "");
    assert(test_frame("Equator") == standin()->marks[1]);
    assert(!strstr(standin()->draw_text, "TEST123"));
    standin_leave();
}

static void test_restored_empty(void *context)
{
    (void)context;
    test_load(true);
    assert(test_frame("Equator") == standin()->marks[1]);
    standin_leave();
}

static void test_truncation_notice(void *context)
{
    (void)context;
    test_open(true);
    /* total over FLIGHTS_MAX: the map keeps the nearest only and says there is more. */
    test_sample(9, 600, TEST_FLIGHT);
    test_frame("Equator");
    test_text("More aircraft nearby");
    standin_leave();
}

int main(void)
{
    test_run(test_opening, NULL);
    test_run(test_complete_and_interrupted_answers, NULL);
    test_run(test_restored_complete, NULL);
    test_run(test_restored_empty, NULL);
    test_run(test_truncation_notice, NULL);
    return 0;
}
