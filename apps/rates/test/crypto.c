// SPDX-License-Identifier: MIT
#include "fixture.h"

/* Two daily closes of one symbol against the anchor, days 20789 and 20790. */
static const char candles[] = "[[1796169600000,\"40000.0\",\"41000.0\",\"39000.0\",\"40000.00000000\","
                              "\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\"],"
                              "[1796256000000,\"41000.0\",\"42000.0\",\"40000.0\",\"41000.00000000\","
                              "\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\"]]";

/* The same two days at other closes: a quote leg, and a base leg far above
 * the tiny ones, for the crosses no fixed-point window can hold. */
static const char candles_quote[] =
    "[[1796169600000,\"2000.0\",\"2000.0\",\"2000.0\",\"2000.00000000\",\"1\"],"
    "[1796256000000,\"2100.0\",\"2100.0\",\"2100.0\",\"2100.00000000\",\"1\"]]";
static const char candles_high[] =
    "[[1796169600000,\"85000.0\",\"85000.0\",\"85000.0\",\"85000.00000000\",\"1\"],"
    "[1796256000000,\"86000.0\",\"86000.0\",\"86000.0\",\"86000.00000000\",\"1\"]]";
static const char candles_low[] =
    "[[1796169600000,\"0.00001\",\"0.00001\",\"0.00001\",\"0.00001000\",\"1\"],"
    "[1796256000000,\"0.000011\",\"0.000011\",\"0.000011\",\"0.00001100\",\"1\"]]";
/* Days the source no longer publishes: two days before the test clock. */
static const char candles_stale[] =
    "[[1795305600000,\"30000.0\",\"30000.0\",\"30000.0\",\"30000.00000000\",\"1\"],"
    "[1795392000000,\"31000.0\",\"31000.0\",\"31000.0\",\"31000.00000000\",\"1\"]]";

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
    /* An unknown leg stays above the fiat tag space, not inside it. */
    assert(pair_request_id(&pair) > HOST_REQUEST_FIRST + 2 * FIAT_TAG_MAX);
    assert(pair_parse("ZZZ/ZXP", &pair) && pair_request_id(&pair) < HOST_REQUEST_FIRST + 2 * FIAT_TAG_MAX);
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
    assert(crypto_combine(&history, &constant, &rate) == 1);
    assert(rate.day == 20790 && rate.count == 2 && rate.decimals == 4);
    assert(rate.values[0] == 400000000 && rate.values[1] == 410000000);

    history_t wrong = history;
    wrong.day = 20789; /* the two legs must end on one day */
    assert(crypto_combine(&wrong, &constant, &rate) == 0);

    /* Crosses beyond the int32 window are refused, not wrapped: 85000 over
     * 0.00001 reads as a rate near 8.5e9, eight decimals cannot hold it. */
    history_t high, low;
    char      body_high[sizeof candles_high], body_low[sizeof candles_low];
    strcpy(body_high, candles_high);
    strcpy(body_low, candles_low);
    assert(crypto_leg_parse(body_high, &high));
    assert(crypto_leg_parse(body_low, &low));
    assert(crypto_combine(&high, &low, &rate) == -1);
    assert(crypto_combine(&low, &high, &rate) == -1);

    /* The stored value rounds, so the band just above INT32_MAX is refused
     * too, while the exact bound stays. */
    char edge[sizeof candles];
    strcpy(edge, "[[1796169600000,\"1\",\"1\",\"1\",\"2147483647.50000000\",\"1\"]]");
    assert(!crypto_leg_parse(edge, &history));
    strcpy(edge, "[[1796169600000,\"1\",\"1\",\"1\",\"2147483647.00000000\",\"1\"]]");
    assert(crypto_leg_parse(edge, &history));
    assert(history.count == 1 && history.decimals == 0 && history.values[0] == 2147483647);
    history_t band_base = { .day = 20790, .decimals = 7, .count = 2, .values = { 1717986918, 1717986918 } };
    history_t band_quote = { .day = 20790, .decimals = 8, .count = 2, .values = { 8, 8 } };
    assert(crypto_combine(&band_base, &band_quote, &rate) == -1);

    /* A stamp past the year 2100 horizon is malformed, like the rest. */
    strcpy(edge, "[[4102444800000,\"1\",\"2\",\"3\",\"4\"]]");
    assert(!crypto_leg_parse(edge, &history));

    /* A gap in the days means the leg is not one window. */
    strcpy(edge, "[[1796169600000,\"1\",\"1\",\"1\",\"40000.00000000\",\"1\"],"
                 "[1796342400000,\"1\",\"1\",\"1\",\"40000.00000000\",\"1\"]]");
    assert(!crypto_leg_parse(edge, &history));

    /* A younger leg shortens the window to the days both span. */
    history_t old;
    char      body_old[sizeof candles];
    strcpy(body_old, candles);
    assert(crypto_leg_parse(body_old, &old));
    history_t young = { .day = 20790, .decimals = 4, .count = 1, .values = { 400000000 } };
    assert(crypto_combine(&old, &young, &rate) == 1);
    assert(rate.count == 1 && rate.values[0] == 102500000);
}

static void start(const char *codes)
{
    standin_reset();
    standin_clock(1796342400LL);
    standin_handlers.on_draw = app_on_draw;
    standin_set("codes", codes);
    app_on_load();
    app_on_focus();
}

