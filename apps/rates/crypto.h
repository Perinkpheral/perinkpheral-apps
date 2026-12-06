/* SPDX-License-Identifier: MIT */
#pragma once
#include "history.h"
#include <stdbool.h>
#include <stdint.h>

/* Crypto pairs come from one source: Binance daily candles of SYMBOL-USDT.
 * Every side of a crypto pair becomes a leg against that anchor: a known
 * symbol is its own candle series, the anchor USD and USDT are the constant
 * 1, and EUR has candles of its own. Legs are combined over the days they
 * share, so a combination works while the source still publishes both
 * sides. */

#define CRYPTO_SYMBOLS_MAX 30
#define CRYPTO_FIAT_MAX    1
#define CRYPTO_LEGS_MAX    (1 + CRYPTO_SYMBOLS_MAX + CRYPTO_FIAT_MAX)

/* 0 for the anchor (USD and USDT), 1..CRYPTO_SYMBOLS_MAX for a symbol, above
 * that the fiat legs. -1 when the source knows no such code. */
int32_t crypto_leg(const char *code);
bool    crypto_known(const char *code);
bool    pair_is_crypto(const pair_t *pair);

/* The tag space of fiat pairs ends at 26^6; crypto pairs live above it, so
 * the two kinds never collide and a saved quote keeps its identity. */
int32_t crypto_request_id(int32_t base_leg, int32_t quote_leg);
void    crypto_leg_url(char *url, int32_t size, int32_t leg);

/* One Binance candles answer: ascending daily closes, at most HISTORY_DAYS. */
bool crypto_leg_parse(char *body, history_t *result);
/* The USD leg over the days another leg spans. */
void crypto_leg_constant(history_t *result, const history_t *span);
/* part / whole, day by day, into one series over the days both legs span.
 * 1 combined; 0 the legs do not end on one day yet, ask again; -1 the rate
 * never fits the fixed-point range, the pair has no rate at all. */
int32_t crypto_combine(const history_t *base, const history_t *quote, history_t *result);
