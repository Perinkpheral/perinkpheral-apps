/* SPDX-License-Identifier: MIT */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "strings.h"

/* Every text buffer here has a positive capacity. Keep the shared initialization
 * out of callers so protocol builders stay within the application area. */
__attribute__((noinline)) static void text_start(app_text_t *text, char *buffer, int32_t capacity)
{
    text->next = buffer;
    text->last = buffer + capacity - 1;
    *buffer = '\0';
}

/* Headers, URLs and RPC arguments share the same three-part append. */
__attribute__((noinline)) static void text_parts(app_text_t *text, const char *first, const char *middle,
                                                 const char *last)
{
    app_text_add(text, first);
    app_text_add(text, middle);
    app_text_add(text, last);
}
__attribute__((noinline)) static void text_join(char *out, int32_t capacity, const char *first,
                                                const char *middle, const char *last)
{
    app_text_t text;
    text_start(&text, out, capacity);
    text_parts(&text, first, middle, last);
}
__attribute__((noinline)) static void text_copy(char *to, int32_t capacity, const char *from)
{
    text_join(to, capacity, from, "", "");
}

/* All displayed quantities are nonnegative. Append at most ten bounded digits
 * directly, without a reverse buffer and a second copy pass. */
__attribute__((noinline)) static void positive_number(app_text_t *text, uint32_t value)
{
    uint32_t quotient = value / 10;
    if (quotient) {
        positive_number(text, quotient);
    }
    if (text->next != text->last) {
        *text->next++ = (char)('0' + value % 10);
        *text->next = '\0';
    }
}

void                                *memcpy(void *to, const void *from, size_t size);
void                                *memset(void *to, int value, size_t size);
__attribute__((noinline)) static int compare_bytes(const void *a, const void *b, size_t size, uint8_t ignore)
{
    const uint8_t *left = a, *right = b;
    while (size--) {
        if ((*left++ ^ *right++) & ~ignore) {
            return 1;
        }
    }
    return 0;
}

/* Keep string comparison in the SDK rather than duplicating its traversal. */
#define same_text app_text_equal

/* Valid hexadecimal identities may differ only in ASCII case. */
#define same_hash(a, b) (!compare_bytes((a), (b), 40, 32))

#define LIMIT        20
#define REFRESH_POLL 0  /* the manifest's refresh poll, at the "every" setting's pace */
#define EVENTS       60 /* Twenty pending notices plus two transitions for every tracked torrent. */
#define ROWS         4
#define VERSION      6
#define MARGIN       HOST_UI_MARGIN
#define HEADER_SIZE  ((int32_t)sizeof(disk_header_t))

enum { DOWNLOADING, QUEUED, STALLED, PAUSED, CHECKING, ERROR, FINISHED, SEEDING, UNKNOWN };
enum { QB, TRANSMISSION, DELUGE, CLIENTS };
enum { PROBE, LOGIN, LIST, PAUSE, RESUME, HOSTS, CONNECT, CONNECTED };
enum { READY, UNREACHABLE, REFUSED, NOT_FOUND, DAEMON_OFFLINE, CREDENTIALS_LONG };

/* Every client uses the stable info hash, including action targets after a restart. */
typedef struct {
    uint64_t size;
    uint32_t down, up;
    int32_t  eta;
    uint16_t percent; /* hundredths of one percent */
    uint8_t  state, paused : 1, complete : 1;
    char     id[41];              /* Keep the exact client spelling for action requests. */
    char     name[64], error[20]; /* only short client messages are shown */
} torrent_t;
_Static_assert(sizeof(torrent_t) == 152, "Twenty records fit in one 4 KiB file block");

typedef struct {
    uint32_t id; /* snapshot generation; receipts supply the torrent and kind */
    int32_t  kind;
    char     name[64], detail[20];
} event_t;
typedef struct {
    uint32_t magic, pairing, sequence, checksum;
    int32_t  count, bytes;
    union {
        uint8_t order[LIMIT];
        /* Notices do not use the display order. Keep receipts tied to the old
         * snapshot until all of its transitions have durable queue entries. */
        struct {
            uint32_t baseline, queued[2];
        } progress;
    };
} disk_header_t;
typedef struct {
    const char   *names[2];
    disk_header_t header;
    int32_t       slot;
    bool          dirty;
} disk_t;
typedef struct {
    int64_t numbers[10];
    /* State/error text shares the hash-sized fields across client schemas. */
    char name[64], detail[2][41], types[10];
    bool cut[10];
} record_fields_t;
typedef union {
    record_fields_t record;
    char            address[256];
} scratch_t;
static scratch_t scratch;
/* One opaque scratch base serves record fields and the address buffer. */
static scratch_t *volatile scratch_base = &scratch;
#define record_base (&scratch_base->record)
static disk_t snapshot = { .names = { "downloads-a", "downloads-b" }, .slot = -1 };
static disk_t notices = { .names = { "notices-a", "notices-b" }, .slot = -1 };
/* Staging must survive acknowledgements that rewrite either queue slot during LIST.
 * It has one file, so its read slot stays fixed rather than alternating. */
static disk_t staged = { .names = { "notices-stage", "notices-stage" }, .slot = 0 };
/* Both lists live in alternate files. RAM holds only their small display indexes. */
static disk_header_t incoming;
static disk_header_t *volatile incoming_base = &incoming;
static disk_t *volatile snapshot_base = &snapshot;
static uint8_t incoming_ranks[LIMIT];
static disk_header_t *volatile batch_base = &staged.header;
static disk_t *volatile notices_base = &notices;
static bool    events_staged, snapshot_staged;
static int32_t count, coming_count;
static bool    storage_failed, restore_failed, focused, receiving;

typedef struct {
    int32_t  version;
    uint32_t pairing, boot;
    int64_t  retry_at, next_refresh, action_at;
    /* Route bits: alternate RPC path, stripped browser suffix, origin only,
     * index.html only (keep a possible /web reverse-proxy prefix). */
    int32_t client, route, status;
    uint8_t modern, qb5, reauth, pending, expected, checks;
    /* qb5: 0 is 4.x, 1 is 5.x, 2 needs cookie renewal, 3 is an unconfirmed probe. */
    char target[41];
    char session[256];
} connection_t;
static connection_t connection;
/* Opaque bases let wasm use short field offsets instead of repeated global relocations. */
static connection_t *volatile connection_base = &connection;
static int32_t  origin_length, browser_suffix;
static uint32_t current_pairing;
static bool     configured, root_path;
static int32_t  active_tag = -1;
static int64_t  asked_at = -1;
/* `fresh_until`: the uptime until which the list asked for last is fresh, for the visit that
 * comes back to the card; kept with the session and never written to the store. 0: ask. */
typedef struct {
    int32_t  selected, first, card;
    char     target[41];
    uint32_t boot;
    int64_t  fresh_until;
} place_t;
static place_t place;
static place_t *volatile place_base = &place;
APP_SESSION_FITS(place_t);

/* These resets are shared by load, settings, interrupted and completed replies. */
__attribute__((noinline)) static void stop_stream(void)
{
    receiving = false;
    active_tag = -1;
}
__attribute__((noinline)) static void reset_connection(void)
{
    connection_t *c = connection_base;
    memset(c, 0, sizeof *c);
    c->version = VERSION;
    c->pairing = current_pairing;
    c->client = -1;
}

__attribute__((noinline)) static const char *word(int32_t id)
{
    return app_string(id);
}
__attribute__((noinline)) static uint32_t hash_bytes(uint32_t hash, const void *bytes, int32_t length)
{
    const uint8_t *p = bytes;
    for (int32_t i = 0; i < length; i++) {
        hash = (hash ^ p[i]) * 16777619u;
    }
    return hash;
}
__attribute__((noinline)) static int32_t checked_read(int32_t result)
{
    if (result < 0 && result != HOST_ERR_NOT_FOUND) {
        restore_failed = true;
    }
    return result;
}
__attribute__((noinline)) static int32_t read_store(const char *key, void *bytes, int32_t size)
{
    return checked_read(kv_get(key, app_text_length(key), bytes, size));
}
/* Journal and connection writes share one sticky failure result. */
__attribute__((noinline)) static bool storage_result(bool ok)
{
    if (!ok) {
        storage_failed = true;
    }
    return ok;
}
__attribute__((noinline)) static void save_connection(void)
{
    connection_t saved;
    if (!restore_failed && (read_store("connection", &saved, sizeof saved) != sizeof saved ||
                            compare_bytes(&connection, &saved, sizeof saved, 0))) {
        storage_result(app_state_save("connection", &connection, sizeof connection));
    }
}

