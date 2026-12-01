/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    const int pieces[] = { 1, 7, 1000 };
    for (int i = 0; i < 3; i++) {
        setup(QB, false);
        fixture("qbittorrent", pieces[i]);
        assert(count == 6 && connection.status == READY);
        torrent_t t = record(0);
        assert(t.percent == 6700 && t.size == 6000000000ULL);
        assert(t.down == 4200000 && t.up == 200000 && t.eta == 240);
        assert(t.state == DOWNLOADING && !t.paused && hash_tail(t.id) == 1);
        t = record(2);
        assert(t.state == STALLED && t.eta == -1);
        assert(record(3).state == QUEUED);
        assert(record(4).state == ERROR && hash_tail(record(4).id) == 6);
        assert(record(5).state == SEEDING && record(5).percent == 10000);
        fixture("qbittorrent-paused", pieces[i]);
        assert(record(1).paused && hash_tail(record(1).id) == 2);
        fixture("qbittorrent-resumed", pieces[i]);
        assert(!record(1).paused && hash_tail(record(1).id) == 2);
        app_on_load();
        assert(count == 6 && hash_tail(record(1).id) == 2);
    }
    return 0;
}
