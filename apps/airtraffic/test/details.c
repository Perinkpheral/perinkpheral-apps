// SPDX-License-Identifier: MIT
#include "behaviour.h"

static void expect_details(void)
{
    test_frame("Equator");
    test_heading("TEST123/N-TEST");
    test_text("Alpha - Bravo (EXA-EXB)");
    test_text("2515\n"); /* 8,250 ft in metres. */
    test_text("403\n");  /* 217.5 kt in km/h. */
    test_text("42\n");
    test_text("TST\n");
    test_text("Embraer 190");
    test_credit();
}

int main(void)
{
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
    expect_details();
    uint64_t card = standin()->picture;

    for (int tick = 1; tick <= 3; tick++) {
        test_sample(tick, 1, TEST_FLIGHT);
        expect_details();
        assert(standin()->polls_run[SAMPLE_POLL] == samples);
        assert(standin()->polls_run[AIRPORT_POLL] == 1);
        assert(standin()->polls_run[MODEL_POLL] == 1);
    }
    standin_press(BTN_BACK);
    standin_press(BTN_OK);
    expect_details();
    assert(standin()->polls_run[AIRPORT_POLL] == 1);
    assert(standin()->polls_run[MODEL_POLL] == 1);

    test_sample(4, 0, "");
    expect_details();
    assert(standin()->picture == card); /* A departed flight keeps its last values. */
    test_failed();
    standin_pass(900000);
    assert(test_frame("Equator") == card);
    test_reload();
    expect_details();
    assert(standin()->picture == card);
    /* Airport and model names survive reload through the host's KV store. */
    assert(standin()->polls_run[AIRPORT_POLL] == 1);
    assert(standin()->polls_run[MODEL_POLL] == 1);
    return 0;
}
