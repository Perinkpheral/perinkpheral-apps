/* SPDX-License-Identifier: MIT */
#include "host_api.h"
#include <stdbool.h>
static bool    fail_header;
static int32_t partial_write(const char *, int32_t, int32_t, const void *, int32_t);
#define file_write partial_write
#include "support.h"
#undef file_write

static int32_t partial_write(const char *name, int32_t n, int32_t offset, const void *bytes, int32_t length)
{
    if (fail_header && offset == 0 && length > 4) {
        fail_header = false;
        assert(file_write(name, n, offset, bytes, 4) == HOST_OK);
        return HOST_ERR_FAILED;
    }
    return file_write(name, n, offset, bytes, length);
}
int main(void)
{
    setup(QB, false);
    event_t       a = { .id = 1, .kind = STR_ERROR, .name = "A", .detail = "Disk full" };
    event_t       b = { .id = 2, .kind = STR_ERROR, .name = "B", .detail = "Disk full" };
    disk_header_t h;
    assert(disk_begin(&notices, &h));
    assert(disk_append(&notices, &h, &a, sizeof a));
    assert(disk_commit(&notices, &h));
    assert(copy_events(&h, 0));
    assert(disk_append(&notices, &h, &b, sizeof b));
    fail_header = true;
    assert(!disk_commit(&notices, &h));
    app_on_load();
    assert(notices.header.count == 1);
    event_t event;
    assert(get_event(0, &event) && !strcmp(event.name, "A"));
    assert(!strcmp(event.detail, "Disk full"));
    assert(copy_events(&h, 0));
    assert(disk_append(&notices, &h, &b, sizeof b));
    assert(disk_commit(&notices, &h));
    app_on_load();
    assert(notices.header.count == 2);
    assert(get_event(1, &event) && !strcmp(event.name, "B"));
    return 0;
}
