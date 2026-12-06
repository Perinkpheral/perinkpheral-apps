/* SPDX-License-Identifier: MIT */
#include "crypto.h"
#include "app_fixed.h"
#include "app_values.h"
#include "host_api.h"
#include <stddef.h>

static const char *const crypto_symbols[CRYPTO_SYMBOLS_MAX] = {
    "BTC",  "ETH",  "USDT", "USDC", "BNB", "SOL", "XRP", "ADA",  "DOGE", "TRX",
    "DOT",  "LINK", "AVAX", "LTC",  "ETC", "XLM", "UNI", "ATOM", "APT",  "ARB",
    "NEAR", "SHIB", "PEPE", "FIL",  "ICP", "SUI", "TIA", "POL",  "BCH",  "DASH",
};

/* The one fiat currency with candles of its own on the same source. USD needs
 * none: it is the anchor every leg is measured against. */
static const char *const source_fiat[CRYPTO_FIAT_MAX] = { "EUR" };

static const char *leg_symbol(int32_t leg)
{
    if (leg < 1 || leg > CRYPTO_LEGS_MAX - 1) {
        return "";
    }
    if (leg <= CRYPTO_SYMBOLS_MAX) {
        return crypto_symbols[leg - 1];
    }
    return source_fiat[leg - 1 - CRYPTO_SYMBOLS_MAX];
}

int32_t crypto_leg(const char *code)
{
    /* USD and USDT are the anchor: one unit, no candles to ask for. USDT
     * also sits in the symbol table so pairs naming it classify as crypto,
     * so its own leg number stays unused. */
    if (app_text_equal(code, "USD") || app_text_equal(code, "USDT")) {
        return 0;
    }
    for (int32_t i = 0; i < CRYPTO_SYMBOLS_MAX; i++) {
        if (app_text_equal(code, crypto_symbols[i])) {
            return 1 + i;
        }
    }
    for (int32_t i = 0; i < CRYPTO_FIAT_MAX; i++) {
        if (app_text_equal(code, source_fiat[i])) {
            return 1 + CRYPTO_SYMBOLS_MAX + i;
        }
    }
    return -1;
}

bool crypto_known(const char *code)
{
    for (int32_t i = 0; i < CRYPTO_SYMBOLS_MAX; i++) {
        if (app_text_equal(code, crypto_symbols[i])) {
            return true;
        }
    }
    return false;
}

bool pair_is_crypto(const pair_t *pair)
{
    return crypto_known(pair->base) || crypto_known(pair->quote);
}

int32_t crypto_request_id(int32_t base_leg, int32_t quote_leg)
{
    /* The +1 on each leg keeps an unknown leg (-1) inside the crypto space
     * too, so no crypto tag ever lands among the fiat tags. */
    return HOST_REQUEST_FIRST + 2 * (FIAT_TAG_MAX + 64 * (base_leg + 1) + quote_leg + 1);
}

void crypto_leg_url(char *url, int32_t size, int32_t leg)
{
    app_text_t text;
    app_text_start(&text, url, size);
    app_text_add(&text, "https://api.binance.com/api/v3/klines?symbol=");
    app_text_add(&text, leg_symbol(leg));
    app_text_add(&text, "USDT&interval=1d&limit=30");
}

static int64_t ten_pow(int32_t exponent)
{
    int64_t value = 1;
    while (exponent-- > 0) {
        value *= 10;
    }
    return value;
}

/* The largest decimal count that keeps an 8-decimal magnitude inside int32_t. */
static int32_t fit_decimals(int64_t max_abs)
{
    for (int32_t decimals = 8; decimals >= 0; decimals--) {
        if (max_abs / ten_pow(8 - decimals) <= INT32_MAX) {
            return decimals;
        }
    }
    return 0;
}

/* One quoted field. A field longer than the buffer is a malformed answer,
 * not a value to truncate and read. */
static bool quoted(const char **cursor, char *text, int32_t size)
{
    const char *p = *cursor;
    if (*p != '"') {
        return false;
    }
    p++;
    int32_t length = 0;
    while (*p && *p != '"') {
        if (length >= size - 1) {
            return false;
        }
        text[length++] = *p;
        p++;
    }
    if (*p != '"') {
        return false;
    }
    text[length] = 0;
    *cursor = p + 1;
    return true;
}

/* One candles answer is an array of arrays. Each candle starts with the
 * timestamp in milliseconds, then open, high and low as quoted strings, then
 * the close. Only timestamps and closes are read; the fields between are
 * skipped one by one so a changed field count cannot shift the close. */
