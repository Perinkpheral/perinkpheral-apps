/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    setup(QB, false);
    start_stream();
    for (int i = 0; i < 25; i++) {
        torrent_t t = { .state = SEEDING };
        set_hash(t.id, i);
        retain_record(&t);
    }
    for (int i = 0; i < 15; i++) {
        torrent_t t = { .state = DOWNLOADING };
        set_hash(t.id, (100 + i));
        retain_record(&t);
    }
    torrent_t error = { .state = ERROR };
    set_hash(error.id, 200);
    retain_record(&error);
    torrent_t queued = { .state = QUEUED };
    set_hash(queued.id, 201);
    retain_record(&queued);
    assert(coming_count == 20);
    for (int i = 0; i < 15; i++) {
        assert(hash_tail(incoming_record(i).id) == 100 + i);
    }
    assert(hash_tail(incoming_record(15).id) == 201 && hash_tail(incoming_record(16).id) == 200);
    assert(hash_tail(incoming_record(17).id) == 0 && hash_tail(incoming_record(18).id) == 1 &&
           hash_tail(incoming_record(19).id) == 2);
    assert(accept_records());
    place.selected = 18;
    start_stream();
    for (int i = 0; i < 20; i++) {
        torrent_t t = record(i);
        retain_record(&t);
    }
    assert(accept_records());
    assert(place.selected == 18);
    app_on_load();
    assert(count == 20 && hash_tail(record(19).id) == 2);
    return 0;
}
