// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void test_new_view(void *context)
{
    bool change_place = *(const bool *)context;
    test_open(true);
    test_sample(0, 1, TEST_FLIGHT);
    test_frame("Equator");
    test_text("TEST123\n");
    /* A replacement in pieces belongs to the old view too. */
    const char partial[] = "{\"now\":1773480001000,\"total\":1,\"ac\":[" TEST_FLIGHT "]}";
    test_deliver(partial, 1, STANDIN_CUT);
    if (change_place) {
        standin_set("place", "Tokyo");
        standin_set("lat", "35.6762");
        standin_set("lon", "139.6503");
    } else {
        standin_set("width", "200");
    }
    int redraws = standin()->redraws;
    standin_settings();
    assert(standin()->redraws > redraws);
    const char *place = change_place ? "Tokyo" : "Equator";
    test_frame(place);
    assert(!strstr(standin()->draw_text, "TEST123"));
    test_credit();
    test_url(SAMPLE_POLL, -1,
             change_place ? "https://map.flights/api/v1/near/35.6762/139.6503/478?limit=500"
                          : "https://map.flights/api/v1/near/0/0/120?limit=500");
    standin_leave();
}

static void test_restored_view(void *context)
{
    bool        change_place = *(const bool *)context;
    const char *place = change_place ? "Tokyo" : "Equator";
    test_load(true);
    test_frame(place);
    assert(!strstr(standin()->draw_text, "TEST123"));
    standin_leave();
}

static void test_failed_snapshot_write(void *context)
{
    int step = *(const int *)context;
    if (step == 0) {
        test_open(true);
        test_sample(0, 1, TEST_FLIGHT);
        standin()->marks[0] = test_frame("Equator");
    } else {
        test_load(true);
        assert(test_frame("Equator") == standin()->marks[step == 3 ? 1 : 0]);
        if (step == 1) {
            standin()->refuse_writes = HOST_ERR_FAILED;
            standin()->write_failure_mode = STANDIN_WRITE_PARTIAL;
            test_sample(1, 0, "");
            assert(test_frame("Equator") != standin()->marks[0]);
        } else if (step == 2) {
            test_text("TEST123\n");
            test_sample(2, 0, "");
            standin()->marks[1] = test_frame("Equator");
        }
    }
    standin_leave();
}

int main(void)
{
    for (int change = 0; change <= 1; change++) {
        bool change_place = change != 0;
        test_run(test_new_view, &change_place);
        test_run(test_restored_view, &change_place);
    }
    for (int step = 0; step <= 3; step++) {
        if (step == 2) {
            standin()->refuse_writes = 0;
        }
        test_run(test_failed_snapshot_write, &step);
    }
    puts("airtraffic: changed views and partial-write recovery passed with fresh app memory");
    return 0;
}
