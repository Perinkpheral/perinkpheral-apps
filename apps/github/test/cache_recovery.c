/* SPDX-License-Identifier: MIT */
#include "helpers.h"

static void invalid_cache(int32_t size, bool fail_removal, bool fail_read)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/calendar.json"));
    uint64_t frame = standin_draw();
    standin_leave();
    uint8_t bytes[sizeof cache + 1];
    memcpy(bytes, &cache, sizeof cache);
    bytes[sizeof cache] = 42;
    if (size == sizeof cache) {
        bytes[0] ^= 1; /* A confirmed incompatible cache also needs replacement. */
    }
    standin_file_put(CACHE_FILE, bytes, size);
    standin_restart();
    standin_pass(DEFAULT_REFRESH * 1000LL);
    int32_t writes = standin()->file_writes;
    if (fail_read) {
        standin()->refuse_restore_reads = HOST_ERR_FAILED;
        standin()->failed_read_bytes = sizeof cache / 2;
        standin_load();
        assert(!readable && storage_failed);
        assert(standin()->file_writes == writes);
        standin()->refuse_restore_reads = HOST_OK;
        assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) == size);
    } else {
        standin()->refuse_writes = fail_removal ? HOST_ERR_FAILED : HOST_OK;
        standin_load();
        if (fail_removal) {
            assert(!readable && storage_failed);
            assert(standin()->file_writes == writes);
            assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) == size);
            focus();
            assert(standin()->sends == 1); /* Refused removal must block overwriting and asking. */
        }
        standin()->refuse_writes = HOST_OK;
    }
    standin_focus();
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 2);
    answer(200, fixture("../../../tests/fixtures/github/calendar.json"));
    assert(file_size(CACHE_FILE, sizeof CACHE_FILE - 1) == sizeof cache);
    assert(standin_draw() == frame);
    standin_leave();
    standin_restart();
    standin_load();
    standin_focus();
    assert(standin_draw() == frame && standin()->sends == 2);
    assert(readable && !storage_failed);
}

int main(void)
{
    handlers();
    invalid_cache(sizeof cache + 1, false, false); /* 3389-byte file used to stay oversized forever. */
    invalid_cache(sizeof cache - 1, false, false);
    invalid_cache(0, false, false);
    invalid_cache(sizeof cache, false, false);
    invalid_cache(sizeof cache + 1, true, false);
    invalid_cache(sizeof cache + 1, false, true);
    puts("Invalid cache removal, refused-removal retry and read-failure preservation: ok");
    return 0;
}
