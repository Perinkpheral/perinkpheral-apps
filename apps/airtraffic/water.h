// SPDX-License-Identifier: MIT
#pragma once
#include "host_api.h"

enum { LAND_SHADE = 1 };

/* Draw the offline lake outlines over the firmware's coastal map. */
void water_draw(const host_map_t *map);