__attribute__((noinline)) static void clear_action(void)
{
    connection_t *c = connection_base;
    c->pending = c->expected = 0;
}
__attribute__((noinline)) static void interrupt_action(void)
{
    if (receiving && connection.pending) {
        clear_action();
    }
}
/* A validated probe, action or list shares the same successful connection reset. */
__attribute__((noinline)) static void connection_ready(void)
{
    connection_t *c = connection_base;
    c->status = READY;
    c->reauth = 0;
}
__attribute__((noinline)) static void set_status(int32_t status)
{
    connection.status = status;
    if (status != READY) {
        clear_action();
    }
    save_connection();
}
/* A protected qBittorrent version still needs probing after login. Other
 * failed probes have not established a client or its action vocabulary. */
__attribute__((noinline)) static void failed_request(int32_t operation)
{
    connection_t *c = connection_base;
    stop_stream();
    if (operation == PROBE && c->qb5 != 2) {
        c->client = -1;
    }
    set_status(UNREACHABLE);
}
/* Boot-bound deadlines share the same clock check for actions and retries. */
__attribute__((noinline)) static bool before_deadline(int64_t deadline)
{
    return connection.boot == time_boot_id() && time_uptime_ms() < deadline;
}
__attribute__((noinline)) static bool action_waiting(void)
{
    connection_t *c = connection_base;
    return c->expected && before_deadline(c->action_at + 10000);
}
__attribute__((noinline)) static void action_schedule(void)
{
    int64_t left = connection.action_at + 2000 + connection.checks * 4000 - time_uptime_ms();
    timer_set(1, action_waiting() ? (left > 0 ? (int32_t)left : 1) : 0);
}

/* Header, checksum and item reads share error tracking. An unreadable journal
 * blocks writes until load can restore it, even when an older slot is readable. */
__attribute__((noinline)) static int32_t read_file(const char *name, int32_t offset, void *bytes,
                                                   int32_t size)
{
    return checked_read(file_read(name, app_text_length(name), offset, bytes, size));
}
/* Journal writes and obsolete-file removal share the same failure handling. */
__attribute__((noinline)) static bool write_file(const char *name, int32_t offset, const void *bytes,
                                                 int32_t length)
{
    return storage_result(!restore_failed &&
                          file_write(name, app_text_length(name), offset, bytes, length) == HOST_OK);
}
/* Verify either journal with one record of scratch, also used when publishing a list. */
__attribute__((noinline)) static bool disk_checksum(disk_t *disk, int32_t slot, int32_t bytes, uint32_t *sum)
{
    const char *name = disk->names[slot];
    uint8_t     buffer[128];
    *sum = 2166136261u;
    for (int32_t at = 0; at < bytes;) {
        int32_t n = bytes - at;
        if (n > (int32_t)sizeof buffer) {
            n = sizeof buffer;
        }
        if (read_file(name, HEADER_SIZE + at, buffer, n) != n) {
            return false;
        }
        *sum = hash_bytes(*sum, buffer, n);
        at += n;
    }
    return true;
}
/* Both files fit in two 4 KiB blocks. A failed or partial write never replaces the last slot. */
__attribute__((noinline)) static bool disk_read(disk_t *disk, int32_t item_size)
{
    disk_header_t headers[2] = { 0 };
    bool          present[2] = { false, false };
    for (int32_t i = 0; i < 2; i++) {
        const char    *name = disk->names[i];
        disk_header_t *h = &headers[i];
        int32_t        result = read_file(name, 0, h, HEADER_SIZE);
        if (result != HEADER_SIZE) {
            continue;
        }
        /* Settings are durable before their callback. Recover interrupted pairing
         * resets on load too, without deleting anything after a failed read. */
        if (h->pairing != current_pairing) {
            restore_failed |= !write_file(name, 0, NULL, 0);
            continue;
        }
        present[i] = h->magic == 0x444C3032 && h->count >= 0 &&
                     h->count <= (item_size == sizeof(torrent_t) ? LIMIT : EVENTS) &&
                     h->bytes == h->count * item_size;
    }
    int32_t first = headers[1].sequence > headers[0].sequence ? 1 : 0;
    for (int32_t turn = 0; turn < 2; turn++) {
        int32_t slot = first ^ turn;
        if (!present[slot]) {
            continue;
        }
        int32_t  bytes = headers[slot].bytes;
        uint32_t sum;
        if (disk_checksum(disk, slot, bytes, &sum) && sum == headers[slot].checksum) {
            disk->header = headers[slot];
            disk->slot = slot;
            disk->dirty = false;
            return true;
        }
    }
    disk->header = (disk_header_t){ 0 };
    disk->slot = -1;
    disk->dirty = false;
    return false;
}
__attribute__((noinline)) static bool disk_item(disk_t *disk, int32_t index, void *item, int32_t size)
{
    if (disk->slot < 0 || (uint32_t)index >= (uint32_t)disk->header.count) {
        return false;
    }
    const char *name = disk->names[disk->slot];
    return storage_result(read_file(name, HEADER_SIZE + index * size, item, size) == size);
}
/* An unpublished alternate slot stages events while the complete answer is validated. */
__attribute__((noinline)) static bool disk_write(disk_t *disk, int32_t offset, const void *bytes,
                                                 int32_t length)
{
    const char *name = disk->names[disk->slot == 0 ? 1 : 0];
    return write_file(name, offset, bytes, length);
}
__attribute__((noinline)) static bool disk_begin(disk_t *disk, disk_header_t *h)
{
    *h = (disk_header_t){ .pairing = current_pairing,
                          .sequence = disk->header.sequence + 1,
                          .checksum = 2166136261u };
    /* Overwriting does not truncate. Reclaim the inactive slot's old blocks while
     * the committed slot stays intact, leaving room for the language tables. */
    return disk_write(disk, 0, NULL, 0) && disk_write(disk, 0, h, HEADER_SIZE);
}
__attribute__((noinline)) static bool disk_append(disk_t *disk, disk_header_t *h, const void *bytes,
                                                  int32_t length)
{
    if (!disk_write(disk, HEADER_SIZE + h->bytes, bytes, length)) {
        return false;
    }
    h->checksum = hash_bytes(h->checksum, bytes, length);
    h->bytes += length;
    h->count++;
    return true;
}
__attribute__((noinline)) static bool disk_commit(disk_t *disk, disk_header_t *h)
{
    h->magic = 0;
    if (!disk_write(disk, 0, h, HEADER_SIZE)) {
        return false;
    }
    h->magic = 0x444C3032;
    if (!disk_write(disk, 0, &h->magic, sizeof h->magic)) {
        return false;
    }
    disk->slot = disk->slot == 0 ? 1 : 0;
    disk->header = *h;
    disk->dirty = false;
    return true;
}
/* Snapshot prefixes and notice queues copy through the same bounded record buffer. */
__attribute__((noinline)) static bool copy_records(disk_t *from, disk_t *to, disk_header_t *h, int32_t first,
                                                   int32_t last, int32_t size)
{
    uint8_t item[sizeof(torrent_t)];
    for (int32_t i = first; i < last; i++) {
        if (!disk_item(from, i, item, size) || !disk_append(to, h, item, size)) {
            return false;
        }
    }
    return true;
}
/* Until the first changed physical record, the committed prefix is our staging.
 * Copy it only when a changed record or a shorter list needs an alternate file. */
