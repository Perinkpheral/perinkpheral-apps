/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../power.c"
#include "standin.h"

static void handlers(void)
{
    standin_handlers = (standin_handlers_t){ .on_load = app_on_load,
                                             .on_focus = app_on_focus,
                                             .on_terminate = app_on_terminate,
                                             .on_settings = app_on_settings,
                                             .on_data = app_on_data,
                                             .on_draw = app_on_draw,
                                             .on_timer = app_on_timer,
                                             .on_intent = app_on_intent };
}

static void averaging(void)
{
    cache = (cache_t){
        .version = STATE_VERSION, .zone = 0, .start = 1795906800, .interval = 900, .count = 24
    };
    /* EUR/MWh quarters: [10,20,30,40] -> 25; [-10,-20,-30,-40] -> -25.
     * Subsequent hours are 50, 100, 150, 200. Values below are hundredths. */
    const int32_t quarters[] = { 1000,  2000,  3000,  4000,  -1000, -2000, -3000, -4000,
                                 5000,  5000,  5000,  5000,  10000, 10000, 10000, 10000,
                                 15000, 15000, 15000, 15000, 20000, 20000, 20000, 20000 };
    for (int32_t i = 0; i < cache.count; i++) {
        cache.prices[i] = quarters[i];
    }
    int64_t price;
    assert(hourly_price(&cache, cache.start, &price) && price == 600000);
    assert(hourly_price(&cache, cache.start + 3600, &price) && price == -600000);
    /* (25 - 25 + 50)/3 = 16.6667; (25 - 25 + 50 + 100 + 150 + 200)/6 = 83.3333. */
    assert(average_price(cache.start, 3, &price) && price == 400000);
    assert(average_price(cache.start, 6, &price) && price == 2000000);
    /* At the end: only 150 and 200 exist, so either span gives 175. */
    assert(average_price(cache.start + 4 * 3600, 3, &price) && price == 4200000);
    assert(average_price(cache.start + 4 * 3600, 6, &price) && price == 4200000);
    assert(!average_price(cache.start + 6 * 3600, 3, &price));
    cache.count = 23;
    assert(!hourly_price(&cache, cache.start + 5 * 3600, &price));
    char text[24];
    euro_text(text, sizeof text, 16847 * 240LL);
    assert(strcmp(text, "0.17") == 0);
    euro_text(text, sizeof text, -1500 * 240LL);
    assert(strcmp(text, "-0.02") == 0);
    euro_text(text, sizeof text, -100 * 240LL);
    assert(strcmp(text, "-0.00") == 0);
    /* [4.99, 5, 5, 5] averages 4.9975 EUR/MWh: below half a cent per kWh.
     * Rounding the hourly mean to hundredths of EUR/MWh first would give a wrong 0.01. */
    cache.count = 4;
    cache.prices[0] = 499;
    cache.prices[1] = cache.prices[2] = cache.prices[3] = 500;
    assert(hourly_price(&cache, cache.start, &price) && price == 119940);
    euro_text(text, sizeof text, price);
    assert(strcmp(text, "0.00") == 0);
    /* Likewise across three hours: (4.99 + 5 + 5)/3 = 4.9966667, below 0.005 EUR/kWh. */
    cache.interval = 3600;
    cache.count = 3;
    assert(average_price(cache.start, 3, &price) && price == 119920);
    euro_text(text, sizeof text, price);
    assert(strcmp(text, "0.00") == 0);
}

/* The checks store another zone in test/check.json; these fixtures are Germany's. */
static void reset(void)
{
    standin_reset();
    standin_set("zone", "Germany (DE-LU)");
}

