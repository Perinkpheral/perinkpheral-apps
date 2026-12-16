// SPDX-License-Identifier: MIT
#include <stddef.h>
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "app_values.h"
#include "strings.h"
#include "card.h"
#include "plane.h"
#include "traffic.h"

enum { MAP_VIEW, LIST_VIEW, CARD_VIEW };
enum {
    SNAPSHOT_VERSION = 5,
    /* The headings file's own version: 6 since it keeps tracks, not the sixteen
     * turns of version 5, so an older file reads as no directions. */
    HEADINGS_VERSION = 6,
    /* Labels the map can hold at once; the nearest aircraft come first. */
    MAP_LABELS_MAX = 32,
    /* A label stands beside its marker, shifted up or down by this much at most. */
    LABEL_SHIFT_MAX = 24,
    /* Paper kept between a marker and the edge of the map. */
    EDGE_GAP = 3,
    /* The plane marker spans twice this from its centre and its paper outline
     * reaches one pixel past that; labels keep clear of it, and the edge of the
     * map keeps this much more. */
    MARKER_RADIUS = 8,
    /* The ring of a flight without directions: never turned, so its one-pixel
     * stroke stays whole at this size. */
    RING_SIZE = 11,
    LAND_SHADE = 1,
    SMALL = HOST_FONT_SMALL
};
typedef struct {
    uint32_t checksum, version, serial;
    int      lat, lon, width, status, count, limited;
    int64_t  at;
} snapshot_header_t;
typedef struct {
    snapshot_header_t header;
    int               route_first, route_count;
    route_t           routes[LIST_ROWS];
    packed_flight_t   flights[FLIGHTS_MAX];
} snapshot_t;
typedef struct {
    int32_t       lat, lon, width, view, selected, first;
    flight_card_t card;
} scene_t;
_Static_assert(sizeof(snapshot_t) <= 4096, "one flash block per snapshot");
/* The directions of the kept flights, one byte each as traffic.h defines them, kept in
 * a file bank of its own beside the two flight snapshots. The pair is held together
 * by serial, time and count: a headings file that does not match the flights reads
 * as no directions at all, and the map falls back to rings. */
typedef struct {
    uint32_t checksum, version, serial;
    int64_t  at;
    int      count;
    uint8_t  headings[FLIGHTS_MAX];
} headings_file_t;
APP_SESSION_FITS(scene_t);
/* Fetch into a separate buffer so an interrupted reply never changes the rows being drawn. */
static snapshot_t  cache, staging;
static scene_t     scene;
static host_map_t  map;
static int32_t     width, bank;
static bool        on_screen, placed, readable, dirty, receiving, reach_ready;
static bool        watching_card, confirming_card;
static uint8_t     headings_data[FLIGHTS_MAX], heading_staging[FLIGHTS_MAX];
static bool        headings_valid;
static const char *query_radius;
static char        city[HOST_HEADER_TEXT_MAX + 1];

static const char *bank_file(int slot)
{
    return slot ? "flights1" : "flights0";
}

static const char *heading_file(int slot)
{
    return slot ? "headings1" : "headings0";
}

static int snapshot_bytes(int count)
{
    return offsetof(snapshot_t, flights) + count * sizeof(packed_flight_t);
}