static bool stage_snapshot(void)
{
    disk_t        *disk = snapshot_base;
    disk_header_t *h = incoming_base;
    disk_header_t  header;
    if (!disk_begin(disk, &header)) {
        return false;
    }
    memcpy(h, &header, offsetof(disk_header_t, order));
    snapshot_staged = copy_records(disk, disk, h, 0, coming_count, sizeof(torrent_t));
    return snapshot_staged;
}
static bool save_snapshot(void)
{
    disk_t        *disk = snapshot_base;
    disk_header_t *h = incoming_base;
    if (!snapshot_staged) {
        /* Equal physical records have equal ranks and therefore equal display order. */
        if (disk->slot >= 0 && disk->header.count == coming_count) {
            return true;
        }
        if (!stage_snapshot()) {
            return false;
        }
    }
    h->count = coming_count;
    h->bytes = coming_count * (int32_t)sizeof(torrent_t);
    if (!storage_result(disk_checksum(disk, disk->slot == 0 ? 1 : 0, h->bytes, &h->checksum))) {
        return false;
    }
    disk->dirty = true;
    return disk_commit(disk, h);
}
__attribute__((noinline)) static bool raw_record(int32_t index, torrent_t *record)
{
    return (uint32_t)index < (uint32_t)count &&
           disk_item(&snapshot, snapshot.header.order[index], record, sizeof *record);
}
__attribute__((noinline)) static bool get_record(int32_t index, torrent_t *record)
{
    if (!raw_record(index, record)) {
        return false;
    }
    /* Old snapshots may still contain the retired completed/stopped state. */
    if (record->state == FINISHED) {
        record->state = PAUSED;
        record->paused = true;
    }
    if (action_waiting() && same_hash(record->id, connection.target)) {
        record->paused = connection.expected == PAUSE;
        record->state = record->paused ? PAUSED : record->complete ? SEEDING : DOWNLOADING;
        record->eta = -1;
        if (record->paused) {
            record->down = record->up = 0;
        }
    }
    return true;
}
/* Selection, card restoration and transition detection all resolve the same stable identity. */
__attribute__((noinline)) static int32_t find_record(const char id[41], torrent_t *record)
{
    for (int32_t i = 0; i < count; i++) {
        if (raw_record(i, record) && same_hash(record->id, id)) {
            return i;
        }
    }
    return -1;
}
__attribute__((noinline)) static void open_card(void)
{
    place_t  *p = place_base;
    torrent_t t;
    if (get_record(p->selected, &t)) {
        p->card = 1;
        memcpy(p->target, t.id, sizeof p->target);
    }
}
__attribute__((noinline)) static bool card_record(torrent_t *record)
{
    place_t *p = place_base;
    int32_t  selected = find_record(p->target, record);
    if (selected < 0) {
        p->card = 0;
        return false;
    }
    p->selected = selected;
    return get_record(selected, record);
}
static int32_t rank_of(const torrent_t *t)
{
    static const uint8_t ranks[] = { 0, 1, 1, 1, 1, 2, 3, 3, 1 };
    return ranks[t->state];
}
__attribute__((noinline)) static void make_order(void)
{
    place_t *p = place_base;
    if (p->selected >= count) {
        p->selected = count > 0 ? count - 1 : 0;
    }
    if (p->first > p->selected) {
        p->first = p->selected;
    }
    if (p->first < p->selected - ROWS + 1) {
        p->first = p->selected - ROWS + 1;
    }
    if (p->first > count - ROWS) {
        p->first = count > ROWS ? count - ROWS : 0;
    }
}
__attribute__((noinline)) static int32_t quantity_text(uint64_t value, int32_t maximum, char *out,
                                                       int32_t size, const char *suffix)
{
    int32_t unit = 0, decimal = 0;
    while (unit < maximum && value >= 1000) {
        decimal = (int32_t)(value % 1000 / 100);
        value /= 1000;
        unit++;
    }
    app_text_t text;
    text_start(&text, out, size);
    positive_number(&text, (int32_t)value);
    if (unit) {
        app_text_add(&text, word(STR_DECIMAL_POINT));
        positive_number(&text, decimal);
    }
    app_text_add(&text, suffix);
    return unit;
}
/* The notice and card share size formatting; the card keeps value and unit separate. */
__attribute__((noinline)) static const char *size_parts(uint64_t value, char *out, int32_t size)
{
    if (value == UINT64_MAX) {
        text_copy(out, size, word(STR_UNKNOWN));
        return "";
    }
    return word(STR_SIZE_UNIT_0 + quantity_text(value, 4, out, size, ""));
}
static void size_text(uint64_t value, char *out, int32_t size)
{
    const char *unit = size_parts(value, out, size);
    if (*unit) {
        app_text_t text = { .next = out + app_text_length(out), .last = out + size - 1 };
        text_parts(&text, " ", unit, "");
    }
}
static bool get_event(int32_t index, event_t *event)
{
    return disk_item(&notices, index, event, sizeof *event);
}
/* Merge staged transitions and copy the acknowledged queue with the same loop. */
__attribute__((noinline)) static bool append_events(disk_t *from, disk_header_t *h, int32_t first)
{
    return copy_records(from, &notices, h, first, from->header.count, sizeof(event_t));
}
__attribute__((noinline)) static bool copy_events(disk_header_t *h, int32_t first)
{
    if (!disk_begin(&notices, h)) {
        return false;
    }
    h->progress = notices.header.progress;
    return append_events(&notices, h, first);
}
static bool save_events(void)
{
    disk_header_t h;
    notices.dirty = true;
    /* Only a reply in progress still needs staging. Two full queue slots and
     * both snapshots then fit beside the two 4 KiB Russian language files. */
    if (!receiving && !disk_write(&staged, 0, NULL, 0)) {
        return false;
    }
    if (!copy_events(&h, 1)) {
        return false;
    }
    return disk_commit(&notices, &h);
}
__attribute__((noinline)) static void queue_event(const torrent_t *t, int32_t kind, int32_t index)
{
    /* The snapshot still advances when a notice is disabled, so it cannot replay later. */
    int32_t group = kind == STR_DOWNLOADED;
    char    enabled[2];
    app_setting(group ? "notify_done" : "notify_errors", enabled, sizeof enabled);
    if (enabled[0] == '0') {
        return;
    }
    disk_header_t       *batch = batch_base;
    disk_t              *queue = notices_base;
    uint32_t             bit = 1u << index;
    uint32_t             baseline = snapshot.header.sequence;
    const disk_header_t *receipts = events_staged ? batch : &queue->header;
    bool                 same_baseline = receipts->progress.baseline == baseline;
    if (same_baseline && (receipts->progress.queued[group] & bit)) {
        return;
    }
    if (!events_staged) {
        if (!disk_begin(&staged, batch)) {
            return;
        }
        events_staged = true;
        if (same_baseline) {
            batch->progress = receipts->progress;
        }
        batch->progress.baseline = baseline;
    }
    /* Receipts identify the baseline generation, torrent index and transition kind.
     * An older unacknowledged Error is a distinct event after recovery. */
    /* Polling reserves a whole forty-event batch. Never publish a partial batch. */
    if (queue->header.count + batch->count >= EVENTS) {
        storage_result(false);
        return;
    }
    event_t event = { .id = baseline, .kind = kind };
    text_copy(event.name, sizeof event.name, t->name);
    if (group) {
        size_text(t->size, event.detail, sizeof event.detail);
    } else {
        text_copy(event.detail, sizeof event.detail, t->error[0] ? t->error : "Client error");
    }
    if (disk_append(&staged, batch, &event, sizeof event)) {
        batch->progress.queued[group] |= bit;
    }
}
__attribute__((noinline)) static void request_notices(void)
{
    if (notices.header.count && !focused) {
        screen_request();
    }
}
static bool accept_records(void)
{
    place_t *p = place_base;
    if (storage_failed) {
        return false;
    }
    if (events_staged) {
        disk_header_t h;
        if (!copy_events(&h, 0)) {
            return false;
        }
        disk_header_t *batch = batch_base;
        h.progress = batch->progress;
        if (!append_events(&staged, &h, 0) || !disk_commit(&notices, &h)) {
            return false;
        }
    }
    request_notices();
    torrent_t selected;
    bool      had_selected = count && get_record(p->selected, &selected);
    if (!save_snapshot()) {
        return false;
    }
    count = coming_count;
    if (had_selected) {
        torrent_t t;
        int32_t   at = find_record(selected.id, &t);
        if (at >= 0) {
            p->selected = at;
        } else if (p->card) {
            p->card = 0;
            screen_redraw(HOST_REDRAW_SOON);
        }
    }
    make_order();
    return true;
}

#include "stream.h"

/* Resolve a string's destination and capacity together, once per wire field. */
static void field_string(record_fields_t *fields, int32_t index, const char *text)
{
    char   *out = fields->detail[index == 6 || index == 9];
    int32_t capacity = sizeof fields->detail[0];
    if (!index) {
        out = fields->name;
        capacity = sizeof fields->name;
    }
    fields->cut[index] = string_value(out, capacity, text, reader.cut);
}
/* Adapter requests and record reducers share no drawing state. */
typedef struct {
    const char    *fields, *states;
    const uint8_t *state_values;
} adapter_t;
static const adapter_t                adapters[CLIENTS];
__attribute__((noinline)) static void request(int32_t operation, int32_t method, const char *suffix,
                                              const char *body, const char *type);
