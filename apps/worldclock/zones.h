/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

typedef enum {
    ZONE_FIXED,
    ZONE_EU,
    ZONE_US,
    ZONE_AUSTRALIA,
    ZONE_NEW_ZEALAND,
    ZONE_CHATHAM,
    ZONE_CHILE,
    ZONE_EGYPT,
    ZONE_ISRAEL,
    ZONE_LEBANON,
    ZONE_LORD_HOWE,
    ZONE_CANADA_2026,
    ZONE_MOROCCO,
    ZONE_RULE_COUNT
} zone_rule_t;

typedef struct {
    const char *name;
    int32_t     offset_minutes;
    zone_rule_t rule;
} city_t;

const city_t *city_find(const char *name);
int32_t       city_offset(const city_t *city, int64_t utc);
