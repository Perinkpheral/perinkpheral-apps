// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void expect_details(bool changed)
{
    test_frame("Equator");
    test_heading("TEST123/N-TEST");
    test_text("Alpha - Bravo (EXA-EXB)");
    test_text(changed ? "3048\n" : "2515\n"); /* Feet in metres. */
    test_text(changed ? "463\n" : "403\n");   /* Knots in km/h. */
    test_text(changed ? "135\n" : "42\n");
    test_text("TST\n");
    test_text("Embraer 190");
    test_credit();
}

static void test_live_details(void *context)
{
    (void)context;
    test_open(true);
    test_sample(0, 1, TEST_FLIGHT);
    assert(standin()->polls_run[AIRPORT_POLL] == 1);
    test_url(AIRPORT_POLL, 0, "https://map.flights/api/v1/airports/EXAA/card?lang=en");
    test_url(AIRPORT_POLL, 1, "https://map.flights/api/v1/airports/EXBB/card?lang=en");
    test_airport_names();
    int samples = standin()->polls_run[SAMPLE_POLL];
    standin_press(BTN_OK);
    test_frame("Equator");
    test_text("Alpha - Bravo");
    test_credit();
    standin_press(BTN_OK);
    assert(standin()->polls_run[SAMPLE_POLL] == samples);
    assert(standin()->polls_run[AIRPORT_POLL] == 1);
    assert(standin()->polls_run[MODEL_POLL] == 1);
    test_url(MODEL_POLL, -1, "https://map.flights/api/v1/aircraft/types/E190/facts");
    /* The ordinary sample supplied every detail, before the model name arrives. */
    test_frame("Equator");
    test_heading("TEST123/N-TEST");
    test_text("2515\n");
    test_text("403\n");
    test_text("E190\n");
    test_model_name();
    expect_details(false);

    for (int tick = 1; tick <= 3; tick++) {
        test_sample(tick, 1, TEST_FLIGHT);
        expect_details(false);
        assert(standin()->polls_run[SAMPLE_POLL] == samples);
        assert(standin()->polls_run[AIRPORT_POLL] == 1);
        assert(standin()->polls_run[MODEL_POLL] == 1);
    }
    standin_press(BTN_BACK);
    standin_press(BTN_OK);
    expect_details(false);
    assert(standin()->polls_run[AIRPORT_POLL] == 1);
    assert(standin()->polls_run[MODEL_POLL] == 1);

    /* The open card follows its flight when another aircraft comes first. Both have
     * the new readings, so the heading independently checks which flight is shown. */
    test_sample(4, 2,
                "{\"lat\":0.05,\"lon\":0.6,\"onGround\":false,\"callsign\":\"OTHER456\","
                "\"hex\":\"456def\",\"registration\":\"N-OTHER\",\"altBaro\":10000,\"gs\":250,\"track\":135},"
                "{\"lat\":0.05,\"lon\":0.5,\"onGround\":false,\"callsign\":\"TEST123\",\"hex\":\"123abc\","
                "\"registration\":\"N-TEST\",\"origin\":\"EXAA\",\"dest\":\"EXBB\",\"typecode\":\"E190\","
                "\"airlineIcao\":\"TST\",\"altBaro\":10000,\"gs\":250,\"track\":135,\"distanceKm\":56}");
    expect_details(true);
    uint64_t card = standin()->picture;
    test_sample(5, 0, "");
    expect_details(true);
    assert(standin()->picture == card); /* A departed flight keeps its last values. */
    test_failed();
    standin_pass(900000);
    assert(test_frame("Equator") == card);
    standin()->marks[0] = card;
    standin_leave();
}

static void test_restored_details(void *context)
{
    (void)context;
    test_load(true);
    expect_details(true);
    assert(standin()->picture == standin()->marks[0]);
    /* Airport and model names survive reload through the host's KV store. */
    assert(standin()->polls_run[AIRPORT_POLL] == 1);
    assert(standin()->polls_run[MODEL_POLL] == 1);
    standin_leave();
}

int main(void)
{
    test_run(test_live_details, NULL);
    test_run(test_restored_details, NULL);
    puts("airtraffic: changed card readings, flight identity and fresh-memory detail restore passed");
    return 0;
}