static void                           refresh(bool is_due);
static void                           probe_next(void);

/* Detection, authentication and listing share one bounded adapter dispatch. */
__attribute__((noinline)) static void client_request(int32_t operation);

static int32_t field_index(const char *list, const char *key);

#include "adapters.h"

/* Reduce each complete record; retain the stable first LIMIT records by display rank. */
typedef struct {
    int64_t rpc_code;
    int32_t record_depth, list_depth, stream_operation, host_count, host_field, rpc_result;
    int32_t status;
    bool    envelope_shape, rpc_failed, rpc_id, daemon_offline, action_confirmed, bad_records;
} response_t;
static response_t response;
static response_t *volatile response_base = &response;

/* Scalar results keep their tokenizer kinds; validated RPC results use the low values. */
enum { RESULT_ABSENT, RESULT_OBJECT, RESULT_SUCCESS, RESULT_TRUE = 't', RESULT_FALSE = 'f' };

static const char *stream_key(int32_t depth)
{
    return depth > 0 && depth <= 4 ? reader.keys[depth - 1] : "";
}
/* The exact RPC field list is also the parser's schema: keep each wire key once. */
__attribute__((noinline)) static int32_t field_index(const char *list, const char *key)
{
    /* Trusted schemas start with an array, a nested array, or {"fields":[. */
    list += *list == '{' ? 11 : list[1] == '[' ? 2 : 1;
    int32_t length = app_text_length(key);
    for (int32_t i = 0; *list == '"'; i++) {
        const char *start = ++list;
        while (*list != '"') {
            list++;
        }
        if (list - start == length && !compare_bytes(start, key, (size_t)length, 0)) {
            return i;
        }
        list += 2;
    }
    return -1;
}
static void retain_record(const torrent_t *t)
{
    disk_t        *disk = snapshot_base;
    disk_header_t *h = incoming_base;
    torrent_t      old;
    int32_t        i = find_record(t->id, &old);
    if (i >= 0) {
        if (old.state != ERROR && t->state == ERROR) {
            queue_event(t, STR_ERROR, i);
        }
        if (!old.complete && t->complete) {
            queue_event(t, STR_DOWNLOADED, i);
        }
    }
    int32_t at = 0, rank = rank_of(t);
    while (at < coming_count && incoming_ranks[at] <= rank) {
        at++;
    }
    if (at < LIMIT) {
        uint8_t slot = coming_count < LIMIT ? (uint8_t)coming_count : h->order[LIMIT - 1];
        if (!snapshot_staged &&
            (!disk_item(disk, slot, &old, sizeof old) || compare_bytes(&old, t, sizeof old, 0)) &&
            !stage_snapshot()) {
            return;
        }
        if (snapshot_staged && !disk_write(disk, HEADER_SIZE + slot * (int32_t)sizeof *t, t, sizeof *t)) {
            return;
        }
        if (coming_count < LIMIT) {
            coming_count++;
        }
        for (int32_t i = coming_count - 1; i > at; i--) {
            h->order[i] = h->order[i - 1];
            incoming_ranks[i] = incoming_ranks[i - 1];
        }
        h->order[at] = slot;
        incoming_ranks[at] = (uint8_t)rank;
    }
}
static void stream_value(int32_t depth, char kind, const char *text)
{
    record_fields_t *fields = record_base;
    response_t      *meta = response_base;
    connection_t    *c = connection_base;
    const char      *key = stream_key(depth);
    if (!meta->record_depth && kind != '}' && kind != ']' && depth == meta->list_depth && meta->list_depth) {
        if (kind != '{') {
            meta->bad_records = true;
            return;
        }
        meta->record_depth = depth + 1;
        *fields = (record_fields_t){ 0 };
        return;
    }
    if (meta->record_depth) {
        if (depth == meta->record_depth - 1 && kind == '}') {
            torrent_t t = { 0 };
            bool      deluge = c->client == DELUGE;
            if (named(&t, fields) && dimensions(&t, fields) &&
                (deluge || (fields->types[7] == 's' && !fields->cut[7])) &&
                hash_id(deluge ? key : fields->detail[0], &t) && parse_record(&t, fields)) {
                if (c->expected && !c->pending && same_hash(t.id, c->target) && t.state != ERROR &&
                    t.state != UNKNOWN && t.paused == (c->expected == PAUSE)) {
                    meta->action_confirmed = true;
                }
                retain_record(&t);
            } else {
                meta->bad_records = true;
            }
            meta->record_depth = 0;
        } else if (depth == meta->record_depth && kind != '}' && kind != ']') {
            int32_t i = field_index(list_fields(), key);
            if (i >= 0) {
                if (fields->types[i]) {
                    meta->bad_records = true;
                }
                fields->types[i] = kind;
                fields->cut[i] = reader.cut;
                if (kind == 'n') {
                    if (reader.cut || !scaled_number(text, 0, &fields->numbers[i])) {
                        fields->types[i] = '?';
                    }
                } else if (kind == 's') {
                    field_string(fields, i, text);
                }
            }
        }
        return;
    }
    enum { TORRENTS, RESULT, ARGUMENTS, ID, RPC_ERROR, CODE, CONNECTED };
    static const char keys[] =
        "[\"torrents\",\"result\",\"arguments\",\"id\",\"error\",\"code\",\"connected\"]";
    int32_t k = field_index(keys, key), parent = field_index(keys, stream_key(1));
    if (meta->stream_operation == HOSTS && c->client == DELUGE) {
        if (depth == 2 && parent == RESULT && kind == '[') {
            meta->host_count++;
            meta->host_field = 0;
        } else if (depth == 3 && text && meta->host_count == 1 && !meta->host_field++) {
            if (kind == 's' && !reader.cut) {
                text_copy(fields->name, sizeof fields->name, text);
            }
        }
    }
    if ((c->client == QB && !depth && kind == '[') ||
        (c->client != QB && depth == 2 && k == TORRENTS &&
         parent == (c->client == DELUGE || c->modern ? RESULT : ARGUMENTS) &&
         kind == (c->client == DELUGE ? '{' : '['))) {
        meta->bad_records |= meta->envelope_shape;
        meta->envelope_shape = true;
        meta->list_depth = depth + 1;
    }
    if (depth + 1 == meta->list_depth && (kind == '}' || kind == ']')) {
        meta->list_depth = 0;
    }
    if (depth == 1) {
        if (k == RESULT) {
            if (meta->stream_operation == CONNECT && kind == '[') {
                meta->envelope_shape = true;
            }
            if (kind == '{') {
                meta->rpc_result = RESULT_OBJECT;
            } else if (text) {
                meta->rpc_result = kind == 's' && same_text(text, "success") ? RESULT_SUCCESS : kind;
            }
        }
        if (k == ID) {
            meta->rpc_id = kind == 'n';
        }
        if (k == RPC_ERROR && kind != '0' && kind != '}') {
            meta->rpc_failed = true;
        }
    }
    if (depth == 2) {
        if (parent == RPC_ERROR && k == CODE && kind == 'n') {
            scaled_number(text, 0, &meta->rpc_code);
        }
        if (parent == RESULT && k == CONNECTED) {
            meta->daemon_offline = kind == 'f';
        }
    }
}

static void start_stream(void)
{
    /* Reusing staging retires any validated snapshot whose commit still needs retrying.
     * Only accept_records(), after a valid LAST, can mark the new snapshot dirty. */
    snapshot.dirty = false;
    snapshot_staged = false;
    reader = (stream_t){ 0 };
    /* Records reset at their opening brace; only HOSTS needs an empty name. */
    scratch.record.name[0] = '\0';
    response = (response_t){ .stream_operation = LIST };
    coming_count = 0;
    events_staged = false;
}
static void parse_piece(const uint8_t *data, int32_t length)
{
    bool plain = connection.client == QB && response.stream_operation <= LOGIN;
    for (int32_t i = 0; i < length; i++) {
        if (plain) {
            /* Version/login bodies share the tokenizer's bounded scalar buffer. */
            reader.cut |= reader.length == 23;
            stream_character(data[i]);
        } else {
            stream_byte(data[i]);
        }
    }
}