static const char *skip_to(const char *text, char want)
{
    while (*text && *text != want) {
        text++;
    }
    return *text ? text : NULL;
}

bool crypto_leg_parse(char *body, history_t *result)
{
    *result = (history_t){ 0 };
    const char *p = skip_to(body, '[');
    if (!p) {
        return false;
    }
    p++; /* past the opening bracket of the array itself */
    int64_t values[HISTORY_DAYS];
    int32_t day, last = 0;
    int64_t max_abs = 0;
    int32_t count = 0;
    for (;;) {
        p = skip_to(p, '[');
        if (!p) {
            break;
        }
        p++;
        int64_t stamp = 0;
        if (*p < '0' || *p > '9') {
            return false;
        }
        while (*p >= '0' && *p <= '9') {
            if (stamp > 100000000000000LL) { /* keeps the multiply inside int64 */
                return false;
            }
            stamp = stamp * 10 + (*p++ - '0');
        }
        if (stamp >= 4102444800000LL) { /* past the year 2100, like HOST_TIME_MAX */
            return false;
        }
        if (*p != ',') {
            return false;
        }
        p++;
        char field[32];
        for (int i = 0; i < 3; i++) {
            if (!quoted(&p, field, sizeof field) || *p != ',') {
                return false;
            }
            p++;
        }
        if (!quoted(&p, field, sizeof field)) {
            return false;
        }
        int64_t close;
        if (!app_fixed_parse(field, 8, &close) || close <= 0) {
            return false;
        }
        day = (int32_t)(stamp / 86400000);
        /* Daily candles are contiguous: a gap means the leg is not one
         * window and must not be divided against another. */
        if (day <= last || day <= 0 || count >= HISTORY_DAYS || (count && day != last + 1)) {
            return false;
        }
        last = day;
        values[count] = close;
        if (close > max_abs) {
            max_abs = close;
        }
        count++;
        while (*p && *p != ']') {
            p++;
        }
        if (*p != ']') {
            return false;
        }
        p++;
        while (*p == ',' || *p == ' ' || *p == '\n' || *p == '\r') {
            p++;
        }
        if (*p != '[') {
            break;
        }
    }
    if (!count) {
        return false;
    }
    int32_t decimals = fit_decimals(max_abs);
    /* The stored value rounds, so bound the rounded magnitude: the band of
     * values just above INT32_MAX would wrap to a negative rate. */
    if (app_fixed_rescale(max_abs, 8, decimals) > INT32_MAX) {
        return false;
    }
    *result = (history_t){ .day = last, .decimals = decimals, .count = count };
    for (int32_t i = 0; i < count; i++) {
        result->values[i] = (int32_t)app_fixed_rescale(values[i], 8, decimals);
    }
    return true;
}

void crypto_leg_constant(history_t *result, const history_t *span)
{
    *result = (history_t){ .day = span->day, .decimals = 8, .count = span->count };
    for (int32_t i = 0; i < span->count; i++) {
        result->values[i] = ten_pow(8);
    }
}

int32_t crypto_combine(const history_t *base, const history_t *quote, history_t *result)
{
    if (base->count < 1 || base->day != quote->day) {
        return 0; /* the two legs do not end on one day yet */
    }
    /* The younger leg decides the window: both series end on the same day
     * and each is contiguous, so counting back from the last value aligns
     * them by date. */
    int32_t count = base->count < quote->count ? base->count : quote->count;
    int64_t ratios[HISTORY_DAYS];
    int64_t max_abs = 0;
    for (int32_t i = 0; i < count; i++) {
        int64_t part = app_fixed_rescale(base->values[base->count - 1 - i], base->decimals, 8);
        int64_t whole = app_fixed_rescale(quote->values[quote->count - 1 - i], quote->decimals, 8);
        int64_t ratio = app_fixed_ratio(part, whole, 8);
        if (ratio <= 0) {
            return -1; /* the rate rounds to nothing: too small for eight decimals */
        }
        ratios[i] = ratio;
        if (ratio > max_abs) {
            max_abs = ratio;
        }
    }
    int32_t decimals = fit_decimals(max_abs);
    if (app_fixed_rescale(max_abs, 8, decimals) > INT32_MAX) {
        return -1; /* the rate is too large for the int32 storage */
    }
    *result = (history_t){ .day = base->day, .decimals = decimals, .count = count };
    for (int32_t i = 0; i < count; i++) {
        result->values[count - 1 - i] = (int32_t)app_fixed_rescale(ratios[i], 8, decimals);
    }
    return 1;
}
