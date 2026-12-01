/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    for (int modern = 0; modern < 2; modern++) {
        for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
            setup(TRANSMISSION, modern);
            fixture(modern ? "transmission-modern" : "transmission", piece);
            assert(count == 6 && connection.status == READY);
            torrent_t  t = record(0);
            const char hash[] = "0000000000000000000000000000000000000001";
            assert(!memcmp(t.id, hash, sizeof hash) && t.percent == 6700 && t.size == 6000000000ULL);
            assert(t.down == 4200000 && t.up == 200000 && t.eta == 240);
            assert(t.state == DOWNLOADING && !t.paused);
            assert(record(2).state == STALLED && record(2).eta == -1);
            assert(record(3).state == QUEUED);
            t = record(4);
            assert(t.state == ERROR && !strcmp(t.error, "Permission denied"));
            assert(record(5).state == SEEDING);
        }
    }
    return 0;
}