static void split_day(const char *file, int64_t now, int32_t hours, int32_t next_hours)
{
    reset();
    standin_clock(now);
    standin_load();
    FILE *input = fopen(file, "rb");
    assert(input != NULL);
    char   body[8192];
    size_t size = fread(body, 1, sizeof body, input);
    assert(!ferror(input) && feof(input));
    fclose(input);
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 7, STANDIN_WHOLE, 0);
    assert(cache.count == (hours + next_hours) * 4);
    day_t today, tomorrow;
    assert(local_day(0, &today) && today.count == hours);
    assert(local_day(1, &tomorrow) && tomorrow.count == next_hours);
    assert(today.end == tomorrow.start);
    day_prices(&cache, &today);
    day_prices(&cache, &tomorrow);
    for (int32_t i = 0; i < today.count; i++) {
        assert(today.present[i]);
    }
    for (int32_t i = 0; i < tomorrow.count; i++) {
        assert(tomorrow.present[i]);
    }
    /* The synthetic prices follow the prototype: local 00:00 is 98 EUR/MWh,
     * 01:00 is 92, 02:00 is 88, 03:00 is 85. */
    if (hours == 25) {
        assert(today.labels[2] == 2 && today.labels[3] == 2 && today.labels[4] == 3);
        assert(today.prices[2] == 2112000 && today.prices[3] == 2112000 && today.prices[4] == 2040000);
        assert(hourly_price(&cache, today.end - 3600, &today.prices[24]));
        assert(today.prices[24] == 2688000);
        assert(average_price(today.end - 3600, 3, &today.prices[0]));
        /* 23:00 today, 00:00 and 01:00 tomorrow: (112+98+92)/3 = 100.6667. */
        assert(today.prices[0] == 2416000);
    } else if (hours == 23) {
        assert(today.labels[1] == 1 && today.labels[2] == 3);
        assert(today.prices[1] == 2208000 && today.prices[2] == 2040000);
    }
    uint64_t frame = standin_draw();
    standin_leave();
    standin_restart();
    standin_load();
    assert(standin_draw() == frame);
}

static void timing(void)
{
    reset();
    standin_set("zone", "Germany (DE-LU)");
    standin_clock(1795968030); /* 16:00:30 UTC, 17:00:30 Berlin. */
    standin_load();
    standin_draw();
    /* Nothing fetched yet is loading, not a failure. */
    assert(cache.status == 0 && cache.count == 0 && !standin()->visible_failure);
    standin_focus();
    assert(standin_timer_left(HOUR_TIMER) == 3570000);
    /* Taking the screen asks nothing and sets no alarm; the refresh poll does. */
    assert(standin()->request_count == 0 && standin_alarms() == 0);
    standin_refresh(REFRESH_POLL);
    assert(standin()->request_count == 1);
    assert(strstr(standin()->requests[0].url, "bzn=DE-LU&start=2026-11-29&end=2026-11-30") != NULL);
    int32_t writes = standin()->store_writes;
    standin_leave();
    standin_load();
    standin_focus();
    assert(standin()->request_count == 1);
    assert(standin()->store_writes == writes);
    /* The server's Retry-After is kept, including across a backwards clock correction. */
    const standin_pair_t headers[] = { { "Retry-After", "7200" } };
    standin_answer_headers(headers, 1);
    standin_data(HOST_REQUEST_FIRST, -1, 429, "", 0, 1, STANDIN_WHOLE, 0);
    standin_pass(3600000);
    standin_clock(standin()->now - 86400);
    assert(!cooled_down());
    standin_leave();
    standin_load();
    assert(!cooled_down());
    standin_pass(3600000);
    assert(cooled_down());
}

static void publication(void)
{
    reset();
    standin_clock(1795950000); /* 11:00 UTC, 12:00 CET, before publication. */
    standin_load();
    standin_focus();
    standin_refresh(REFRESH_POLL);
    assert(standin()->request_count == 1);
    FILE *input = fopen("../../../tests/fixtures/power/today-only.json", "rb");
    assert(input != NULL);
    char   body[8192];
    size_t size = fread(body, 1, sizeof body, input);
    assert(!ferror(input) && feof(input));
    fclose(input);
    standin()->request_count = 0;
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 1000, STANDIN_WHOLE, 0);
    /* Before publication today's prices are enough. */
    standin_refresh(REFRESH_POLL);
    assert(standin()->request_count == 0);
    /* From 13:00 CET tomorrow is asked for at every due refresh until it arrives, whatever
     * became of the request before. */
    for (int32_t hour = 13; hour <= 15; hour++) {
        standin_pass(3600000);
        standin_timer(HOUR_TIMER);
        standin_refresh(REFRESH_POLL);
        assert(standin()->request_count == 1);
        standin()->request_count = 0;
        if (hour == 14) {
            standin_data(HOST_REQUEST_FIRST, -1, HOST_FAILED_NO_ANSWER, "", 0, 1, STANDIN_WHOLE, 0);
            standin_refresh(REFRESH_POLL);
            assert(standin()->request_count == 1);
            standin()->request_count = 0;
        }
        standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 1000, STANDIN_WHOLE, 0);
    }
    /* With both days kept nothing is asked. */
    input = fopen("../../../tests/fixtures/power/2026-11-29-30-de-lu.json", "rb");
    assert(input != NULL);
    size = fread(body, 1, sizeof body, input);
    assert(!ferror(input) && feof(input));
    fclose(input);
    standin_pass(3600000);
    standin_refresh(REFRESH_POLL);
    assert(standin()->request_count == 1);
    standin()->request_count = 0;
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 1000, STANDIN_WHOLE, 0);
    standin_pass(3600000);
    standin_refresh(REFRESH_POLL);
    assert(standin()->request_count == 0);
}

