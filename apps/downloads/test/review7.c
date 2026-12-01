/* SPDX-License-Identifier: MIT */
#include "host_api.h"
#include <stdbool.h>
static bool    fail_snapshot_header;
static int32_t snapshot_write(const char *, int32_t, int32_t, const void *, int32_t);
#define file_write snapshot_write
#include "support.h"
#undef file_write

static int32_t snapshot_write(const char *name, int32_t n, int32_t offset, const void *bytes, int32_t length)
{
    if (fail_snapshot_header && !strcmp(name, "downloads-b") && offset == 0 && length == 44) {
        disk_header_t header;
        memcpy(&header, bytes, 44);
        if (header.count == 6) {
            fail_snapshot_header = false;
            return HOST_ERR_FAILED;
        }
    }
    return file_write(name, n, offset, bytes, length);
}
static void failed_commit(void)
{
    setup(QB, false);
    fixture("qbittorrent", 7);
    assert(count == 6 && snapshot.slot == 0 && snapshot.header.sequence == 1);
    fail_snapshot_header = true;
    fixture("qbittorrent-paused", 7);
    assert(!fail_snapshot_header && storage_failed && snapshot.dirty);
    assert(count == 6 && snapshot.slot == 0 && notices.header.count == 0);
}
static void first_torrent(int piece)
{
    char  body[8192];
    FILE *file = fopen("../../../tests/fixtures/downloads/qbittorrent-changed.json", "rb");
    assert(file);
    size_t n = fread(body, 1, sizeof body - 1, file);
    assert(!ferror(file) && n < sizeof body - 1);
    fclose(file);
    body[n] = '\0';
    const char *end = strchr(body, '}');
    assert(end);
    int length = (int)(end + 1 - body);
    for (int at = 0; at < length; at += piece) {
        int size = length - at < piece ? length - at : piece;
        app_on_data(request_tag(LIST), (const uint8_t *)body + at, size, at ? 0 : HOST_DATA_FIRST, 200);
    }
    assert(receiving && coming_count == 1 && events_staged);
    assert(incoming_record(0).percent == 10000 && notices.header.count == 0);
}
static void interrupted(int ending, int piece)
{
    failed_commit();
    first_torrent(piece);
    if (ending == 0) {
        app_on_data(request_tag(LIST), NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_ANSWER);
    } else if (ending == 1) {
        app_on_data(request_tag(LIST), (const uint8_t *)",null]", 6, HOST_DATA_LAST, 200);
    } else if (ending == 2) {
        app_on_settings();
        due(); /* Perinkpheral OS asks the refresh poll */
    }
    app_on_terminate();
    app_on_load();
    assert(count == 6 && snapshot.header.sequence == 1 && notices.header.count == 0);
    assert(record(0).percent == 6700 && !record(0).complete);
    assert(!strcmp(record(0).id, "0000000000000000000000000000000000000001"));
    assert(!record(1).paused);
    connection.client = QB;
    fixture("qbittorrent-changed", piece);
    assert(count == 6 && notices.header.count == 2);
    event_t event;
    assert(get_event(0, &event) && event.kind == STR_DOWNLOADED);
    assert(!strcmp(event.name, "Ubuntu Desktop 24.04.1 LTS amd64"));
    assert(!strcmp(event.detail, "6.0 GB"));
    assert(get_event(1, &event) && event.kind == STR_ERROR);
    assert(!strcmp(event.name, "Blender Open Movies Collection 4K, director's cuts"));
    assert(!strcmp(event.detail, "Client error"));
    app_on_load();
    fixture("qbittorrent-changed", piece);
    assert(count == 6 && notices.header.count == 2);
}
int main(void)
{
    /* A validated LAST may still retry on unload before its staging is reused. */
    failed_commit();
    app_on_terminate();
    app_on_load();
    assert(count == 6 && snapshot.header.sequence == 2 && notices.header.count == 0);
    assert(record(0).percent == 6700 && record(1).paused);
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        for (int ending = 0; ending < 4; ending++) {
            interrupted(ending, piece);
        }
    }
    return 0;
}
