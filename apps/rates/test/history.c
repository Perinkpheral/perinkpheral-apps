// SPDX-License-Identifier: MIT
#include <assert.h>
#include <string.h>
#include "../history.c"
#include "../crypto.c"

static const pair_t yen_yuan = { "JPY", "CNY" };
static const char   header[] = "date,base,quote,rate\r\n";

static bool parse(const char *rows, history_t *history)
{
    char body[2048];
    strcpy(body, header);
    strcat(body, rows);
    return history_parse(body, &yen_yuan, history);
}

int main(void)
{
    pair_t pair;
    assert(pair_parse("jPy/cNy", &pair) && !strcmp(pair.base, "JPY") && !strcmp(pair.quote, "CNY"));
    assert(pair_parse("  jPy / cNy\t", &pair) && !strcmp(pair.base, "JPY") && !strcmp(pair.quote, "CNY"));
    assert(!pair_parse("jpy", &pair));
    assert(!pair_parse("USD", &pair));
    assert(!pair_parse("RUB", &pair));
    const char *bad[] = { "",        "EU",       "EURO",     "1SD/EUR", "USD/R", "USD/EUR/JPY", "EUR/EUR",
                          "usd-GBP", "US D/EUR", "USD/E UR", "USD /",   "/ EUR", " EUR / eur " };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(!pair_parse(bad[i], &pair));
    }

    history_t history;
    assert(parse("2024-02-29,JPY,CNY,0.04263\r\n2024-03-01,JPY,CNY,0.041678", &history));
    assert(history.count == 2 && history.day == app_days_from_date(2024, 3, 1));
    assert(history.decimals == 4 && history.values[0] == 426 && history.values[1] == 417);
    assert(parse("2026-12-02,JPY,CNY,0.000041293", &history));
    assert(history.decimals == 8 && history.values[0] == 4129);
    assert(parse("2026-12-02,JPY,CNY,5e-3", &history) && history.values[0] == 5000);
    assert(parse("", &history) && !history.count);
    char wrong_header[] = "rate,base,quote,date\n";
    assert(!history_parse(wrong_header, &yen_yuan, &history));
    const char *invalid[] = { "2025-02-29,JPY,CNY,1",
                              "2024-13-01,JPY,CNY,1",
                              "2024-01-01,CNY,JPY,1",
                              "2024-01-01,JPY,USD,1",
                              "2024-01-01,JPY,CNY,0",
                              "2024-01-01,JPY,CNY,-1",
                              "2024-01-01,JPY,CNY,",
                              "2024-01-01,JPY,CNY,null",
                              "2024-01-01,JPY,CNY,1e32",
                              "2024-01-01,JPY,CNY,1,2",
                              "2024-01-01,JPY,CNY,1\n2024-01-01,JPY,CNY,2",
                              "2024-02-01,JPY,CNY,1\n2024-01-31,JPY,CNY,2",
                              "2024-01-01,JPY,CNY,1\n2024-01-31,JPY,CNY,2" };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        assert(!parse(invalid[i], &history));
    }
    char url[128];
    history_url(url, sizeof url, &yen_yuan, app_days_from_date(2024, 3, 1));
    assert(!strcmp(url, "https://api.frankfurter.dev/v2/"
                        "rates.csv?providers=ECB,MNB&base=JPY&quotes=CNY&from=2024-02-01&to=2024-03-01"));
}