static void recovery(void)
{
    reset();
    standin_load();
    standin_focus();
    standin_refresh(REFRESH_POLL);
    FILE *input = fopen("../../../tests/fixtures/power/2026-11-29-30-de-lu.json", "rb");
    assert(input != NULL);
    char   body[8192];
    size_t size = fread(body, 1, sizeof body, input);
    assert(!ferror(input) && feof(input));
    fclose(input);
    standin()->request_count = 0; /* The OS dequeued this request for delivery. */
    standin_data(HOST_REQUEST_FIRST, -1, 503, "", 0, 1, STANDIN_WHOLE, 0);
    assert(cache.count == 0 && cache.status == 503);
    /* The next refresh asks at once: when it comes is Perinkpheral OS's. */
    standin_refresh(REFRESH_POLL);
    assert(standin()->request_count == 1);
    standin()->request_count = 0;
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 1, STANDIN_WHOLE, 0);
    assert(cache.count == 192 && cache.status == 200);
    cache_t good = cache;
    /* Incomplete and failed streams retain the complete cache, including across unload. */
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 7, STANDIN_CUT, 0);
    assert(same_bytes(&cache, &good, sizeof good));
    standin_leave();
    standin_load();
    assert(same_bytes(&cache, &good, sizeof good));
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 7, STANDIN_FAILED, HOST_FAILED_NO_ANSWER);
    assert(cache.count == 192 && cache.prices[0] == good.prices[0]);
    /* Hand-written schema failures on the raw path. */
    static const char *const bad[] = {
        "{}",
        "{\"unix_seconds\":[],\"price\":[]}",
        "{\"unix_seconds\":[1795906800,1795907700],\"price\":[1]}",
        "{\"unix_seconds\":[1795906800,1795907700],\"price\":[1,null]}",
        "{\"unix_seconds\":[1795906800,1795907700],\"price\":[1,999999999999999999999]}",
        "{\"unix_seconds\":[1795906800,1795907700],\"price\":[1,2]",
        "{\"unix_seconds\":[1795906800,1795907700],\"price\":[1,2]} trailing",
        "{\"unix_seconds\":[1795906800,1795907700,1795907700],\"price\":[1,2,3]}"
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        standin_data(HOST_REQUEST_FIRST, -1, 200, bad[i], (int32_t)strlen(bad[i]), 1, STANDIN_WHOLE, 0);
        assert(cache.status == HOST_FAILED_NO_ANSWER && cache.count == 192);
        assert(memcmp(cache.prices, good.prices, sizeof good.prices) == 0);
    }
    /* A subsequent complete answer recovers without replacing the instance. */
    standin_data(HOST_REQUEST_FIRST, -1, 200, body, (int32_t)size, 1000, STANDIN_WHOLE, 0);
    assert(same_bytes(&cache, &good, sizeof good));
    /* Two throttling answers each extend the server's delay; nothing is asked meanwhile. */
    const standin_pair_t headers[] = { { "Retry-After", "120" } };
    for (int32_t i = 0; i < 2; i++) {
        standin_answer_headers(headers, 1);
        standin_data(HOST_REQUEST_FIRST, -1, 429, "", 0, 1, STANDIN_WHOLE, 0);
        assert(!cooled_down());
        standin_pass(60000);
        standin_settings();
        standin_refresh(REFRESH_POLL);
        assert(standin()->request_count == 0);
    }
}

int main(void)
{
    handlers();
    reset();
    averaging();
    split_day("../../../tests/fixtures/power/autumn.json", 1792886400, 25, 24);
    split_day("../../../tests/fixtures/power/spring.json", 1774742400, 23, 24);
    split_day("../../../tests/fixtures/power/2026-11-29-30-de-lu.json", 1795968000, 24, 24);
    timing();
    publication();
    recovery();
    return 0;
}
