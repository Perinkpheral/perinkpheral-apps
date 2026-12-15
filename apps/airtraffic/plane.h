// SPDX-License-Identifier: MIT
/* The marker planes: a delta-wing silhouette in eight directions, 45 degrees
 * apart. Only the two directions a pixel grid draws cleanly are kept - nose up
 * and nose up-right, each symmetric about its own axis - and the other six are
 * these turned by quarter turns, which move every pixel of a 16 x 16 bitmap
 * onto another without loss. Directions between those would scatter the wing
 * into single dots at this size. Bitmaps are 16 x 16, rows of two bytes with
 * the leftmost pixel the most significant bit, as gfx_draw_bitmap() takes them. */
#pragma once
#include <stdint.h>
#include "traffic.h" /* TRACK_STEP, TRACK_UNKNOWN */

enum { PLANE_SIZE = 16, PLANE_BYTES = PLANE_SIZE * PLANE_SIZE / 8, PLANE_COUNT = 8 };

/* Nose up (0 deg) and nose up-right (45 deg). */
static const uint8_t plane_masters[2][PLANE_BYTES] = {
    { 0x00, 0x00, 0x00, 0x00, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x07, 0xe0, 0x1f, 0xf8,
      0x7f, 0xfe, 0x01, 0x80, 0x01, 0x80, 0x0f, 0xf0, 0x0f, 0xf0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x10, 0x1c, 0x38, 0x0f, 0x70, 0x07, 0xe0, 0x03, 0xc0,
      0x33, 0xe0, 0x3f, 0xe0, 0x1e, 0x70, 0x0e, 0x30, 0x07, 0x18, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00 },
};

/* The direction, 0..PLANE_COUNT - 1 clockwise from north, nearest a stored track. */
static inline int plane_direction(uint8_t track)
{
    return (track * TRACK_STEP * PLANE_COUNT + 180) / 360 % PLANE_COUNT;
}

static inline int plane_bit(const uint8_t *bits, int x, int y)
{
    return bits[y * 2 + x / 8] >> (7 - x % 8) & 1;
}

/* Draws into `out` the plane of a direction: its master turned clockwise by
 * direction / 2 quarter turns. */
static inline void plane_turn(int direction, uint8_t out[PLANE_BYTES])
{
    const uint8_t *src = plane_masters[direction & 1];
    const int      quarters = direction >> 1;
    for (int y = 0; y < PLANE_SIZE; y++) {
        unsigned row = 0;
        for (int x = 0; x < PLANE_SIZE; x++) {
            int sx = x, sy = y;
            for (int q = 0; q < quarters; q++) {
                /* Clockwise: the pixel at (x, y) comes from (y, 15 - x) of the turn before. */
                const int t = sx;
                sx = sy;
                sy = PLANE_SIZE - 1 - t;
            }
            row = row << 1 | (unsigned)plane_bit(src, sx, sy);
        }
        out[y * 2] = (uint8_t)(row >> 8);
        out[y * 2 + 1] = (uint8_t)row;
    }
}
