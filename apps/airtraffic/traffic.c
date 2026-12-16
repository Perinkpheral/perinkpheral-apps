// SPDX-License-Identifier: MIT
#include <stddef.h>
#include "traffic.h"
#include "app_fixed.h"
#include "app_values.h"
#include "app_text.h"
#include "stream.h"

static traffic_t  pending;
static host_map_t viewport;
/* Keep detail rows around the current list position plus the open aircraft: one list
 * screen back and five ahead, so that a card opens complete without a request.
 * The map still retains all 500. Publication swaps banks only on a valid reply. */
enum { PREFETCH_ROWS = LIST_ROWS, DETAIL_ROWS = 6 * LIST_ROWS };
enum { MAX_OBSERVATION_AGE_S = 3600 };
typedef struct {
    int             first, count, pinned;
    int64_t         at;
    flight_detail_t rows[DETAIL_ROWS], target;
} detail_page_t;
static detail_page_t   pages[2];
static int             published, wanted_first;
static packed_flight_t wanted_flight;
static char            wanted_hex[8];
typedef struct {
    int64_t now;
    int     total, rows, ground, lat, lon, age_s;
    bool    array, saw_array, reading_row, saw_valid_row, broken;
    /* posLowAcc: the provider's position is not where the aircraft is. Such rows gather
     * at one point, several aircraft together, at a ground speed no airliner flies at
     * its level. */
    bool            low_accuracy;
    flight_t        flight;
    flight_detail_t detail;
} batch_t;
static batch_t batch_state;

void traffic_reset(void)
{
    pages[0].at = pages[1].at = 0;
    wanted_first = 0;
    wanted_flight = 0;
    wanted_hex[0] = 0;
}

void traffic_watch(int first, packed_flight_t flight, const char *hex)
{
    wanted_first = first;
    wanted_flight = flight;
    app_text_copy(wanted_hex, sizeof wanted_hex, hex);
}

const flight_detail_t *traffic_detail(int index, int64_t at)
{
    const detail_page_t *page = &pages[published];
    if (!at || page->at != at || index < 0) {
        return NULL;
    }
    if (index == page->pinned) {
        return &page->target;
    }
    int offset = index - page->first;
    return offset >= 0 && offset < page->count ? &page->rows[offset] : NULL;
}

/* 42 bits fit eight base-37 callsign characters, 17 fit a screen pixel.
 * The remaining five hold the estimate flag and the provider's distance
 * correction from the pixel centre (15 means the distance was absent). */
enum {
    CALLSIGN_RADIX = 37,
    PIXEL_SHIFT = 42,
    ESTIMATE_SHIFT = 59,
    DISTANCE_SHIFT = 60,
    DISTANCE_BIAS = 7,
    NO_DISTANCE = 15,
    MAX_DISTANCE_KM = 500
};

uint64_t flight_namecode(packed_flight_t bits)
{
    return bits & ((1ULL << PIXEL_SHIFT) - 1);
}

host_map_point_t flight_point(packed_flight_t bits)
{
    int pixel = (bits >> PIXEL_SHIFT) & ((1u << (ESTIMATE_SHIFT - PIXEL_SHIFT)) - 1);
    return (host_map_point_t){ .x = pixel % MAP_W, .y = pixel / MAP_W, .visible = 1 };
}