static bool read_address(void)
{
    char *address = scratch_base->address;
    browser_suffix = 0;
    char value[256];
    current_pairing = 2166136261u;
    static const char *const keys[] = { "address", "login", "password" };
    for (int32_t i = 0; i < 3; i++) {
        int32_t n = read_store(keys[i], value, sizeof value - 1);
        value[n > 0 ? n : 0] = '\0';
        current_pairing = hash_bytes(current_pairing, value, n > 0 ? n : 0);
        current_pairing = hash_bytes(current_pairing, "\xff", 1);
        if (!i) {
            text_copy(address, sizeof scratch.address, value);
        }
    }
    int32_t start = app_text_starts(address, "http://") ? 7 : app_text_starts(address, "https://") ? 8 : 0;
    if (!start || !address[start]) {
        return false;
    }
    /* Strip the browser query/fragment once, sharing the resulting end with
     * suffix matching instead of repeating terminator checks and a length scan. */
    int32_t end = start;
    while (address[end] && address[end] != '?' && address[end] != '#') {
        end++;
    }
    address[end] = '\0';
    int32_t authority = start;
    while (address[authority] && address[authority] != '/') {
        authority++;
    }
    origin_length = authority;
    while (end > authority && address[end - 1] == '/') {
        address[--end] = '\0';
    }
    /* Recognize the standard browser UI suffixes; retain reverse-proxy prefixes. */
    static const char *const suffixes[] = { "/web/index.html", "/web", "/index.html" };
    for (int32_t i = 0; i < (int32_t)(sizeof suffixes / sizeof *suffixes); i++) {
        int32_t n = app_text_length(suffixes[i]);
        if (end >= authority + n && same_text(address + end - n, suffixes[i])) {
            browser_suffix = n;
            if (connection.route & 10) {
                address[end - (connection.route & 8 ? 11 : n)] = '\0';
            }
            break;
        }
    }
    root_path = end > authority + browser_suffix;
    if (connection.route & 4) {
        address[authority] = '\0';
    }
    return true;
}
__attribute__((noinline)) static int32_t request_tag(int32_t operation)
{
    return (int32_t)((current_pairing & 0x3ffff000u) + HOST_REQUEST_FIRST + connection.route * 128 +
                     connection.client * 8 + operation);
}
__attribute__((noinline)) static void add_header(app_text_t *out, const char *name, const char *value)
{
    text_parts(out, name, value, "\n");
}
static bool make_headers(char *out, int32_t size, const char *type)
{
    char         *address = scratch_base->address;
    connection_t *c = connection_base;
    app_text_t    text;
    text_start(&text, out, size);
    if (type) {
        add_header(&text, "Content-Type: ", type);
    }
    if (c->client == QB) {
        char end = address[origin_length];
        address[origin_length] = '\0';
        add_header(&text, "Origin: ", address);
        address[origin_length] = end;
    }
    if (c->client == TRANSMISSION) {
        char login[256], password[256], basic[256];
        app_setting("login", login, sizeof login);
        app_setting("password", password, sizeof password);
        if (!basic_auth(login, password, basic, sizeof basic)) {
            return false;
        }
        if (login[0] || password[0]) {
            add_header(&text, "Authorization: Basic ", basic);
        }
    }
    if (c->session[0]) {
        add_header(&text, c->client == TRANSMISSION ? "X-Transmission-Session-Id: " : "Cookie: ", c->session);
    }
    return true;
}
__attribute__((noinline)) static void request(int32_t operation, int32_t method, const char *suffix,
                                              const char *body, const char *type)
{
    connection_t *c = connection_base;
    if (restore_failed || !configured || before_deadline(c->retry_at) ||
        (operation == LIST && notices.header.count > LIMIT)) {
        return;
    }
    if (!read_address()) {
        return;
    }
    char url[512], headers[1024];
    text_join(url, sizeof url, scratch.address, suffix, "");
    if (!make_headers(headers, sizeof headers, type)) {
        if (operation == PROBE) {
            /* Neither RPC path can encode these credentials. This candidate
             * is still unconfirmed; the next client has its own encoding. */
            c->route |= 1;
            probe_next();
        } else {
            credentials_error();
        }
        return;
    }
    active_tag = request_tag(operation);
    asked_at = time_uptime_ms();
    if (http_send(active_tag, method, url, app_text_length(url), headers, app_text_length(headers), body,
                  app_text_length(body)) != HOST_OK) {
        place.fresh_until = 0;
        failed_request(operation);
    }
}
static void probe_next(void)
{
    connection_t *c = connection_base;
    c->session[0] = '\0';
    c->reauth = c->modern = 0;
    if (c->client == TRANSMISSION && !(c->route & 1)) {
        c->route |= 1;
    } else {
        c->client++;
        c->route &= 14;
    }
    if (c->client >= CLIENTS) {
        c->client = QB;
        if (c->route & 8) {
            c->route = 2;
        } else if (!c->route && browser_suffix) {
            c->route = browser_suffix == 15 ? 8 : 2;
        } else if (c->route < 4 && root_path) {
            c->route = 4;
        } else {
            c->client = -1;
            set_status(NOT_FOUND);
            return;
        }
    }
    /* A queued version request can outlive this instance. Persist its uncertainty
     * before sending it, so a reload cannot choose the legacy action vocabulary. */
    c->qb5 = c->client == QB ? 3 : 0;
    save_connection();
    client_request(PROBE);
}
__attribute__((noinline)) static void expire_action(void)
{
    /* The display deadline does not cancel a request or its authentication replay. */
    if (!action_waiting()) {
        connection.expected = 0;
    }
}
/* `is_due`: the refresh poll is due, and the list is asked whatever came of the request before.
 * Otherwise the user is looking (the screen was taken) and the list is asked only when the last
 * one was asked for longer ago than the pace. A request that failed, or whose answer was not a
 * success, clears that time: a failure never holds a request back. */
