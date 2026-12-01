/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    setup(DELUGE, false);
    fixture("deluge", 1);
    assert(count == 6 && connection.status == READY);
    torrent_t t = record(0);
    assert(hash_tail(t.id) == 1 && t.percent == 6700 && t.size == 6000000000ULL);
    assert(t.down == 4200000 && t.up == 200000 && t.eta == 240);
    assert(t.state == DOWNLOADING && !t.paused);
    assert(record(2).state == STALLED);
    assert(record(3).state == QUEUED);
    t = record(4);
    assert(t.state == ERROR && !strcmp(t.error, "Permission denied"));
    assert(record(5).state == SEEDING);
    fixture("deluge-paused", 7);
    assert(record(1).paused && hash_tail(record(1).id) == 2);
    fixture("deluge-resumed", 1000);
    assert(!record(1).paused && hash_tail(record(1).id) == 2);
    return 0;
}
