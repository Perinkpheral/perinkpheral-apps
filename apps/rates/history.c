/* SPDX-License-Identifier: MIT */
#include "history.h"
#include "app_days.h"
#include "app_fixed.h"
#include "app_values.h"
#include "crypto.h"
#include "host_api.h"

/* Three to six letters, uppercased, or -1. Longer codes only exist for
 * crypto symbols, which the table in crypto.c must know. */
static int32_t code(const char *text, char out[CODE_MAX + 1])
{
    int32_t length = 0;
    for (;;) {
        char c = text[length];
        if (c >= 'a' && c <= 'z') {
            c += 'A' - 'a';
        }
        if (c < 'A' || c > 'Z' || length >= CODE_MAX) {
            break;
        }
        out[length++] = c;
    }
    out[length] = 0;
    if (length < 3 || (length > 3 && !crypto_known(out))) {
        return -1;
    }
    return length;
}

static const char *skip_spaces(const char *text)
{
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    return text;
}

bool pair_parse(const char *item, pair_t *pair)
{
    item = skip_spaces(item);
    int32_t base_length = code(item, pair->base);
    if (base_length < 0) {
        return false;
    }
    item = skip_spaces(item + base_length);
    if (*item != '/') {
        return false;
    }
    item = skip_spaces(item + 1);
    int32_t quote_length = code(item, pair->quote);
    return quote_length > 0 && *skip_spaces(item + quote_length) == '\0' &&
           !app_text_equal(pair->base, pair->quote);
}

/* Fiat pairs keep their six base-26 digits; crypto pairs take a tag space
 * above them for every leg, unknown ones included, so saved quotes of one
 * kind never collide with the other. */
int32_t pair_request_id(const pair_t *pair)
{
    if (pair_is_crypto(pair)) {
        return crypto_request_id(crypto_leg(pair->base), crypto_leg(pair->quote));
    }
    int32_t value = 0;
    for (int i = 0; i < 3; i++) {
        value = value * 26 + (pair->base[i] - 'A');
    }
    for (int i = 0; i < 3; i++) {
        value = value * 26 + (pair->quote[i] - 'A');
    }
    return HOST_REQUEST_FIRST + 2 * value;
}

static void iso_date(app_text_t *text, int32_t day)
{
    int32_t y, m, d;
    app_date_from_days(day, &y, &m, &d);
    app_text_add_number(text, y);
    app_text_add(text, "-");
    app_text_add_padded(text, m, 2);
    app_text_add(text, "-");
    app_text_add_padded(text, d, 2);
}

void history_url(char *url, int32_t size, const pair_t *pair, int32_t day)
{
    app_text_t text;
    app_text_start(&text, url, size);
    app_text_add(&text, "https://api.frankfurter.dev/v2/rates.csv?providers=ECB,MNB&base=");
    app_text_add(&text, pair->base);
    app_text_add(&text, "&quotes=");
    app_text_add(&text, pair->quote);
    if (day > 0) {
        app_text_add(&text, "&from=");
        iso_date(&text, day - HISTORY_DAYS + 1);
        app_text_add(&text, "&to=");
        iso_date(&text, day);
    }
}

static int32_t iso_day(const char *row)
{
    int date = 0;
    for (int i = 0; i < 10; i++) {
        if (i == 4 || i == 7) {
            if (row[i] != '-') {
                return 0;
            }
        } else if (row[i] >= '0' && row[i] <= '9') {
            date = date * 10 + row[i] - '0';
        } else {
            return 0;
        }
    }
    int32_t year = date / 10000, month = date / 100 % 100, day = date % 100;
    if (year < 1971 || year > 2100 || month < 1 || month > 12 || day < 1 || day > 31) {
        return 0;
    }
    int32_t encoded = app_days_from_date(year, month, day);
    app_date_from_days(encoded, &year, &month, &day);
    return year * 10000 + month * 100 + day == date ? encoded : 0;
}

static char *csv_line(char **cursor)
{
    char *row = *cursor, *end = row;
    while (*end && *end != '\n') {
        end++;
    }
    *cursor = *end ? end + 1 : end;
    *end = 0;
    if (end > row && end[-1] == '\r') {
        end[-1] = 0;
    }
    return row;
}

/* Frankfurter CSV has four unquoted scalar fields, in this order. */
bool history_parse(char *csv, const pair_t *pair, history_t *result)
{
    *result = (history_t){ 0 };
    if (!app_text_equal(csv_line(&csv), "date,base,quote,rate")) {
        return false;
    }
    int32_t first_day = 0;
    while (*csv) {
        char *row = csv_line(&csv);
        if (app_text_length(row) < 20 || row[10] != ',' || row[14] != ',' || row[18] != ',') {
            return false;
        }
        row[14] = row[18] = 0;
        int32_t day = iso_day(row);
        if (day <= result->day || !app_text_equal(row + 11, pair->base) ||
            !app_text_equal(row + 15, pair->quote)) {
            return false;
        }
        if (!first_day) {
            int64_t value;
            if (!app_fixed_parse(row + 19, 8, &value) || value <= 0) {
                return false;
            }
            first_day = day;
            /* Small crosses such as IDR/GBP need more than the usual four places. */
            result->decimals = value < 10000 ? 8 : value < 1000000 ? 6 : 4;
        }
        int32_t value;
        if (day - first_day >= HISTORY_DAYS || !app_parse_number(row + 19, result->decimals, &value) ||
            value <= 0) {
            return false;
        }
        result->values[result->count++] = value;
        result->day = day;
    }
    return true;
}