static uint32_t snapshot_checksum(const snapshot_t *snapshot, int bytes)
{
    const uint8_t *data = (const uint8_t *)snapshot;
    uint32_t       hash = 2166136261u;
    for (int i = sizeof(snapshot->header.checksum); i < bytes; i++) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

static uint32_t headings_checksum(const headings_file_t *file)
{
    const uint8_t *data = (const uint8_t *)file;
    uint32_t       hash = 2166136261u;
    int            bytes = sizeof *file;
    for (int i = sizeof(file->checksum); i < bytes; i++) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

/* Reads the directions of the bank the snapshot has just named. They are kept only
 * while the file pairs with the flights: same version, serial, time and count, and
 * a checksum of its own. */
static bool load_headings(void)
{
    headings_file_t file;
    int             n = file_read(heading_file(bank), 9, 0, &file, sizeof file);
    if (n != sizeof file || file.version != HEADINGS_VERSION || file.serial != cache.header.serial ||
        file.at != cache.header.at || file.count != cache.header.count ||
        file.checksum != headings_checksum(&file)) {
        return false;
    }
    __builtin_memcpy(headings_data, file.headings, file.count);
    return true;
}

static void load_snapshot(snapshot_t *snapshot)
{
    snapshot_header_t heads[2] = { 0 };
    bool              valid[2];
    readable = true;
    for (int i = 0; i < 2; i++) {
        int n = file_read(bank_file(i), 8, 0, &heads[i], sizeof heads[i]);
        readable &= n != HOST_ERR_FAILED;
        valid[i] = n == sizeof heads[i] && heads[i].version == SNAPSHOT_VERSION && heads[i].count >= 0 &&
                   heads[i].count <= FLIGHTS_MAX;
    }
    bank = valid[1] && (!valid[0] || (int32_t)(heads[1].serial - heads[0].serial) > 0);
    for (int i = 0; i < 2; i++, bank = 1 - bank) {
        if (valid[bank]) {
            int size = snapshot_bytes(heads[bank].count);
            int n = file_read(bank_file(bank), 8, 0, snapshot, size);
            readable &= n != HOST_ERR_FAILED;
            if (n == size && snapshot->header.checksum == snapshot_checksum(snapshot, size)) {
                return;
            }
        }
    }
    snapshot->route_count = 0;
    snapshot->header = (snapshot_header_t){ .version = SNAPSHOT_VERSION };
}

static void save_snapshot(void)
{
    if (!dirty) {
        return;
    }
    if (!readable) {
        log_write(HOST_LOG_WARN, "AirTraffic snapshot storage unreadable",
                  sizeof "AirTraffic snapshot storage unreadable" - 1);
        return;
    }
    int bytes = snapshot_bytes(cache.header.count);
    if (cache.header.checksum == snapshot_checksum(&cache, bytes)) {
        dirty = false;
        return;
    }
    uint32_t previous_checksum = cache.header.checksum;
    cache.header.serial++;
    cache.header.checksum = snapshot_checksum(&cache, bytes);
    /* The directions go first, into the bank the flights have not moved to yet: a
     * power loss between the two writes leaves a pair that does not match, which
     * reads as rings until the next sample, never as directions of another. */
    headings_file_t headings = { .version = HEADINGS_VERSION,
                                 .serial = cache.header.serial,
                                 .at = cache.header.at,
                                 .count = cache.header.count };
    for (int i = 0; i < headings.count; i++) {
        headings.headings[i] = headings_valid ? headings_data[i] : TRACK_UNKNOWN;
    }
    headings.checksum = headings_checksum(&headings);
    bool directions_written = file_write(heading_file(1 - bank), 9, 0, &headings, sizeof headings) == HOST_OK;
    if (file_write(bank_file(1 - bank), 8, 0, &cache, bytes) == HOST_OK) {
        bank = 1 - bank;
        dirty = false;
        if (!directions_written) {
            log_write(HOST_LOG_WARN, "AirTraffic directions save failed",
                      sizeof "AirTraffic directions save failed" - 1);
        }
    } else {
        cache.header.serial--;
        cache.header.checksum = previous_checksum;
        log_write(HOST_LOG_WARN, "AirTraffic snapshot save failed",
                  sizeof "AirTraffic snapshot save failed" - 1);
    }
}

/* Re-read both banks before writing after an I/O error, without losing a
 * complete network sample that has only been kept in RAM. */
static void retry_snapshot(void)
{
    int previous_bank = bank;
    load_snapshot(&staging);
    if (!readable) {
        bank = previous_bank;
    } else if (dirty) {
        cache.header.serial = staging.header.serial;
    } else {
        cache = staging;
        /* The kept sample is the one on disk: its directions are read with it. */
        headings_valid = load_headings();
    }
}

static bool coordinate(const char *key, int32_t bound, int32_t *value)
{
    return app_setting_number(key, 6, value) && *value >= -bound && *value <= bound;
}

static bool sync_radius(void)
{
    if (app_setting_is("reach", query_radius)) {
        return true;
    }
    return readable && placed && kv_set("reach", 5, query_radius, 3) == HOST_OK;
}

static void settings(void)
{
    app_setting_place("place", city, sizeof city);
    int latitude = 0, longitude = 0;
    placed = city[0] && coordinate("lat", 90000000, &latitude) && coordinate("lon", 180000000, &longitude);
    query_radius = "478";
    width = 800;
    if (app_setting_is("width", "200")) {
        width = 200;
        query_radius = "120";
    } else if (app_setting_is("width", "400")) {
        width = 400;
        query_radius = "239";
    } else if (app_setting_is("width", "600")) {
        width = 600;
        query_radius = "358";
    }
    map = (host_map_t){ .w = MAP_W,
                        .h = MAP_H,
                        .lat_e6 = latitude,
                        .lon_e6 = longitude,
                        .m_per_px = width * 1000 / MAP_W,
                        .projection = HOST_MAP_AEQD,
                        .land = LAND_SHADE,
                        .sea = HOST_PAPER,
                        .flags = HOST_MAP_COASTLINE | HOST_MAP_RELIEF | HOST_MAP_RIVERS | HOST_MAP_LAKES };
    reach_ready = on_screen ? sync_radius() : app_setting_is("reach", query_radius);
    if (!placed || cache.header.lat != latitude || cache.header.lon != longitude ||
        cache.header.width != width) {
        cache.header = (snapshot_header_t){ .version = SNAPSHOT_VERSION,
                                            .serial = cache.header.serial,
                                            .lat = latitude,
                                            .lon = longitude,
                                            .width = width };
        cache.route_first = cache.route_count = 0;
        dirty = false;
        headings_valid = false;
    }
}

static void fit_selection(void)
{
    int last = cache.header.count ? cache.header.count - 1 : 0;
    if (scene.selected > last) {
        scene.selected = last;
    }
    if (scene.selected < 0) {
        scene.selected = 0;
    }
    int last_first = last >= LIST_ROWS ? last - LIST_ROWS + 1 : 0;
    if (scene.first > last_first) {
        scene.first = last_first;
    }
    if (scene.first > scene.selected) {
        scene.first = scene.selected;
    }
    if (scene.first <= scene.selected - LIST_ROWS) {
        scene.first = scene.selected - LIST_ROWS + 1;
    }
    if (scene.first < 0) {
        scene.first = 0;
    }
}

void app_on_load(void)
{
    traffic_reset();
    card_load_names();
    load_snapshot(&cache);
    on_screen = receiving = dirty = confirming_card = false;
    settings();
    headings_valid = load_headings();
    scene = (scene_t){ .lat = map.lat_e6, .lon = map.lon_e6, .width = width };
}

static void resume_card(void)
{
    if (scene.card.ready) {
        card_request_names(&scene.card.info);
    }
    watching_card = confirming_card = false;
    if (!receiving) {
        poll_run(0);
    }
}

static const route_t *list_route(int row)
{
    const flight_detail_t *info = traffic_detail(row, cache.header.at);
    if (info) {
        return &info->route;
    }
    int index = row - cache.route_first;
    return index >= 0 && index < cache.route_count ? &cache.routes[index] : NULL;
}

static void remember_routes(int first)
{
    int count = 0;
    for (; count < LIST_ROWS; count++) {
        const flight_detail_t *info = traffic_detail(first + count, cache.header.at);
        if (!info) {
            break;
        }
        cache.routes[count] = info->route;
    }
    cache.route_first = first;
    cache.route_count = count;
}

static void prepare_list(void)
{
    const route_t *rows[LIST_ROWS];
    /* On the map too: the rows the list opens at, which the kept details surround. */
    int first = scene.first;
    int count = cache.header.count - first;
    if (count > LIST_ROWS) {
        count = LIST_ROWS;
    }
    for (int i = 0; i < LIST_ROWS; i++) {
        rows[i] = list_route(first + i);
    }
    if (routes_request_names(rows, count) && !receiving) {
        poll_run(0);
    }
}

void app_on_focus(void)
{
    on_screen = true;
    reach_ready = sync_radius();
    scene_t saved;
    if (app_session_load(&saved, sizeof saved) && saved.lat == map.lat_e6 && saved.lon == map.lon_e6 &&
        saved.width == width) {
        scene = saved;
        if (scene.view == CARD_VIEW) {
            resume_card();
        }
        fit_selection();
        if (scene.view == LIST_VIEW) {
            prepare_list();
        }
    }
    /* Restoring a card already requests a current sample in resume_card(). A snapshot carries
     * no aircraft details: a sample is requested now, before a card is opened. */
    if (placed && scene.view != CARD_VIEW) {
        poll_run(0);
    }
}

void app_on_blur(void)
{
    on_screen = false;
    if (scene.view == LIST_VIEW && scene.first != cache.route_first &&
        traffic_detail(scene.first, cache.header.at)) {
        remember_routes(scene.first);
        dirty = true;
    }
    if (!app_session_save(&scene, sizeof scene)) {
        log_write(HOST_LOG_WARN, "AirTraffic session save failed",
                  sizeof "AirTraffic session save failed" - 1);
    }
}

void app_on_settings(void)
{
    int view = !placed && scene.view == LIST_VIEW ? LIST_VIEW : MAP_VIEW;
    receiving = false;
    settings();
    scene = (scene_t){ .lat = map.lat_e6, .lon = map.lon_e6, .width = width };
    scene.view = view;
    if (on_screen) {
        screen_redraw(HOST_REDRAW_NORMAL);
    }
}

void app_on_terminate(void)
{
    if (dirty && !readable) {
        retry_snapshot();
    }
    save_snapshot();
}

static void update_card(const flight_detail_t *info, packed_flight_t flight)
{
    flight_card_t *card = &scene.card;
    bool           names_changed = !card->ready || !app_text_equal(card->info.type, info->type) ||
                                   !app_text_equal(card->info.route.origin, info->route.origin) ||
                                   !app_text_equal(card->info.route.dest, info->route.dest);
    *card = (flight_card_t){ .flight = flight, .info = *info, .ready = true };
    watching_card = confirming_card = false;
    if (names_changed) {
        card_request_names(info);
    }
}

/* The hex address survives a callsign change. Old map-only rows have only the packed flight. */
static packed_flight_t selected_flight(const char **hex)
{
    *hex = "";
    if (scene.view == CARD_VIEW) {
        *hex = scene.card.info.hex;
        return scene.card.flight;
    }
    if (scene.view == LIST_VIEW && scene.selected < cache.header.count) {
        const flight_detail_t *info = traffic_detail(scene.selected, cache.header.at);
        if (info) {
            *hex = info->hex;
        }
        return cache.flights[scene.selected];
    }
    return 0;
}

static void follow_selection(const traffic_t *next, packed_flight_t previous, const char *hex)
{
    if (scene.view == MAP_VIEW || (scene.view == LIST_VIEW && scene.selected >= cache.header.count)) {
        return;
    }
    uint64_t name = flight_namecode(previous);
    bool     unverified = false;
    for (int i = 0; i < next->count; i++) {
        packed_flight_t        flight = next->flights[i];
        const flight_detail_t *info = traffic_detail(i, next->at);
        bool                   match = name ? flight_namecode(flight) == name : flight == previous;
        if (!info && (hex[0] || match)) {
            unverified = true;
        }
        if (hex[0]) {
            match = info && app_text_equal(info->hex, hex);
        }
        if (match && (scene.view == LIST_VIEW || info)) {
            scene.selected = i;
            if (scene.view == CARD_VIEW) {
                update_card(info, flight);
            }
            return;
        }
    }
    if (scene.view == CARD_VIEW) {
        /* A card opened mid-reply may be outside this reply's detail window. */
        confirming_card = unverified && !watching_card;
        scene.card.missing = !confirming_card;
        if (confirming_card) {
            poll_run(0);
        }
    }
}

void app_on_data(int32_t request, const uint8_t *data, int32_t length, int32_t flags, int32_t status)
{
    if (request != 0) {
        return;
    }
    if ((flags & HOST_DATA_FIRST) && (!readable || !placed)) {
        if (!readable) {
            retry_snapshot();
        }
        settings();
    }
    if (!placed) {
        return;
    }
    if (!reach_ready && !on_screen) {
        /* The radius is synchronized on the screen; this answer may be for the previous one. */
        return;
    }
    if (!reach_ready && (flags & HOST_DATA_FIRST)) {
        /* A failed settings write can leave this reply at the previous radius. */
        reach_ready = sync_radius();
        if (reach_ready) {
            poll_run(0);
        }
        status = HOST_FAILED_NOT_READY;
        flags |= HOST_DATA_FAILED;
    }
    if (!(flags & HOST_DATA_FAILED) && status >= 200 && status < 300) {
        if (flags & HOST_DATA_FIRST) {
            scene_t left;
            if (!on_screen && app_session_load(&left, sizeof left) && left.view == LIST_VIEW &&
                left.lat == map.lat_e6 && left.lon == map.lon_e6 && left.width == width) {
                /* A list left open shows this sample when the screen returns. */
                scene = left;
                fit_selection();
            }
            const char     *hex;
            packed_flight_t selected = selected_flight(&hex);
            watching_card = scene.view == CARD_VIEW;
            /* The map keeps the list position it returns to: details are kept around it. */
            traffic_watch(scene.first, selected, hex);
            traffic_begin(&map, staging.flights, heading_staging);
            receiving = true;
        }
        if (!receiving) {
            return;
        }
        traffic_feed((const char *)data, length);
        if (!(flags & HOST_DATA_LAST)) {
            return;
        }
        const traffic_t *next = traffic_finish();
        if (!next || next->at < cache.header.at) {
            status = HOST_FAILED_NO_ANSWER;
        } else {
            const char     *hex;
            packed_flight_t previous = selected_flight(&hex);
            traffic_publish();
            follow_selection(next, previous, hex);
            __builtin_memcpy(cache.flights, next->flights, next->count * sizeof(cache.flights[0]));
            /* The directions of this sample are kept with it; a reply broken mid-way
             * never reaches here, so the live directions cannot be half replaced. */
            __builtin_memcpy(headings_data, heading_staging, next->count);
            headings_valid = true;
            cache.header.limited = next->limited;
            cache.header.count = next->count;
            cache.header.at = next->at;
            fit_selection();
            remember_routes(scene.first);
            receiving = false;
            /* Off the screen names are requested only for a list that was left open:
             * the map shows none, and its first rows can wait for the screen. */
            if (scene.view == LIST_VIEW || (on_screen && scene.view == MAP_VIEW)) {
                prepare_list();
            }
            status = 200;
        }
    } else if (!(flags & (HOST_DATA_FAILED | HOST_DATA_LAST))) {
        return;
    }
    receiving = false;
    cache.header.status = status;
    dirty |= cache.header.checksum != snapshot_checksum(&cache, snapshot_bytes(cache.header.count));
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_button(int32_t event)
{
    /* OK opens the list from the map, as UP and DOWN do. */
    if (event == BTN_UP_PRESSED || event == BTN_DOWN_PRESSED ||
        (event == BTN_OK_PRESSED && scene.view == MAP_VIEW)) {
        bool entering = scene.view == MAP_VIEW;
        int  first = scene.first;
        if (entering) {
            scene.view = LIST_VIEW;
        } else if (scene.view == LIST_VIEW) {
            scene.selected += event == BTN_DOWN_PRESSED ? 1 : -1;
        } else {
            return;
        }
        fit_selection();
        if (entering || first != scene.first) {
            prepare_list();
        }
    } else if (event == BTN_OK_PRESSED && scene.view == LIST_VIEW && cache.header.count) {
        packed_flight_t selected = cache.flights[scene.selected];
        scene.card = (flight_card_t){ .flight = selected };
        scene.view = CARD_VIEW;
        const flight_detail_t *info = traffic_detail(scene.selected, cache.header.at);
        if (info) {
            update_card(info, selected);
        } else {
            resume_card();
        }
    } else {
        return;
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}

void app_on_back(void)
{
    if (scene.view == MAP_VIEW) {
        screen_leave();
        return;
    }
    scene.view--;
    if (scene.view == LIST_VIEW) {
        prepare_list();
    }
    screen_redraw(HOST_REDRAW_NORMAL);
}

static void rect(int x, int y, int w, int h)
{
    gfx_draw_rect(x, y, w, h, HOST_RECT_FILLED);
}

typedef struct {
    int x, y, w, h;
} box_t;
static bool overlaps(box_t a, box_t b)
{
    return a.x < b.x + b.w + 2 && b.x < a.x + a.w + 2 && a.y < b.y + b.h + 2 && b.y < a.y + a.h + 2;
}

/* An actual aircraft anchors each marker. Group before paging so the count
 * includes every nearby aircraft. Flights arrive nearest first, so the markers
 * are in that order too and a group names its two nearest aircraft. */
typedef struct {
    int16_t x, y, count, names[2];
} marker_t;

static void group_flight(marker_t *markers, int *count, int x, int y, int index)
{
    int nearest = -1, best = (2 * MARKER_RADIUS) * (2 * MARKER_RADIUS) + 1;
    for (int i = 0; i < *count; i++) {
        int dx = x - markers[i].x, dy = y - markers[i].y;
        int distance = dx * dx + dy * dy;
        if (distance < best) {
            nearest = i;
            best = distance;
        }
    }
    if (nearest < 0) {
        markers[(*count)++] = (marker_t){ .x = x, .y = y, .count = 1, .names = { index, -1 } };
        return;
    }
    marker_t *m = &markers[nearest];
    m->count++;
    /* Flights arrive nearest first: the group's first two are its nearest. */
    if (m->names[1] < 0) {
        m->names[1] = index;
    }
}

/* The ring of a flight without directions: never turned, so its one-pixel stroke
 * stays whole at RING_SIZE pixels. */
static const uint8_t ring[] = { 0x1f, 0x00, 0x20, 0x80, 0x40, 0x40, 0x40, 0x40, 0x80, 0x20, 0x80,
                                0x20, 0x80, 0x20, 0x40, 0x40, 0x40, 0x40, 0x20, 0x80, 0x1f, 0x00 };

/* The bitmap a marker draws and its size: the plane turned to the track of the
 * flight that anchors the group, where the directions of the kept sample are
 * known; the ring where they are not. The plane is turned into one buffer, valid
 * until the next call. */
_Static_assert(PLANE_SIZE == 2 * MARKER_RADIUS, "the plane spans the marker");
static const uint8_t *marker_bits(const marker_t *m, int *size)
{
    static uint8_t plane[PLANE_BYTES];
    uint8_t        track = headings_valid ? headings_data[m->names[0]] : TRACK_UNKNOWN;
    if (track != TRACK_UNKNOWN) {
        plane_turn(plane_direction(track), plane);
        *size = PLANE_SIZE;
        return plane;
    }
    *size = RING_SIZE;
    return ring;
}

/* The marker of a group, on a paper outline one pixel wide as around the home
 * icon: it keeps the marker readable on the land's dots without a paper square
 * over the map. */
static void marker_draw(const marker_t *m)
{
    int            size;
    const uint8_t *bits = marker_bits(m, &size);
    const int      x = m->x - size / 2;
    const int      y = m->y - size / 2;
    gfx_set_color(HOST_PAPER);
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            gfx_draw_bitmap(x + dx, y + dy, size, size, bits);
        }
    }
    gfx_set_color(HOST_INK);
    gfx_draw_bitmap(x, y, size, size, bits);
}

static int label_lines(const marker_t *m, char lines[3][48])
{
    int        rows = m->count < 2 ? 1 : 2;
    app_text_t text;
    for (int i = 0; i < rows; i++) {
        packed_flight_t flight = cache.flights[m->names[i]];
        char            callsign[CALLSIGN_MAX + 1];
        flight_callsign(flight, callsign);
        bool estimated = flight_estimated(flight);
        if (m->count == 1 && !callsign[0] && !estimated) {
            return 0;
        }
        app_text_start(&text, lines[i], sizeof lines[i]);
        if (estimated) {
            app_text_add(&text, "~");
        }
        const char *name = callsign;
        if (!name[0] && m->count > 1) {
            name = app_string(STR_UNNAMED);
        }
        app_text_add(&text, name);
    }
    if (m->count > 2) {
        app_text_start(&text, lines[2], sizeof lines[2]);
        app_text_add(&text, app_string(STR_MORE_PREFIX));
        app_text_add_number(&text, m->count - 2);
        app_text_add(&text, app_string(STR_MORE_SUFFIX));
        rows++;
    }
    return rows;
}

typedef struct {
    const marker_t *markers;
    int             count, used;
    box_t           occupied[1 + MAP_LABELS_MAX];
} label_space_t;

/* A label covers no other label, no marker and not the home icon. */
static bool badge_fits(box_t badge, const label_space_t *space)
{
    /* The same paper as a marker keeps between itself and the edge of the map. */
    const int edge = EDGE_GAP + 1;
    if (badge.x < edge || badge.x + badge.w > MAP_W - edge || badge.y < edge ||
        badge.y + badge.h > MAP_H - edge) {
        return false;
    }
    for (int i = 0; i < space->used; i++) {
        if (overlaps(badge, space->occupied[i])) {
            return false;
        }
    }
    const int r = MARKER_RADIUS;
    for (int i = 0; i < space->count; i++) {
        const marker_t *m = &space->markers[i];
        if (overlaps(badge, (box_t){ m->x - r, m->y - r, 2 * r + 1, 2 * r + 1 })) {
            return false;
        }
    }
    return true;
}

/* Beside the marker, right or left, as near its height as the neighbours allow. An empty
 * box: the label does not fit and the marker stays without one. */
static box_t place_badge(const marker_t *m, int w, int h, const label_space_t *space)
{
    int columns[] = { m->x + MARKER_RADIUS + 3, m->x - MARKER_RADIUS - 3 - w };
    for (int step = 0; step <= 2 * LABEL_SHIFT_MAX; step++) {
        int dy = (step + 1) / 2 * (step % 2 ? -1 : 1);
        for (int side = 0; side < 2; side++) {
            box_t b = { columns[side], m->y - h / 2 + dy, w, h };
            if (badge_fits(b, space)) {
                return b;
            }
        }
    }
    return (box_t){ 0 };
}

typedef struct {
    box_t box;
    int   rows;
    char  lines[3][48];
} badge_t;

static box_t layout_badge(const marker_t *m, badge_t *badge, const label_space_t *space)
{
    badge->rows = label_lines(m, badge->lines);
    if (!badge->rows) {
        return (box_t){ 0 };
    }
    int width = 0;
    for (int i = 0; i < badge->rows; i++) {
        int w = app_text_width(SMALL, badge->lines[i]);
        if (w > width) {
            width = w;
        }
    }
    int h = gfx_font_cap_height(SMALL) + 6 + (badge->rows - 1) * gfx_font_height(SMALL);
    return place_badge(m, width + 8, h, space);
}

static void draw_badge(const badge_t *badge)
{
    box_t b = badge->box;
    gfx_set_color(HOST_PAPER);
    gfx_draw_rect(b.x - 1, b.y - 1, b.w + 2, b.h + 2, HOST_RECT_OUTLINE);
    gfx_set_color(HOST_INK);
    rect(b.x, b.y, b.w, b.h);
    gfx_set_color(HOST_PAPER);
    int top = b.y + 3 + gfx_font_cap_height(SMALL) - gfx_font_ascent(SMALL);
    int pitch = gfx_font_height(SMALL);
    for (int i = 0; i < badge->rows; i++) {
        app_draw_text(b.x + 4, top + i * pitch, SMALL, badge->lines[i]);
    }
    gfx_set_color(HOST_INK);
}

/* Reserve the marker array only while placing flight labels. */
static __attribute__((noinline)) void draw_labels(void)
{
    marker_t markers[FLIGHTS_MAX];
    int      count = 0;
    for (int i = 0; i < cache.header.count; i++) {
        host_map_point_t p = flight_point(cache.flights[i]);
        /* An aircraft at the very edge waits: its marker would be cut by the frame. */
        const int edge = MARKER_RADIUS + EDGE_GAP;
        if (p.x < edge || p.x >= MAP_W - edge || p.y < edge || p.y >= MAP_H - edge) {
            continue;
        }
        group_flight(markers, &count, p.x, p.y, i);
    }

    label_space_t space = { .markers = markers,
                            .count = count,
                            .used = 1,
                            .occupied = { { MAP_W / 2 - 7, MAP_H / 2 - 7, 15, 15 } } };
    /* Nearest first, as many labels as fit. Leaders go behind the markers and the text. */
    int16_t labelled[MAP_LABELS_MAX];
    badge_t badge;
    int     shown = 0;
    for (int i = 0; i < count && shown < MAP_LABELS_MAX; i++) {
        const marker_t *m = &markers[i];
        box_t           b = layout_badge(m, &badge, &space);
        if (b.w) {
            labelled[shown++] = (int16_t)i;
            space.occupied[space.used++] = b;
            if (b.y + b.h / 2 != m->y) {
                gfx_draw_line(m->x, m->y, b.x > m->x ? b.x : b.x + b.w, b.y + b.h / 2);
            }
        }
    }
    for (int i = 0; i < count; i++) {
        marker_draw(&markers[i]);
    }
    for (int i = 0; i < shown; i++) {
        badge.rows = label_lines(&markers[labelled[i]], badge.lines);
        badge.box = space.occupied[1 + i];
        draw_badge(&badge);
    }
}

static void draw_map(void)
{
    gfx_draw_map(&map);
    /* Home goes under the aircraft: one flying over it keeps its whole marker. */
    /* A paper outline one pixel wide keeps the icon readable on the land's dots. */
    gfx_set_color(HOST_PAPER);
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            gfx_draw_icon(MAP_W / 2 - 5 + dx, MAP_H / 2 - 5 + dy, HOST_ICON_HOME, 1);
        }
    }
    gfx_set_color(HOST_INK);
    gfx_draw_icon(MAP_W / 2 - 5, MAP_H / 2 - 5, HOST_ICON_HOME, 1);
    draw_labels();
    /* The credit stands on paper below the map; markers at the map's edge do not reach into it. */
    gfx_set_color(HOST_PAPER);
    rect(0, MAP_H, MAP_W, gfx_height() - MAP_H);
    gfx_set_color(HOST_INK);
    credit_draw();
}