static int pixel_distance(int x, int y, int metres_per_pixel)
{
    /* All presets have an integer number of half-kilometres per pixel. */
    int dx = (x - MAP_W / 2) * (metres_per_pixel / 500);
    int dy = (y - MAP_H / 2) * (metres_per_pixel / 500);
    int squared = dx * dx + dy * dy, lo = 0, hi = MAX_DISTANCE_KM + 1;
    while (lo < hi) {
        int mid = (lo + hi) / 2, boundary = 2 * mid + 1;
        if (squared < boundary * boundary) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return lo;
}

static packed_flight_t flight_pack(const flight_t *f, int metres_per_pixel)
{
    uint64_t name = 0;
    for (int i = 0; f->callsign[i]; i++) {
        char c = f->callsign[i];
        name = name * CALLSIGN_RADIX + (c >= 'A' ? c - 'A' + 1 : c - '0' + 27);
    }
    int code = NO_DISTANCE;
    if (f->distance_km >= 0) {
        int correction = f->distance_km - pixel_distance(f->x, f->y, metres_per_pixel);
        code = correction >= -DISTANCE_BIAS && correction <= DISTANCE_BIAS ? correction + DISTANCE_BIAS
                                                                           : DISTANCE_BIAS;
    }
    return name | ((uint64_t)(f->y * MAP_W + f->x) << PIXEL_SHIFT) |
           ((uint64_t)f->estimated << ESTIMATE_SHIFT) | ((uint64_t)code << DISTANCE_SHIFT);
}

void flight_callsign(packed_flight_t bits, char out[CALLSIGN_MAX + 1])
{
    char reverse[CALLSIGN_MAX];
    int  n = 0;
    for (uint64_t name = flight_namecode(bits); name && n < CALLSIGN_MAX; name /= CALLSIGN_RADIX) {
        int digit = name % CALLSIGN_RADIX;
        reverse[n++] = digit <= 26 ? 'A' + digit - 1 : '0' + digit - 27;
    }
    for (int i = 0; i < n; i++) {
        out[i] = reverse[n - i - 1];
    }
    out[n] = 0;
}

bool flight_estimated(packed_flight_t bits)
{
    return (bits >> ESTIMATE_SHIFT) & 1;
}

flight_t flight_decode(packed_flight_t bits, int metres_per_pixel)
{
    host_map_point_t p = flight_point(bits);
    int              code = bits >> DISTANCE_SHIFT;
    flight_t f = { .x = p.x,
                   .y = p.y,
                   .estimated = flight_estimated(bits),
                   .distance_km = code == NO_DISTANCE
                                      ? -1
                                      : pixel_distance(p.x, p.y, metres_per_pixel) + code - DISTANCE_BIAS };
    flight_callsign(bits, f.callsign);
    return f;
}

void traffic_begin(const host_map_t *map, packed_flight_t *flights, uint8_t *directions)
{
    batch_t *b = &batch_state;
    int      first = wanted_first > PREFETCH_ROWS ? wanted_first - PREFETCH_ROWS : 0;
    pages[1 - published] = (detail_page_t){ .first = first, .pinned = -1 };
    reader = (stream_t){ 0 };
    b->now = 0;
    b->total = -1;
    b->rows = 0;
    b->reading_row = b->array = b->saw_array = b->saw_valid_row = b->broken = false;
    pending.flights = flights;
    pending.directions = directions;
    pending.count = 0;
    viewport = *map;
}

/* The provider's track, 0..359, kept in steps of TRACK_STEP degrees; without a
 * track the flight keeps TRACK_UNKNOWN and the map draws it as a ring. */
static uint8_t flight_heading(const flight_detail_t *detail)
{
    if (detail->track == UNKNOWN_METRIC) {
        return TRACK_UNKNOWN;
    }
    return (uint8_t)((detail->track + TRACK_STEP / 2) / TRACK_STEP % (360 / TRACK_STEP));
}

static void take_flight(void)
{
    batch_t         *b = &batch_state;
    host_map_point_t p;
    if (b->ground < 0 || b->lat == INT32_MAX || b->lon == INT32_MAX || b->age_s < 0) {
        return;
    }
    b->saw_valid_row = true;
    if (b->ground || b->low_accuracy || b->age_s > MAX_OBSERVATION_AGE_S ||
        gfx_map_point(&viewport, b->lat, b->lon, &p) != HOST_OK) {
        return;
    }
    if (p.visible && pending.count < FLIGHTS_MAX) {
        b->flight.x = p.x;
        b->flight.y = p.y;
        packed_flight_t packed = flight_pack(&b->flight, viewport.m_per_px);
        detail_page_t  *page = &pages[1 - published];
        int             offset = pending.count - page->first;
        if (offset >= 0 && offset < DETAIL_ROWS) {
            page->rows[offset] = b->detail;
            page->count = offset + 1;
        }
        uint64_t name = flight_namecode(wanted_flight);
        if (wanted_hex[0]
                ? app_text_equal(wanted_hex, b->detail.hex)
                : wanted_flight && (name ? flight_namecode(packed) == name : packed == wanted_flight)) {
            page->pinned = pending.count;
            page->target = b->detail;
        }
        pending.directions[pending.count] = flight_heading(&b->detail);
        pending.flights[pending.count++] = packed;
    }
}

static void callsign(const char *s)
{
    batch_t *b = &batch_state;
    while (*s == ' ') {
        s++;
    }
    int n = 0;
    while (n < CALLSIGN_MAX && ((s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9'))) {
        b->flight.callsign[n] = s[n];
        n++;
    }
    b->flight.callsign[n] = 0;
    while (s[n] == ' ') {
        n++;
    }
    if (s[n]) {
        b->flight.callsign[0] = 0;
    }
}

static int number(const char *text, int decimals, int lo, int hi, int missing)
{
    int n;
    return app_parse_number(text, decimals, &n) && n >= lo && n <= hi ? n : missing;
}

/* ageS is a nonnegative integer. Once past the cutoff only its validity matters. */
static int observation_age(const char *text)
{
    int seconds = 0;
    for (; *text; text++) {
        if (*text < '0' || *text > '9') {
            return -1;
        }
        if (seconds <= MAX_OBSERVATION_AGE_S) {
            seconds = seconds * 10 + (*text - '0');
        }
    }
    return seconds;
}

static void code(char out[5], const char *s)
{
    int n = 0;
    while (n < 4 && ((s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9'))) {
        out[n] = s[n];
        n++;
    }
    out[s[n] ? 0 : n] = 0;
}

static void read_airline(char out[4], const char *value)
{
    out[0] = 0;
    if (app_text_length(value) != 3) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (value[i] < 'A' || value[i] > 'Z') {
            return;
        }
    }
    app_text_copy(out, 4, value);
}

/* map.flights prefixes non-ICAO addresses with '~'. Keep one spelling per address. */
static void read_address(char out[8], const char *value)
{
    int first_digit = value[0] == '~';
    int length = first_digit + 6;
    out[0] = 0;
    if (app_text_length(value) != length) {
        return;
    }
    if (first_digit) {
        out[0] = '~';
    }
    for (int i = first_digit; i < length; i++) {
        int digit = hex_digit(value[i]);
        if (digit < 0) {
            out[0] = 0;
            return;
        }
        out[i] = "0123456789abcdef"[digit];
    }
    out[length] = 0;
}

/* Keep field decoding in its own compiled function within the device's WASM arena. */
static __attribute__((noinline)) void row_value(const char *key, char kind, const char *value)
{
    enum {
        GROUND,
        AGE,
        ESTIMATE,
        CALLSIGN,
        ORIGIN,
        DEST,
        TYPE,
        HEX,
        LAT,
        LON,
        DISTANCE,
        ALT,
        GS,
        TRACK,
        REG,
        AIRLINE,
        LOW_ACCURACY
    };
    static const char *const keys[] = { [GROUND] = "onGround",
                                        [AGE] = "ageS",
                                        [ESTIMATE] = "est",
                                        [CALLSIGN] = "callsign",
                                        [ORIGIN] = "origin",
                                        [DEST] = "dest",
                                        [TYPE] = "typecode",
                                        [HEX] = "hex",
                                        [LAT] = "lat",
                                        [LON] = "lon",
                                        [DISTANCE] = "distanceKm",
                                        [ALT] = "altBaro",
                                        [GS] = "gs",
                                        [TRACK] = "track",
                                        [REG] = "registration",
                                        [AIRLINE] = "airlineIcao",
                                        [LOW_ACCURACY] = "posLowAcc" };
    int                      field = 0;
    while (field < (int)(sizeof keys / sizeof keys[0]) && !app_text_equal(keys[field], key)) {
        field++;
    }
    batch_t *b = &batch_state;
    if (field == GROUND) {
        b->ground = kind == 't' ? 1 : kind == 'f' ? 0 : -1;
    } else if (field == AGE) {
        b->age_s = kind == 'n' ? observation_age(value) : -1;
    } else if (field == ESTIMATE) {
        b->flight.estimated = kind == 't';
    } else if (field == LOW_ACCURACY) {
        b->low_accuracy = kind == 't';
    } else if (field == DISTANCE) {
        b->flight.distance_km = kind == 'n' ? number(value, 0, 0, MAX_DISTANCE_KM, -1) : -1;
        b->reading_row = kind == '0' || b->flight.distance_km >= 0;
    } else if (kind == 's') {
        switch (field) {
        case CALLSIGN:
            callsign(value);
            break;
        case ORIGIN:
            code(b->detail.route.origin, value);
            break;
        case DEST:
            code(b->detail.route.dest, value);
            break;
        case TYPE:
            code(b->detail.type, value);
            break;
        case AIRLINE:
            read_airline(b->detail.airline, value);
            break;
        case HEX:
            read_address(b->detail.hex, value);
            break;
        case REG:
            if (app_text_length(value) < (int)sizeof b->detail.registration) {
                app_text_copy(b->detail.registration, sizeof b->detail.registration, value);
            }
            break;
        }
    } else if (kind == 'n') {
        switch (field) {
        case LAT:
            b->lat = number(value, 6, -90000000, 90000000, INT32_MAX);
            break;
        case LON:
            b->lon = number(value, 6, -180000000, 180000000, INT32_MAX);
            break;
        case ALT: {
            int ft = number(value, 0, -2000, 106000, INT32_MIN);
            if (ft != INT32_MIN) {
                b->detail.altitude = (ft * 3048 + (ft < 0 ? -5000 : 5000)) / 10000;
            }
            break;
        }
        case GS: {
            int tenths = number(value, 1, 0, 100000, -1);
            if (tenths >= 0) {
                b->detail.speed = (tenths * 1852 + 5000) / 10000;
            }
            break;
        }
        case TRACK: {
            int angle = number(value, 0, 0, 360, -1);
            b->detail.track = angle < 0 ? UNKNOWN_METRIC : angle % 360;
            break;
        }
        }
    }
}

static void stream_value(int depth, char kind, const char *value)
{
    batch_t *b = &batch_state;
    if (value && reader.cut) {
        kind = '?';
    }
    if (depth == 1) {
        const char *key = reader.keys[0];
        if (kind == ']' || kind == '}') {
            b->array = false;
        } else if (app_text_equal(key, "ac")) {
            b->broken |= kind != '[' || b->saw_array;
            b->saw_array = b->array = true;
        } else if (app_text_equal(key, "now")) {
            b->broken |= kind != 'n' || !app_fixed_parse(value, 0, &b->now);
        } else if (app_text_equal(key, "total")) {
            b->total = kind == 'n' ? number(value, 0, 0, INT32_MAX, -1) : -1;
            b->broken |= b->total < 0;
        }
    } else if (b->array && depth == 2) {
        if (kind == '}') {
            if (b->reading_row) {
                take_flight();
            }
            b->reading_row = false;
        } else if (kind != ']') {
            b->rows++;
            b->reading_row = kind == '{';
            if (b->reading_row) {
                b->lat = b->lon = INT32_MAX;
                b->ground = -1;
                b->age_s = 0;
                b->low_accuracy = false;
                b->flight = (flight_t){ .distance_km = -1 };
                b->detail = (flight_detail_t){ .altitude = UNKNOWN_METRIC,
                                               .speed = UNKNOWN_METRIC,
                                               .track = UNKNOWN_METRIC };
            }
        }
    } else if (depth == 3 && b->reading_row && kind != '}' && kind != ']') {
        row_value(reader.keys[2], kind, value);
    }
}

void traffic_feed(const char *bytes, int32_t length)
{
    for (int i = 0; i < length; i++) {
        stream_byte((uint8_t)bytes[i]);
    }
}

const traffic_t *traffic_finish(void)
{
    batch_t *b = &batch_state;
    if (!stream_finish() || b->broken || !b->saw_array || b->now < HOST_CLOCK_MIN * 1000 ||
        b->now > HOST_CLOCK_MAX * 1000 || b->rows > b->total || (b->rows && !b->saw_valid_row)) {
        return NULL;
    }
    pending.at = b->now / 1000;
    pending.limited = b->total > FLIGHTS_MAX;
    return &pending;
}

void traffic_publish(void)
{
    published = 1 - published;
    pages[published].at = pending.at;
}
