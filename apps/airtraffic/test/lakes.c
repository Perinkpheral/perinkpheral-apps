// SPDX-License-Identifier: MIT
/* Sample the lake fill at the centre of a real projected map. */
#include <assert.h>
#include "../traffic.c"
#include "../card.c"
#include "../airtraffic.c"
#include "standin.h"

static int     shade, centre;
static int32_t lake_colour(int32_t colour)
{
    shade = colour;
    return HOST_OK;
}
static int32_t lake_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (y0 == MAP_H / 2 && y1 == y0 && x0 <= MAP_W / 2 && x1 >= MAP_W / 2) {
        centre = shade;
    }
    return HOST_OK;
}
#define gfx_set_color lake_colour
#define gfx_draw_line lake_line
#include "../water.c"

static int lake_at(int lat, int lon)
{
    host_map_t map = { .w = MAP_W,
                       .h = MAP_H,
                       .lat_e6 = lat,
                       .lon_e6 = lon,
                       .m_per_px = 2551,
                       .land = LAND_SHADE,
                       .sea = HOST_PAPER,
                       .projection = HOST_MAP_AEQD };
    centre = map.land;
    water_draw(&map);
    return centre;
}

int main(void)
{
    standin_reset();
    assert(lake_at(60850000, 31500000) == HOST_PAPER);  /* Ladoga */
    assert(lake_at(61650000, 35600000) == HOST_PAPER);  /* Onega */
    assert(lake_at(59800000, 30400000) == LAND_SHADE);  /* Saint Petersburg */
    assert(lake_at(47500000, -87500000) == HOST_PAPER); /* Lake Superior */
    assert(lake_at(45750000, -82200000) == LAND_SHADE); /* Manitoulin Island */
    bounds_t edge = { .lon = 17970, .lon_pad = 150 };
    assert(longitude_visible(edge, -18000, -17950));
    assert(!longitude_visible(edge, -17500, -17300));
    return 0;
}
