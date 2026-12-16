// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include "host_api.h"

/* The content of every screen ends at MAP_H: the strip below it holds the data credit. */
enum { CALLSIGN_MAX = 8, FLIGHTS_MAX = 500, MAP_W = 400, MAP_H = 244, LIST_ROWS = 4 };
typedef struct {
    int  x, y, distance_km;
    bool estimated;
    char callsign[CALLSIGN_MAX + 1];
} flight_t;

typedef struct {
    char origin[5], dest[5];
} route_t;

typedef struct {
    char    type[5];
    route_t route;
    char    hex[8], registration[16];
    char    airline[4];
    int16_t altitude, speed, track;
} flight_detail_t;
#define UNKNOWN_METRIC INT16_MIN

/* Two alternating 4 KB snapshot files each hold the provider's full response limit. */
typedef uint64_t packed_flight_t;
/* One direction byte beside each flight: its track in steps of TRACK_STEP degrees,
 * 0..179, or TRACK_UNKNOWN where the provider gave none. The map picks the plane
 * of plane.h nearest it when it draws, so the stored value does not depend on how
 * many directions the marker has. */
enum { TRACK_STEP = 2, TRACK_UNKNOWN = 255 };
typedef struct {
    int64_t          at;
    int              count;
    int              limited; /* 0 no, 1 more than the map keeps, 2 shorter than its total */
    packed_flight_t *flights;
    uint8_t         *directions;
} traffic_t;

uint64_t               flight_namecode(packed_flight_t bits);
void                   flight_callsign(packed_flight_t bits, char out[CALLSIGN_MAX + 1]);
bool                   flight_estimated(packed_flight_t bits);
host_map_point_t       flight_point(packed_flight_t bits);
flight_t               flight_decode(packed_flight_t bits, int metres_per_pixel);
const flight_detail_t *traffic_detail(int index, int64_t at);
void                   traffic_reset(void);
void                   traffic_watch(int first, packed_flight_t flight, const char *hex);
void                   traffic_publish(void);
void                   traffic_begin(const host_map_t *map, packed_flight_t *flights, uint8_t *directions);
void                   traffic_feed(const char *bytes, int32_t length);
const traffic_t       *traffic_finish(void);
