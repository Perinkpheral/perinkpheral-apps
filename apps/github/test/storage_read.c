/* SPDX-License-Identifier: MIT */
#define file_read read_cache
#include "helpers.h"
#undef file_read

extern int32_t file_read(const char *name, int32_t name_length, int32_t offset, void *bytes,
                         int32_t capacity);
static bool    fail_next_read;
static int32_t failed_reads;

int32_t read_cache(const char *name, int32_t name_length, int32_t offset, void *bytes, int32_t capacity)
{
    if (fail_next_read) {
        fail_next_read = false;
        failed_reads++;
        return HOST_ERR_FAILED;
    }
    return file_read(name, name_length, offset, bytes, capacity);
}

static void recovered(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/calendar.json"));
    uint64_t frame = standin_draw();
    cache_t  stored_cache = cache;
    standin_leave();
    standin_restart();
    int32_t writes = standin()->file_writes + standin()->store_writes;
    fail_next_read = true;
    standin_load();
    assert(!fail_next_read && !readable && storage_failed);
    standin_draw();
    assert(strstr(standin()->draw_text, "Storage error."));
    assert(standin()->sends == 1);
    assert(standin()->file_writes + standin()->store_writes == writes);

    /* No unload: the next refresh restores the calendar and asks. */
    int32_t redraws = standin()->redraws;
    standin_refresh(REFRESH_POLL);
    assert(readable && !storage_failed);
    assert(standin()->redraws > redraws);
    assert(same_bytes(&cache, &stored_cache, sizeof cache));
    assert(standin_draw() == frame);
    assert(standin()->sends == 2);
    assert(standin()->file_writes + standin()->store_writes == writes);
    answer(200, fixture("../../../tests/fixtures/github/calendar.json"));
    assert(standin_draw() == frame);
}

int main(void)
{
    handlers();
    recovered();
    assert(failed_reads == 1);
    puts("A transient cache read recovers in the same instance and the refresh asks: ok");
    return 0;
}
