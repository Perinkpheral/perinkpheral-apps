/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define HISTORY_DAYS 30

/* Fiat codes are three letters; crypto symbols reach six. */
#define CODE_MAX 6

typedef struct {
    char base[CODE_MAX + 1], quote[CODE_MAX + 1];
} pair_t;

/* The tag space of fiat pairs: six base-26 digits, one pair per two tags. */
#define FIAT_TAG_MAX (26 * 26 * 26 * 26 * 26 * 26)

/* Published observations in ascending date order. "day" dates the last value. */
typedef struct {
    int32_t day, decimals, count, values[HISTORY_DAYS];
} history_t;

bool    pair_parse(const char *item, pair_t *pair);
int32_t pair_request_id(const pair_t *pair);
bool    history_parse(char *csv, const pair_t *pair, history_t *result);
void    history_url(char *url, int32_t size, const pair_t *pair, int32_t day);