static int32_t refresh_seconds = 300;
static void    refresh(bool is_due)
{
    connection_t *c = connection_base;
    expire_action();
    if (!configured || restore_failed || notices.header.count > LIMIT) {
        return;
    }
    int64_t  now = time_uptime_ms();
    uint32_t boot = time_boot_id();
    if (receiving || (active_tag >= 0 && now - asked_at < 30000)) {
        return;
    }
    if (c->pending) {
        return;
    }
    if (!is_due && place.boot == boot && now < place.fresh_until && !storage_failed) {
        return;
    }
    c->boot = boot;
    place.boot = boot;
    place.fresh_until = now + (int64_t)refresh_seconds * 1000;
    c->reauth = 0; /* Bound renewal within this refresh, not across future refreshes. */
    if (c->client == DELUGE) {
        c->modern = 0;
    }
    int32_t operation = c->status == REFUSED ? LOGIN : LIST;
    if (c->client < 0) {
        c->route = 0;
        probe_next();
        return;
    }
    save_connection();
    client_request(operation);
}
static void capture_session(int32_t operation)
{
    connection_t *c = connection_base;
    /* The host captures up to 1024 bytes, including attributes we do not resend. */
    char value[1024];
    bool transmission = c->client == TRANSMISSION, append = c->client == QB;
    if (append && operation != LOGIN) {
        return;
    }
    const char *header = transmission ? "X-Transmission-Session-Id" : "Set-Cookie";
    for (int32_t i = 0; true; i++) {
        int32_t n = answer_header(header, app_text_length(header), i, value, sizeof value - 1);
        if (n < 0) {
            break;
        }
        value[n] = '\0';
        if (!transmission) {
            char *end = value;
            bool  equals = false, content = false;
            while (*end && *end != ';') {
                content |= equals;
                equals |= *end == '=';
                end++;
            }
            *end = '\0';
            n = (int32_t)(end - value);
            /* qBittorrent's login sets its configured session cookie. */
            bool selected = append || app_text_starts(value, "_session_id=");
            if (!selected || !content || value[0] == '=') {
                continue;
            }
        }
        if (n) {
            int32_t used = append ? app_text_length(c->session) : 0;
            if (used + (used ? 2 : 0) + n >= (int32_t)sizeof c->session) {
                continue;
            }
            if (used) {
                memcpy(c->session + used, "; ", 2);
                used += 2;
            }
            memcpy(c->session + used, value, (size_t)n + 1);
            if (!append) {
                break;
            }
        }
    }
}
static bool client_realm(void)
{
    char    value[64];
    int32_t length = answer_header("WWW-Authenticate", 16, 0, value, sizeof value - 1);
    if (length < 14 || value[length - 1] != '"') {
        return false;
    }
    value[length - 1] = '\0';
    /* Share the schema lookup instead of repeating the Basic prefix and
     * header reads for each supported Transmission-compatible client. */
    return app_text_starts(value, "Basic realm=\"") &&
           field_index("[\"Transmission\",\"Vuze - Vuze Web Remote\",\"BiglyBT - BiglyBT Web Remote\"]",
                       value + 13) >= 0;
}
static void complete(int32_t operation)
{
    response_t   *meta = response_base;
    connection_t *c = connection_base;
    int32_t       client = c->client, status = meta->status;
    bool          json = stream_finish(), rpc_error = meta->rpc_failed;
    int32_t       result = meta->rpc_result;
    if (status == 429 || before_deadline(c->retry_at)) {
        clear_action();
        return;
    }
    /* A path miss is not a credential refusal, even at a presumed login endpoint. */
    if (operation <= LOGIN && (status == 301 || status == 404 || status == 405)) {
        probe_next();
        return;
    }
    if (status == 401 && client == TRANSMISSION) {
        if (operation > LOGIN || client_realm()) {
            c->status = REFUSED;
            return;
        }
    }
    if (client == TRANSMISSION && status == 409 && c->session[0] && !c->reauth) {
        c->reauth = 1;
        /* Transmission challenges any /rpc suffix before routing it. Only a
         * successful session-get below proves that this candidate exists. */
        if (operation == PROBE) {
            client_request(PROBE);
        } else {
            continue_request();
        }
        return;
    }
    /* Version probes protected by an expired cookie use the same bounded
     * renewal as lists and actions. A second refusal waits for the next refresh. */
    if ((operation > LOGIN || (operation == PROBE && client == QB && c->qb5 == 2)) &&
        (status == 401 || status == 403 || (client == DELUGE && meta->rpc_code == 1))) {
        if (!c->reauth) {
            c->reauth = 1;
            c->session[0] = '\0';
            client_request(LOGIN);
        } else {
            c->status = UNREACHABLE;
        }
        return;
    }
    if (operation == PROBE) {
        bool        found = false;
        bool        authenticated = client == QB && c->qb5 == 2;
        const char *version = reader.text + (reader.text[0] == 'v');
        if (client == QB) {
            found = status == 403 || (!reader.cut && reader.length > 2 && version[0] >= '0' &&
                                      version[0] <= '9' && version[1] == '.');
            if (found) {
                c->qb5 = status == 403 ? 2 : version[0] >= '5' && version[0] <= '9';
            }
        } else if (client == TRANSMISSION) {
            if (status == 200 && json) {
                if (meta->rpc_code == -32601 && !c->modern) {
                    c->modern = 1;
                    client_request(PROBE);
                    return;
                }
                if (!rpc_error) {
                    found = result == RESULT_SUCCESS || (meta->rpc_id && result == RESULT_OBJECT);
                    c->modern = result == RESULT_OBJECT;
                }
            }
        } else {
            found = json && meta->rpc_id && (result != RESULT_ABSENT || rpc_error);
        }
        if (!found) {
            probe_next();
            return;
        }
        connection_ready();
        if (authenticated) {
            continue_request();
        } else {
            client_request(LOGIN);
        }
        return;
    }
    if (operation == LOGIN) {
        bool good = status >= 200 && status < 300;
        bool denied;
        if (client == QB) {
            denied = status == 401 || status == 403 || same_text(reader.text, "Fails.");
            good = good && !denied && (c->session[0] || (status == 200 && same_text(reader.text, "Ok.")));
        } else {
            denied = json && result == RESULT_FALSE;
            good = good && json && result == RESULT_TRUE;
        }
        if (!good) {
            c->status = denied ? REFUSED : UNREACHABLE;
            c->session[0] = '\0';
            return;
        }
        if (client == QB && c->qb5 == 2) {
            client_request(PROBE);
        } else if (client == DELUGE && !c->pending) {
            rpc_call(CONNECTED, "[]");
        } else {
            continue_request();
        }
        return;
    }
    if (client == TRANSMISSION && json && rpc_error && !c->modern) {
        c->modern = 1;
        c->reauth = 0;
        continue_request();
        return;
    }
    if (status < 200 || status >= 300) {
        c->status = UNREACHABLE;
        if (status == 404) {
            c->client = -1;
            c->session[0] = '\0';
        }
        return;
    }
    if (operation == PAUSE || operation == RESUME) {
        c->pending = 0;
        if (client != QB && (!json || rpc_error || (client == TRANSMISSION && result > RESULT_SUCCESS))) {
            c->status = UNREACHABLE;
        } else {
            connection_ready();
            client_request(LIST);
        }
        return;
    }
    if (client == DELUGE && json && meta->daemon_offline) {
        if (!c->modern) {
            c->modern = 1;
            rpc_call(HOSTS, "[]");
        } else {
            c->status = DAEMON_OFFLINE;
        }
        return;
    }
    if (operation >= HOSTS) {
        if (json && !rpc_error && meta->rpc_id) {
            if (operation == CONNECTED && result == RESULT_FALSE) {
                c->modern = 1;
                rpc_call(HOSTS, "[]");
                return;
            }
            if (operation == HOSTS && meta->host_count == 1 && scratch.record.name[0]) {
                char args[68];
                text_join(args, sizeof args, "[\"", scratch.record.name, "\"]");
                rpc_call(CONNECT, args);
                return;
            }
            if ((operation == CONNECT && meta->envelope_shape) ||
                (operation == CONNECTED && result == RESULT_TRUE)) {
                continue_request();
                return;
            }
        }
        c->status = DAEMON_OFFLINE;
        return;
    }
    if (json && meta->envelope_shape && !meta->bad_records && !meta->record_depth && !rpc_error &&
        (client != TRANSMISSION || result <= RESULT_SUCCESS)) {
        if (accept_records()) {
            if (meta->action_confirmed) {
                c->expected = 0;
            }
            connection_ready();
            if (client == DELUGE) {
                c->modern = 0;
            }
        }
    } else {
        c->status = UNREACHABLE;
        c->client = -1; /* A mismatched schema re-enters detection on the next refresh. */
        c->session[0] = '\0';
    }
}
void app_on_data(int32_t tag, const uint8_t *data, int32_t length, int32_t flags, int32_t status)
{
    response_t   *meta = response_base;
    connection_t *c = connection_base;
    if (tag == REFRESH_POLL) {
        /* The refresh poll is due: the notices' turn, then the list. */
        request_notices();
        refresh(true);
        return;
    }
    if (c->client < 0) {
        return;
    }
    int32_t operation = tag - request_tag(0);
    if (operation < PROBE || operation > CONNECTED) {
        return;
    }
    if (flags & HOST_DATA_FAILED) {
        place.fresh_until = 0; /* the next visit asks again */
        failed_request(operation);
        screen_redraw(HOST_REDRAW_NORMAL);
        return;
    }
    if (flags & HOST_DATA_FIRST) {
        storage_failed = restore_failed;
        receiving = true;
        start_stream();
        meta->status = status;
        meta->stream_operation = operation;
        /* Only a cookie from this login can establish its success. */
        if (operation == LOGIN && c->client == QB) {
            c->session[0] = '\0';
        }
        capture_session(operation);
        host_answer_info_t info = { 0 };
        answer_info(&info, sizeof info);
        int32_t delay = info.retry_after > 0 ? info.retry_after : status == 429 ? 60 : 0;
        if (delay) {
            c->boot = time_boot_id();
            c->retry_at = time_uptime_ms() + (int64_t)delay * 1000;
            save_connection();
        }
    }
    if (!receiving) {
        return;
    }
    parse_piece(data, length);
    if (flags & HOST_DATA_LAST) {
        stop_stream();
        if (meta->status < 200 || meta->status >= 300) {
            place.fresh_until = 0; /* not a success: the next visit asks again */
        }
        complete(operation);
        set_status(c->status);
        action_schedule();
        /* Notices need prompt delivery even between normal data refreshes. */
        screen_redraw(notices.header.count || operation >= PAUSE || c->expected || meta->action_confirmed
                          ? HOST_REDRAW_SOON
                          : HOST_REDRAW_NORMAL);
    }
}

/* The list is asked by the refresh poll: Perinkpheral OS asks it at its pace, at once after saved
 * settings, and after a failure. Taking the screen shows what is kept and asks nothing. An update
 * asks a list at once to reconcile a dropped action. */
