// SPDX-License-Identifier: MIT
#include "fixture.h"

int main(void)
{
    standin_reset();
    standin_set("codes", "USD / EUR\nEUR\nusd/eur\nJPY / CNY\nBAD/123");
    app_on_load();
    assert(pair_count == 4);
    int id = pairs[0].id;
    refresh(0);
    assert(!pairs[1].id && standin()->request_count == 2);
    assert(strstr(standin()->requests[0].url, "base=USD&quotes=EUR&from="));
    assert(strstr(standin()->requests[1].url, "base=JPY&quotes=CNY&from="));

    app_on_data(id, (const uint8_t *)usd, 5, HOST_DATA_FIRST, 200);
    app_on_load();
    app_on_data(id, (const uint8_t *)usd + 5, sizeof usd - 6, HOST_DATA_LAST, 0);
    assert(!find_quote(id));

    for (int i = 0; i < (int)sizeof usd - 1; i++) {
        int flags = (i == 0 ? HOST_DATA_FIRST : 0) | (i == sizeof usd - 2 ? HOST_DATA_LAST : 0);
        app_on_data(id, (const uint8_t *)usd + i, 1, flags, i == 0 ? 200 : 0);
    }
    const quote_t *quote = find_quote(id);
    assert(quote && quote->history.count == 2 && quote->history.values[1] == 9212);
    int writes = standin()->store_writes;
    deliver(id, usd, 200);
    deliver(id, CSV_HEADER "2026-11-30,USD,EUR,0.4", 200);
    deliver(id, CSV_HEADER "2026-12-02,EUR,USD,2", 200);
    deliver(id, CSV_HEADER, 200);
    app_on_data(id, NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_NETWORK);
    assert(standin()->store_writes == writes && quote->history.count == 2);

    deliver(id, CSV_HEADER "2099-01-01,USD,EUR,4", 200);
    assert(quote->history.values[1] == 9212);
    char oversized[2048] = { 'x' };
    app_on_data(id, (const uint8_t *)oversized, sizeof oversized, HOST_DATA_FIRST | HOST_DATA_LAST, 200);
    const char nul[] = CSV_HEADER "2026-12-02,USD,EUR,0.1"
                                  "\0"
                                  "junk";
    app_on_data(id, (const uint8_t *)nul, sizeof nul - 1, HOST_DATA_FIRST | HOST_DATA_LAST, 200);
    assert(standin()->store_writes == writes);
    app_on_data(id, (const uint8_t *)usd, 1, HOST_DATA_FIRST, 200);
    standin_set("codes", "JPY/CNY\nUSD/EUR");
    app_on_settings();
    app_on_data(id, (const uint8_t *)usd + 1, sizeof usd - 2, HOST_DATA_LAST, 200);
    assert(standin()->store_writes == writes);
    app_on_load();
    assert(pairs[1].id == id && find_quote(id)->history.values[1] == 9212);
    int yen = pairs[0].id;
    deliver(yen, CSV_HEADER, 200);
    assert(!find_quote(yen)->history.count && find_quote(yen)->status == 200);
    standin_set("codes", "EUR/USD");
    app_on_settings();
    deliver(id, CSV_HEADER "2026-12-02,USD,EUR,0.12", 200);
    assert(!find_quote(pairs[0].id));
    assert(find_quote(id)->history.values[1] == 9212);
    deliver(pairs[0].id, CSV_HEADER "2026-12-02,EUR,USD,1.08", 200);
    assert(find_quote(pairs[0].id)->history.values[0] == 10800);
}