/* Any delivery to another application unloads this one, on the screen too:
 * the instance that reads an answer is not the one that asked. */
static void reload(void)
{
    app_on_blur();
    app_on_terminate();
    app_on_load();
    app_on_focus();
}

static bool asked(int32_t tag)
{
    for (int32_t i = 0; i < standin()->request_count; i++) {
        if (standin()->requests[i].tag == tag) {
            return true;
        }
    }
    return false;
}

static void reloaded_between_answers(void)
{
    /* One leg and the anchor: the anchor is known from the pair itself. */
    start("BTC/USD\nUSD/BTC");
    app_on_data(0, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
    assert(standin()->request_count == 2 && asked(pairs[0].id) && asked(pairs[1].id + 1));
    reload();
    deliver(pairs[0].id, candles, 200);
    expect_screen("41000.0000");
    reload();
    deliver(pairs[1].id + 1, candles, 200);
    assert(find_quote(pairs[1].id)->history.count == 2);
    /* 1 / 41000, the last close. */
    assert(find_quote(pairs[1].id)->history.values[1] == 2439);

    /* Two legs: the base leg waits in the store for the quote leg, and the
     * pairs take turns, so one kept leg serves them all. */
    start("EUR/BTC\nETH/BTC\nBTC/USD");
    app_on_data(0, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
    assert(standin()->request_count == 2 && asked(pairs[0].id) && asked(pairs[2].id));
    reload();
    deliver(pairs[0].id, candles, 200);
    assert(standin()->request_count == 3 && asked(pairs[0].id + 1) && !find_quote(pairs[0].id));
    reload();
    deliver(pairs[0].id + 1, candles_quote, 200);
    /* The price is the last close of both legs, 41000 over 2100. */
    expect_screen("19.52380952");
    assert(find_quote(pairs[0].id)->history.values[1] == 1952380952);
    /* The first pair is whole: the second one starts. */
    assert(standin()->request_count == 4 && asked(pairs[1].id));
    reload();
    deliver(pairs[1].id, candles_high, 200);
    reload();
    deliver(pairs[1].id + 1, candles, 200);
    /* 86000 over 41000. */
    assert(find_quote(pairs[1].id)->history.values[1] == 209756098);
    assert(find_quote(pairs[0].id)->history.values[1] == 1952380952);

    /* A failed base leg ends its pair with the failure and lets the next
     * pair go; no quote leg is asked for. */
    start("EUR/BTC\nETH/BTC");
    app_on_data(0, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
    reload();
    app_on_data(pairs[0].id, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_TIMEOUT);
    assert(find_quote(pairs[0].id)->status == HOST_FAILED_NO_ANSWER);
    assert(!asked(pairs[0].id + 1) && asked(pairs[1].id));
}

static void kept_leg_of_another_pair(void)
{
    /* A late quote leg of a pair whose base leg is not the kept one must
     * not be divided against a stranger's: a failure, never a price. */
    start("EUR/BTC\nETH/BTC");
    app_on_data(0, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
    deliver(pairs[0].id, candles, 200);
    reload();
    deliver(pairs[1].id + 1, candles_quote, 200);
    assert(find_quote(pairs[1].id)->status == HOST_FAILED_NO_ANSWER);
    assert(!find_quote(pairs[1].id)->history.count);
    /* The first pair still ends with its own kept leg. */
    deliver(pairs[0].id + 1, candles_quote, 200);
    assert(find_quote(pairs[0].id)->history.values[1] == 1952380952);

    /* An answer under a tag no request of the pair uses changes nothing. */
    start("BTC/USD");
    deliver(pairs[0].id + 1, candles, 200);
    assert(!find_quote(pairs[0].id));
}

int main(void)
{
    test_parse();
    test_leg();

    standin_reset();
    standin_clock(1796342400LL); /* a clock after the candles below */
    standin_handlers.on_draw = app_on_draw;
    standin_set("codes", "BTC/USD\nRUB/BTC\nEUR/BTC\nUSD/USDT\nUSD/JPY");
    app_on_load();
    app_on_focus();

    /* The refresh asks for the legs the source can answer and refuses the
     * combination it knows no candles of. */
    app_on_data(0, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
    expect_screen("BTC / USD");

    /* A completed but unparseable body is a server problem: the transient
     * failure status, not the permanent no-rate one, as the fiat path. */
    deliver(pairs[0].id, "not candles", 200);
    assert(find_quote(pairs[0].id)->status == HOST_FAILED_NO_ANSWER);

    deliver(pairs[0].id, candles, 200);
    expect_screen("41000.0000");
    /* The caption names the crypto source, not the fiat one. */
    assert(strstr(standin()->draw_text, app_string(STR_SOURCE_CRYPTO)));

    app_on_button(BTN_DOWN_PRESSED);
    expect_screen("RUB / BTC");
    expect_screen(app_string(STR_UNAVAILABLE));

    app_on_button(BTN_DOWN_PRESSED);
    expect_screen("EUR / BTC");
    /* A leg the source stopped publishing is a permanent no-rate. */
    deliver(pairs[2].id, candles_stale, 200);
    assert(find_quote(pairs[2].id)->status == 404);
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

    reloaded_between_answers();
    kept_leg_of_another_pair();
    return 0;
}