static void schedule_refresh(bool ask)
{
    char value[8];
    app_setting("every", value, sizeof value);
    refresh_seconds = same_text(value, "1 min") ? 60 : same_text(value, "15 min") ? 900 : 300;
    action_schedule();
    if (ask) {
        refresh(false);
    }
}
/* Loading and a pairing reset share recovery and quota reclamation. Uncommitted
 * notice staging is never needed after either boundary. */
static void load_journals(void)
{
    count = coming_count = 0;
    if (disk_read(&snapshot, sizeof(torrent_t))) {
        count = snapshot.header.count;
    }
    make_order();
    disk_read(&notices, sizeof(event_t));
    if (snapshot.slot < 0) {
        /* A replaced record layout must not reuse an old notice receipt's generation. */
        snapshot.header.sequence = notices.header.progress.baseline;
    }
    restore_failed |= !disk_write(&staged, 0, NULL, 0);
    storage_failed = restore_failed;
}
void app_on_load(void)
{
    connection_t *c = connection_base;
    storage_failed = restore_failed = focused = false;
    stop_stream();
    asked_at = -1;
    place = (place_t){ 0 };
    configured = read_address();
    int32_t n = read_store("connection", &connection, sizeof connection);
    if (n != sizeof connection || c->version != VERSION || c->pairing != current_pairing || c->client < -1 ||
        c->client >= CLIENTS) {
        reset_connection();
    }
    if (c->boot != time_boot_id()) {
        c->retry_at = 0;
        clear_action();
    }
    load_journals();
}
void app_on_focus(void)
{
    /* Reuse the navigation base for restoration and bounds checks. */
    place_t *p = place_base, restored;
    if (app_session_load(&restored, sizeof restored)) {
        *p = restored;
    }
    if (p->selected < 0 || p->selected >= count) {
        p->selected = 0;
    }
    if (p->first < 0 || p->first > p->selected) {
        p->first = 0;
    }
    focused = true;
    if (p->card) {
        torrent_t t;
        card_record(&t);
    }
    schedule_refresh(false);
}
void app_on_blur(void)
{
    if (!app_session_save(&place, sizeof place)) {
        log_write(HOST_LOG_WARN, "Downloads session save failed", 29);
    }
    focused = false;
}
void app_on_terminate(void)
{
    /* The host drops an interrupted manual response. Reconcile at the next
     * scheduled list instead of replaying an action with an unknown outcome. */
    interrupt_action();
    save_connection();
    if (notices.dirty) {
        save_events();
    }
    if (snapshot.dirty) {
        save_snapshot();
    }
}
void app_on_settings(void)
{
    uint32_t previous = current_pairing;
    configured = read_address();
    interrupt_action();
    stop_stream();
    place.fresh_until = 0;
    if (previous != current_pairing) {
        reset_connection();
        place = (place_t){ 0 };
        load_journals();
        save_connection();
    }
    schedule_refresh(false);
    screen_redraw(HOST_REDRAW_NORMAL);
}
void app_on_timer(int32_t id)
{
    connection_t *c = connection_base;
    if (id == 1) {
        expire_action();
        if (action_waiting() && time_uptime_ms() >= c->action_at + 2000 + c->checks * 4000) {
            c->checks = time_uptime_ms() < c->action_at + 6000 ? 1 : 2;
            if (active_tag < 0 && !c->pending && c->client >= 0) {
                client_request(LIST);
            }
        }
        save_connection();
        action_schedule();
        screen_redraw(HOST_REDRAW_SOON);
    }
}
void app_on_updated(void)
{
    /* The replaced package's requests were dropped, even before FIRST. Keep
     * its snapshot, retire the action durably, and reconcile with a fresh list. */
    clear_action();
    place.fresh_until = 0;
    save_connection();
    schedule_refresh(true);
}
static bool can_resume(const torrent_t *t)
{
    return t->state == ERROR || t->paused;
}
/* Drawing and input share notice precedence. Negative titles select host reasons. */
__attribute__((noinline)) static int32_t screen_problem(void)
{
    if (storage_failed || restore_failed) {
        return STR_STORAGE_ERROR;
    }
    if (!configured) {
        return -1;
    }
    if (!notices.header.count && (!count || connection.status != READY)) {
        static const uint8_t statuses[] = { STR_EMPTY,     STR_UNREACHABLE, STR_LOGIN_REFUSED,
                                            STR_NOT_FOUND, STR_UNREACHABLE, STR_CREDENTIALS_LONG };
        return snapshot.slot < 0 && connection.status == READY ? -2 : statuses[connection.status];
    }
    return 0;
}
void app_on_back(void)
{
    int32_t problem = screen_problem();
    if (!problem && notices.header.count) {
        save_events();
    } else if (!problem && place.card) {
        place.card = 0;
    } else {
        screen_leave();
        return;
    }
    screen_redraw(HOST_REDRAW_SOON);
}
void app_on_button(int32_t event)
{
    place_t *p = place_base;
    int32_t  problem = screen_problem();
    if (problem) {
        if (problem == STR_EMPTY && event == BTN_OK_PRESSED) {
            refresh(true);
        }
        return;
    }
    if (notices.header.count) {
        if (event == BTN_OK_PRESSED) {
            app_on_back();
        }
        return;
    }
    if (event == BTN_OK_PRESSED) {
        if (!p->card) {
            open_card();
        } else if (active_tag < 0 && !connection.pending && !action_waiting() && connection.client >= 0) {
            torrent_t t;
            if (card_record(&t)) {
                torrent_action(t.id, can_resume(&t));
            }
        }
    } else if (count && (event == BTN_UP_PRESSED || event == BTN_DOWN_PRESSED ||
                         event == BTN_UP_LONG_PRESSED || event == BTN_DOWN_LONG_PRESSED)) {
        int32_t step = event == BTN_UP_PRESSED || event == BTN_UP_LONG_PRESSED ? -1 : 1;
        if (!p->card && (event == BTN_UP_LONG_PRESSED || event == BTN_DOWN_LONG_PRESSED)) {
            step *= ROWS;
        }
        p->selected += step;
        if (p->selected < 0) {
            p->selected = 0;
        }
        if (p->selected >= count) {
            p->selected = count - 1;
        }
        make_order();
        if (p->card) {
            open_card();
        }
    }
    screen_redraw(HOST_REDRAW_SOON);
}

/* Keep the list and card's percentage formatting in one compiled function. */
__attribute__((noinline)) static void percent_text(const torrent_t *t, char out[8])
{
    quantity_text(t->percent / 100, 0, out, 8, "%");
}
__attribute__((noinline)) static void left_form(const torrent_t *t, char out[48], int32_t form)
{
    static const uint8_t states[] = { STR_DOWNLOADING, STR_QUEUED, STR_STALLED, STR_PAUSED, STR_CHECKING,
                                      STR_ERROR,       STR_PAUSED, STR_SEEDING, STR_UNKNOWN };
    if (t->paused || t->state != DOWNLOADING || t->eta < 0) {
        text_copy(out, 48, word(t->paused ? STR_PAUSED : states[t->state]));
        return;
    }
    int32_t minutes = (t->eta + 59) / 60;
    if (minutes < 1) {
        minutes = 1;
    }
    int32_t     hours = minutes / 60;
    const char *prefix = word(STR_LEFT_PREFIX);
    app_text_t  text;
    text_start(&text, out, 48);
    if (!form) {
        app_text_add(&text, prefix);
    }
    if (hours || form == 2) {
        positive_number(&text, hours);
        app_text_add(&text, word(STR_HOUR));
    }
    if (form == 2) {
        *--text.next = '\0'; /* The shared hours separator ends with a space. */
    } else {
        positive_number(&text, minutes % 60);
        app_text_add(&text, word(STR_MIN_LEFT));
        if (form && !*prefix) {
            text.next[-5] = '\0'; /* English's trailing " left"; Russian uses the prefix. */
        }
    }
}
static void left_text(const torrent_t *t, char out[48])
{
    left_form(t, out, 0);
}
/* Keep the card's size intact. Measure each ETA form before trying the next:
 * full wording, time alone, then hours alone. List captions use left_text(). */
