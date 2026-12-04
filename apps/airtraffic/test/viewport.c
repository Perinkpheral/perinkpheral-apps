// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void test_new_view(bool change_place)
{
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
    test_reload();
    test_frame(place);
    assert(!strstr(standin()->draw_text, "TEST123"));
}

static void test_failed_snapshot_write(void)
{
    test_open(true);
    test_sample(0, 1, TEST_FLIGHT);
    uint64_t saved = test_frame("Equator");
    test_reload();
    assert(test_frame("Equator") == saved);
    standin()->refuse_writes = HOST_ERR_FAILED;
    standin()->write_failure_mode = STANDIN_WRITE_PARTIAL;
    test_sample(1, 0, "");
    assert(test_frame("Equator") != saved);
    standin_leave();
    standin()->refuse_writes = 0;
    standin_load();
    standin_focus();
    assert(test_frame("Equator") == saved);
    test_text("TEST123\n");
    test_sample(2, 0, "");
    uint64_t empty = test_frame("Equator");
    test_reload();
    assert(test_frame("Equator") == empty);
}

int main(void)
{
    test_new_view(true);
    test_new_view(false);
    test_failed_snapshot_write();
    return 0;
}
