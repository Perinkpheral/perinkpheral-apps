/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GrakovNe
 *
 * The weather is Perinkpheral OS's icons, drawn at three sizes: 88 pixels for the
 * weather now, 44 for the days ahead and 22 for the small print beside the
 * temperature. Perinkpheral OS draws each from its finest drawing at that size,
 * in lines of two pixels, as fine as a line of the text beside it.
 */
#pragma once

#include "host_api.h"

#define LARGE_ICON_CELL  8 /* icon cell size in pixels (icon is eleven cells): 88 */
#define SMALL_ICON_CELL  4 /* 44 */
#define DETAIL_ICON_CELL 2 /* 22, the text size */
#define ICON_SIDE(cell)  (HOST_ICON_CELLS * (cell))

typedef enum {
    ICON_CLEAR,
    ICON_PARTLY_CLOUDY,
    ICON_CLOUDY,
    ICON_RAIN,
    ICON_SNOW,
    ICON_THUNDER,
} icon_t;

/* Every icon fills its square top to bottom so a row of days does not jump: a cloud with
 * precipitation below it; overcast is two overlapping clouds. */
static const int32_t WEATHER_ICONS[] = {
    [ICON_CLEAR] = HOST_ICON_SUN,    [ICON_PARTLY_CLOUDY] = HOST_ICON_PARTLY_CLOUDY,
    [ICON_CLOUDY] = HOST_ICON_CLOUD, [ICON_RAIN] = HOST_ICON_RAIN,
    [ICON_SNOW] = HOST_ICON_SNOW,    [ICON_THUNDER] = HOST_ICON_THUNDER,
};

/* Small print beside the temperature: what a value is, without a word. */
typedef enum {
    DETAIL_RAIN,
    DETAIL_WIND,
} detail_t;

static const int32_t DETAIL_ICONS[] = {
    [DETAIL_RAIN] = HOST_ICON_UMBRELLA,
    [DETAIL_WIND] = HOST_ICON_WIND,
};