static int32_t card_left(const torrent_t *t, char out[48], int32_t room)
{
    for (int32_t form = 0; form < 3; form++) {
        left_form(t, out, form);
        int32_t width = app_text_width(HOST_FONT_TEXT, out);
        if (width <= room) {
            return width;
        }
    }
    *out = '\0';
    return 0;
}
static int32_t top_of(int32_t font, int32_t baseline)
{
    return baseline - gfx_font_ascent(font);
}
/* Names are at most 63 bytes; fit the dots too, before handing text to the kit. */
__attribute__((noinline)) static void fit_name(char name[64], int32_t width)
{
    char    fitted[67];
    int32_t n = gfx_fit_text(HOST_FONT_TEXT, name, app_text_length(name), width, fitted, sizeof fitted - 1);
    fitted[n > 0 ? n : 0] = '\0';
    if (n >= 3 && !same_text(name, fitted) && same_text(fitted + n - 3, "...")) {
        ellipsis(fitted, n - 3);
    }
    string_value(name, 64, fitted, false);
}
static void draw_list(void)
{
    place_t *p = place_base;
    int32_t  top = MARGIN + 2, pitch = (gfx_height() - top) / ROWS;
    int32_t  right = gfx_width() - (count > ROWS ? 12 : 0);
    for (int32_t row = p->first; row < p->first + ROWS && row < count; row++) {
        torrent_t t;
        if (!get_record(row, &t)) {
            return;
        }
        int32_t row_top = top + (row - p->first) * pitch;
        int32_t baseline = row_top + 7 + gfx_font_cap_height(HOST_FONT_TEXT);
        int32_t caption = baseline + 7 + gfx_font_cap_height(HOST_FONT_SMALL);
        if (row == p->selected) {
            gfx_draw_rect(8, row_top, right - 16, caption + 7 - row_top, HOST_RECT_FILLED);
            gfx_set_color(HOST_PAPER);
        }
        char percent[8], left[48];
        percent_text(&t, percent);
        left_text(&t, left);
        int32_t value_right = right - MARGIN,
                value_width = app_text_width(HOST_FONT_TEXT | HOST_FONT_TABULAR, percent);
        /* Equal title/value cap heights put the value halfway between the
         * title's cap top and the caption's baseline in either row colour. */
        app_draw_text(value_right - value_width, top_of(HOST_FONT_TEXT, (baseline + caption) / 2),
                      HOST_FONT_TEXT | HOST_FONT_TABULAR, percent);
        fit_name(t.name, value_right - value_width - 14 - MARGIN);
        app_draw_text(MARGIN, top_of(HOST_FONT_TEXT, baseline), HOST_FONT_TEXT, t.name);
        app_draw_text(MARGIN, top_of(HOST_FONT_SMALL, caption), HOST_FONT_SMALL, left);
        gfx_set_color(HOST_INK);
    }
    if (count > ROWS) {
        int32_t track_top = top + 4, track = ROWS * pitch - 12, thumb = track * ROWS / count;
        int32_t thumb_top = (track - thumb) * p->first / (count - ROWS), left = gfx_width() - 9;
        gfx_draw_rect(left + 2, track_top, 1, track, HOST_RECT_FILLED);
        gfx_draw_rect(left, track_top + thumb_top, 5, thumb, HOST_RECT_FILLED);
    }
}
__attribute__((noinline)) static const char *rate_parts(uint32_t rate, char out[24])
{
    return word(STR_RATE_UNIT_0 + quantity_text(rate, 2, out, 24, ""));
}
__attribute__((noinline)) static int32_t draw_value(int32_t left, int32_t top, const char *value,
                                                    const char *unit)
{
    return ui_draw_value(left, top, HOST_FONT_TEXT, value, app_text_length(value), unit,
                         app_text_length(unit));
}
__attribute__((noinline)) static int32_t speed_width(const char *value, const char *unit)
{
    return 32 + ui_value_width(HOST_FONT_TEXT, value, app_text_length(value), unit, app_text_length(unit));
}
__attribute__((noinline)) static void speed_line(int32_t left, int32_t top, int32_t icon, const char *value,
                                                 const char *unit)
{
    int32_t middle = top + gfx_font_ascent(HOST_FONT_TEXT) - gfx_font_cap_height(HOST_FONT_TEXT) / 2;
    gfx_draw_icon(left, middle - 11, icon, 2);
    draw_value(left + 32, top, value, unit);
}
__attribute__((noinline)) static int32_t card_info(int32_t top, const torrent_t *t)
{
    int32_t width = gfx_width();
    int32_t lines = ui_draw_text_lines(MARGIN, top, HOST_UI_TEXT, t->name, app_text_length(t->name),
                                       width - 2 * MARGIN, 2);
    int32_t y = top + lines * ui_text_height(HOST_UI_TEXT) + 16;
    int32_t font = HOST_FONT_DISPLAY | HOST_FONT_TABULAR, cap = gfx_font_cap_height(font);
    char    percent[8], down[24], up[24], size[48], left[48];
    percent_text(t, percent);
    const char *down_unit = rate_parts(t->down, down), *up_unit = rate_parts(t->up, up);
    app_draw_text(MARGIN, y - (gfx_font_ascent(font) - cap), font, percent);
    int32_t w = speed_width(down, down_unit), up_width = speed_width(up, up_unit);
    if (w < up_width) {
        w = up_width;
    }
    int32_t line = gfx_font_height(HOST_FONT_TEXT) + 8;
    int32_t speeds_top = y + (cap - (line + gfx_font_cap_height(HOST_FONT_TEXT))) / 2 -
                         (gfx_font_ascent(HOST_FONT_TEXT) - gfx_font_cap_height(HOST_FONT_TEXT));
    speed_line(width - MARGIN - w, speeds_top, HOST_ICON_DOWN, down, down_unit);
    speed_line(width - MARGIN - w, speeds_top + line, HOST_ICON_UP, up, up_unit);
    y += cap + 16;
    gfx_draw_rect(MARGIN, y, width - 2 * MARGIN, 14, HOST_RECT_OUTLINE);
    int32_t fill = (width - 2 * MARGIN - 4) * t->percent / 10000;
    if (fill) {
        gfx_draw_rect(MARGIN + 2, y + 2, fill, 10, HOST_RECT_FILLED);
    }
    y += 26;
    const char *unit = size_parts(t->size, size, sizeof size);
    int32_t     size_width = draw_value(MARGIN, y, size, unit);
    int32_t     left_width = card_left(t, left, width - 2 * MARGIN - 16 - size_width);
    app_draw_text(width - MARGIN - left_width, y, HOST_FONT_TEXT, left);
    return y + gfx_font_height(HOST_FONT_TEXT);
}
/* Status screens and queued events share the same notice construction. */
__attribute__((noinline)) static void draw_notice(int32_t title, const event_t *event)
{
    host_notice_t notice = { .icon = title == STR_EMPTY        ? HOST_ICON_INFO
                                     : title == STR_DOWNLOADED ? HOST_ICON_CHECK
                                                               : HOST_ICON_WARNING };
    text_copy(notice.first, sizeof notice.first, word(title));
    if (event) {
        text_copy(notice.second, sizeof notice.second, event->name);
        fit_name(notice.second, gfx_width() - 175);
        /* Journals keep the short English fallback; translate it only for display. */
        const char *detail = event->detail;
        if (title == STR_ERROR) {
            if (same_text(detail, "Client error")) {
                detail = word(STR_CLIENT_ERROR);
            } else if (same_text(detail, "Missing files")) {
                detail = word(STR_MISSING_FILES);
            }
        }
        text_copy(notice.detail, sizeof notice.detail, detail);
        text_copy(notice.ok, sizeof notice.ok, word(STR_CLOSE));
    } else if (title == STR_NOT_FOUND) {
        text_copy(notice.second, sizeof notice.second, word(STR_AT_ADDRESS));
    }
    ui_draw_notice(&notice);
}
void app_on_draw(void)
{
    int32_t problem = screen_problem();
    if (problem) {
        if (problem < 0) {
            ui_draw_reason(problem == -1 ? HOST_FAILED_NOT_READY : 0);
        } else {
            draw_notice(problem, NULL);
        }
        return;
    }
    if (notices.header.count) {
        event_t current;
        if (!get_event(0, &current)) {
            draw_notice(STR_STORAGE_ERROR, NULL);
            return;
        }
        draw_notice(current.kind, &current);
        return;
    }
    if (!place.card) {
        draw_list();
        return;
    }
    torrent_t t;
    if (!card_record(&t)) {
        draw_list();
        return;
    }
    int32_t height = card_info(-1000, &t) + 1000;
    card_info((gfx_height() - HOST_UI_ACTIONS_HEIGHT - height) / 2, &t);
    app_draw_actions(word(can_resume(&t) ? STR_RESUME : STR_PAUSE), "");
}
