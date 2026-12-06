// SPDX-License-Identifier: MIT
#include "fixture.h"

/* Two daily closes of one symbol against the anchor, days 20789 and 20790. */
static const char candles[] = "[[1796169600000,\"40000.0\",\"41000.0\",\"39000.0\",\"40000.00000000\","
                              "\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\"],"
                              "[1796256000000,\"41000.0\",\"42000.0\",\"40000.0\",\"41000.00000000\","
                              "\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\"]]";

static void expect_screen(const char *text)
{
    standin_draw();
    assert(strstr(standin()->draw_text, text));
}

static void test_parse(void)
{
    pair_t pair;
    assert(!pair_parse("FOOBAR/USD", &pair));
    assert(!pair_parse("BTC/", &pair));
    assert(pair_parse("eur/usd", &pair) && !pair_is_crypto(&pair));
    /* EUR / USD keeps the six base-26 digits of the old scheme. */
    int32_t fiat_id = pair_request_id(&pair);
    int32_t value = 0;
    for (const char *code = "EURUSD"; *code; code++) {
        value = value * 26 + (*code - 'A');
    }
    assert(fiat_id == HOST_REQUEST_FIRST + 2 * value);
    assert(pair_parse("BTC/USD", &pair) && pair_is_crypto(&pair));
    assert(crypto_leg(pair.base) == 1 && crypto_leg(pair.quote) == 0);
    int32_t crypto_id = pair_request_id(&pair);
    assert(crypto_id % 2 == 0 && crypto_id > HOST_REQUEST_FIRST + 2 * FIAT_TAG_MAX);
    assert(pair_parse("USD/BTC", &pair) && pair_request_id(&pair) == crypto_request_id(0, 1));
    assert(pair_parse("USDT/BTC", &pair) && crypto_leg(pair.base) == 0);
    assert(pair_parse("RUB/BTC", &pair) && pair_is_crypto(&pair) && crypto_leg(pair.base) < 0);
    assert(pair_parse("EUR/BTC", &pair) && crypto_leg(pair.base) == 1 + CRYPTO_SYMBOLS_MAX);
}

static void test_leg(void)
{
    char url[96];
    crypto_leg_url(url, sizeof url, 1);
    assert(strstr(url, "symbol=BTCUSDT&interval=1d&limit=30"));
    crypto_leg_url(url, sizeof url, 1 + CRYPTO_SYMBOLS_MAX);
    assert(strstr(url, "symbol=EURUSDT"));

    history_t history;
    assert(!crypto_leg_parse("{}", &history));
    assert(!crypto_leg_parse("[[1796169600000,\"40000\"]]", &history));
    char body[sizeof candles];
    strcpy(body, candles);
    assert(crypto_leg_parse(body, &history));
    assert(history.count == 2 && history.day == 20790 && history.decimals == 4);
    assert(history.values[0] == 400000000 && history.values[1] == 410000000);

    history_t constant;
    crypto_leg_constant(&constant, &history);
    assert(constant.day == 20790 && constant.count == 2 && constant.decimals == 8);
    assert(constant.values[0] == 100000000);

    history_t rate;
    assert(crypto_combine(&history, &constant, &rate));
    assert(rate.day == 20790 && rate.count == 2 && rate.decimals == 4);
    assert(rate.values[0] == 400000000 && rate.values[1] == 410000000);

    history_t wrong = history;
    wrong.count = 1;
    assert(!crypto_combine(&wrong, &constant, &rate));
}

int main(void)
{
    test_parse();
    test_leg();

    standin_reset();
    standin_handlers.on_draw = app_on_draw;
    standin_set("codes", "BTC/USD\nRUB/BTC\nEUR/BTC\nUSD/USDT\nUSD/JPY");
    app_on_load();
    app_on_focus();

    /* The refresh asks for the legs the source can answer and refuses the
     * combination it knows no candles of. */
    app_on_data(0, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
    expect_screen("BTC / USD");

    deliver(pairs[0].id, candles, 200);
    expect_screen("41000.0000");

    app_on_button(BTN_DOWN_PRESSED);
    expect_screen("RUB / BTC");
    expect_screen(app_string(STR_UNAVAILABLE));

    app_on_button(BTN_DOWN_PRESSED);
    expect_screen("EUR / BTC");
    deliver(pairs[2].id, candles, 200);
    deliver(pairs[2].id + 1, candles, 200);
    /* The same candles on both legs read as a rate of one. */
    expect_screen("1.00000000");

    app_on_button(BTN_DOWN_PRESSED);
    /* Both sides are the anchor: no candles exist, the screen says so at
     * once instead of loading forever. */
    expect_screen("USD / USDT");
    expect_screen(app_string(STR_UNAVAILABLE));

    app_on_button(BTN_DOWN_PRESSED);
    expect_screen("USD / JPY");
    return 0;
}