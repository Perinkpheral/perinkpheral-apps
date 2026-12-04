// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include "water.h"

/* Limits of the index and delta-encoded rings written by assets/make_water.py. */
enum { MAX_VERTICES = 160, RING_BYTES = 256, INDEX_BATCH = 32, HOLE_FLAG = 0x8000 };
static const char lake_file[] = "lakes.bin";
typedef struct {
    int16_t x, y;
} point_t;
typedef struct {
    int16_t  west, south;
    uint8_t  width, height; /* bounding spans rounded up to whole degrees */
    uint16_t offset;
} ring_t;
_Static_assert(sizeof(point_t) == 4 && sizeof(ring_t) == 8, "packed lake file layout");

typedef struct {
    int lat, lon, lat_pad, lon_pad;
} bounds_t;

/* Centidegrees throughout the on-disk index. Use a conservative enclosing
 * rectangle, including when the map crosses a pole or the antimeridian. */
static bounds_t view_bounds(const host_map_t *map)
{
    int lat = map->lat_e6 / 10000;
    int pad = (map->w + map->h) * map->m_per_px / (2 * 1100) + 2;
    int pole = 9000 - (lat < 0 ? -lat : lat) - pad;
    return (bounds_t){ lat, map->lon_e6 / 10000, pad, pole > 0 ? pad * 9000 / pole + 2 : 18000 };
}

static bool longitude_visible(bounds_t bounds, int west, int east)
{
    int delta = (west + east) / 2 - bounds.lon;
    if (delta < 0) {
        delta = -delta;
    }
    if (delta > 18000) {
        delta = 36000 - delta;
    }
    return delta <= bounds.lon_pad + (east - west + 1) / 2;
}

static bool project_vertex(const host_map_t *map, point_t *vertex)
{
    int              lat = vertex->y * 10000, lon = vertex->x * 10000;
    host_map_point_t p;
    if (gfx_map_point(map, lat, lon, &p) != HOST_OK) {
        return false;
    }
    if (!p.visible) {
        /* Keep the ends of segments that cross the screen. The SDK gives
         * coordinates only for points inside the requested view. */
        host_map_t wider = *map;
        int        factor = (8000 + map->m_per_px - 1) / map->m_per_px;
        wider.m_per_px *= factor;
        if (gfx_map_point(&wider, lat, lon, &p) != HOST_OK || !p.visible) {
            return false;
        }
        int cx = map->w / 2, cy = map->h / 2;
        p.x = cx + factor * (p.x - cx) + factor / 2;
        p.y = cy + factor * (p.y - cy) + factor / 2;
    }
    *vertex = (point_t){ p.x, p.y };
    return true;
}

static void draw_ring(const host_map_t *map, point_t *p, int n, int shade)
{
    int top = map->h, bottom = -1;
    for (int i = 0; i < n; i++) {
        if (!project_vertex(map, &p[i])) {
            return;
        }
        if (p[i].y < top) {
            top = p[i].y;
        }
        if (p[i].y > bottom) {
            bottom = p[i].y;
        }
    }
    gfx_set_color(shade);
    for (int y = top < 0 ? 0 : top; y < bottom && y < map->h; y++) {
        int16_t xs[MAX_VERTICES];
        int     used = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            point_t a = p[j], b = p[i];
            if ((a.y > y) == (b.y > y)) {
                continue;
            }
            int x = a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y);
            int k = used++;
            while (k && xs[k - 1] > x) {
                xs[k] = xs[k - 1];
                k--;
            }
            xs[k] = x;
        }
        for (int i = 1; i < used; i += 2) {
            gfx_draw_line(xs[i - 1], y, xs[i], y);
        }
    }
    gfx_set_color(HOST_INK);
    for (int i = 0, j = n - 1; i < n; j = i++) {
        gfx_draw_line(p[j].x, p[j].y, p[i].x, p[i].y);
    }
}

static unsigned read_bits(const uint8_t *bytes, int length, int *bit, int width)
{
    unsigned value = 0;
    for (int i = 0; i < width; i++, (*bit)++) {
        if (*bit < length * 8) {
            value |= ((bytes[*bit / 8] >> (*bit % 8)) & 1u) << i;
        }
    }
    return value;
}

static int delta(const uint8_t *bytes, int length, int *bit)
{
    int value = read_bits(bytes, length, bit, 6);
    if (value == 63) {
        value += read_bits(bytes, length, bit, 8);
        if (value == 318) {
            value += read_bits(bytes, length, bit, 16);
        }
    }
    return value & 1 ? -(value + 1) / 2 : value / 2;
}

void water_draw(const host_map_t *map)
{
    bounds_t bounds = view_bounds(map);
    uint16_t count;
    if (file_read(lake_file, sizeof lake_file - 1, 0, &count, sizeof count) != sizeof count || count > 512) {
        return;
    }
    int start = sizeof count + count * sizeof(ring_t);
    for (int base = 0; base < count; base += INDEX_BATCH) {
        ring_t rings[INDEX_BATCH];
        int    size = (count - base < INDEX_BATCH ? count - base : INDEX_BATCH) * sizeof(ring_t);
        if (file_read(lake_file, sizeof lake_file - 1, sizeof count + base * sizeof(ring_t), rings, size) !=
            size) {
            return;
        }
        for (int i = 0; i < size / (int)sizeof(ring_t); i++) {
            ring_t r = rings[i];
            if (r.south + 100 * r.height < bounds.lat - bounds.lat_pad ||
                r.south > bounds.lat + bounds.lat_pad ||
                !longitude_visible(bounds, r.west, r.west + 100 * r.width)) {
                continue;
            }
            uint8_t bytes[RING_BYTES];
            int size_read = file_read(lake_file, sizeof lake_file - 1, start + (r.offset & ~HOLE_FLAG), bytes,
                                      sizeof bytes);
            if (size_read <= 1 || bytes[0] < 3 || bytes[0] > MAX_VERTICES) {
                continue;
            }
            point_t p[MAX_VERTICES];
            int     x = r.west, y = r.south, bit = 8;
            for (int j = 0; j < bytes[0]; j++) {
                x += delta(bytes, size_read, &bit);
                y += delta(bytes, size_read, &bit);
                p[j] = (point_t){ x, y };
            }
            if (bit <= size_read * 8) {
                draw_ring(map, p, bytes[0], r.offset & HOLE_FLAG ? map->land : map->sea);
            }
        }
    }
}