/* The map shows what was last received; network and age are not reported on it. */
static void draw_notice(bool list)
{
    const char *notice = NULL;
    if (!placed) {
        notice = app_string(STR_LOCATION);
    } else if (list && !cache.header.count) {
        notice = app_string(STR_CLEAR);
    } else if (cache.header.limited == 1 && cache.header.count) {
        notice = app_string(STR_MORE_NEARBY);
    }
    if (!notice) {
        return;
    }
    gfx_set_color(HOST_PAPER);
    rect(4, 0, app_text_width(SMALL, notice) + 8, gfx_font_height(SMALL));
    gfx_set_color(HOST_INK);
    app_draw_text(8, 0, SMALL, notice);
}

static void draw_list(void)
{
    const int width = gfx_width();
    const int top = gfx_font_height(SMALL) > HOST_UI_MARGIN ? gfx_font_height(SMALL) + 2 : HOST_UI_MARGIN + 2;
    const int footer = MAP_H;
    const int pitch = (footer - top) / LIST_ROWS, count = cache.header.count;
    const int right = width - (count > LIST_ROWS ? 12 : 0);
    for (int row = scene.first; row < scene.first + LIST_ROWS && row < count; row++) {
        flight_t f = flight_decode(cache.flights[row], map.m_per_px);
        int      y = top + (row - scene.first) * pitch;
        int      baseline = y + 7 + gfx_font_cap_height(HOST_FONT_TEXT);
        int      caption = baseline + 7 + gfx_font_cap_height(SMALL);
        if (row == scene.selected) {
            rect(8, y, right - 16, caption + 7 - y);
            gfx_set_color(HOST_PAPER);
        }
        app_draw_text(HOST_UI_MARGIN, baseline - gfx_font_ascent(HOST_FONT_TEXT), HOST_FONT_TEXT,
                      f.callsign[0] ? f.callsign : app_string(STR_UNNAMED));
        int route_width = right - 2 * HOST_UI_MARGIN;
        if (f.distance_km >= 0) {
            char       distance[16];
            app_text_t text;
            app_text_start(&text, distance, sizeof distance);
            if (f.estimated) {
                app_text_add(&text, "~");
            }
            app_text_add_number(&text, f.distance_km);
            app_text_add(&text, " ");
            app_text_add(&text, app_string(STR_KM));
            int distance_x = right - HOST_UI_MARGIN -
                             app_text_width(HOST_FONT_TEXT | HOST_FONT_TABULAR, distance);
            route_width = distance_x - HOST_UI_MARGIN - 8;
            app_draw_text(distance_x, (baseline + caption) / 2 - gfx_font_ascent(HOST_FONT_TEXT),
                          HOST_FONT_TEXT | HOST_FONT_TABULAR, distance);
        }
        route_draw(list_route(row), HOST_UI_MARGIN, caption - gfx_font_ascent(SMALL), route_width);
        gfx_set_color(HOST_INK);
    }
    if (count > LIST_ROWS) {
        int track = LIST_ROWS * pitch - 12, thumb = track * LIST_ROWS / count;
        if (thumb < 2) {
            thumb = 2;
        }
        int offset = (track - thumb) * scene.first / (count - LIST_ROWS);
        rect(width - 7, top + 4, 1, track);
        rect(width - 9, top + 4 + offset, 5, thumb);
    }
    credit_draw();
}

void app_on_draw(void)
{
    gfx_set_color(HOST_INK);
    /* The header names the place only: the groups of labelled aircraft are not screens. */
    header_set_text(HOST_HEADER_LEFT, city, app_text_length(city));
    bool gone = scene.view == CARD_VIEW && scene.card.missing;
    if (scene.view == CARD_VIEW) {
        card_draw(&scene.card, gone ? STR_GONE : STR_LOADING);
        return;
    }
    if (scene.view == LIST_VIEW) {
        draw_list();
    } else if (placed) {
        draw_map();
    }
    draw_notice(scene.view == LIST_VIEW);
}
