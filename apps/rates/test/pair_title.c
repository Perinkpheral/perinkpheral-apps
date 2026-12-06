// SPDX-License-Identifier: MIT
#include "fixture.h"

static void expect_title(const char *pair)
{
    standin_draw();
    assert(strstr(standin()->draw_text, pair));
}

int main(void)
{
    standin_reset();
    standin_handlers.on_draw = app_on_draw;
    standin_set("codes", "EUR/RUB\nRUB/EUR\nUSD/EUR");
    app_on_load();
    app_on_focus();
    expect_title("EUR / RUB");
    deliver(pairs[0].id, CSV_HEADER "2026-12-02,EUR,RUB,90.16", 200);
    expect_title("EUR / RUB");
    app_on_button(BTN_DOWN_PRESSED);
    deliver(pairs[1].id, "", 404);
    expect_title("RUB / EUR");
    app_on_button(BTN_DOWN_PRESSED);
    app_on_data(pairs[2].id, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    expect_title("USD / EUR");
    standin()->refuse_writes = HOST_ERR_FAILED;
    deliver(pairs[2].id, usd, 200);
    expect_title("USD / EUR");
    assert(strstr(standin()->draw_text, "0.9212"));
    assert(strstr(standin()->draw_text, app_string(STR_SAVE_FAILED)));
    assert(strstr(standin()->draw_text, app_string(STR_SOURCE_FIAT)));
    app_on_button(BTN_UP_PRESSED);
    app_on_button(BTN_UP_PRESSED);
    expect_title("EUR / RUB");
    assert(strstr(standin()->draw_text, "90.1600"));
    standin()->refuse_writes = HOST_OK;
    deliver(pairs[2].id, usd, 200);
    expect_title("EUR / RUB");
    assert(!strstr(standin()->draw_text, app_string(STR_SAVE_FAILED)));
}
