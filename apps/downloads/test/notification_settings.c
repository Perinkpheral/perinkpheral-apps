/* SPDX-License-Identifier: MIT */
#include "support.h"

static void toggles(int variant, int mask, int piece)
{
    static const char *const initial[] = { "qbittorrent", "transmission", "deluge", "transmission-modern" };
    static const char *const changed[] = { "qbittorrent-changed", "transmission-changed", "deluge-changed",
                                           "transmission-modern-changed" };
    setup(variant == 3 ? TRANSMISSION : variant, variant == 3);
    char value[2];
    assert(app_setting("notify_done", value, sizeof value) == 1 && !strcmp(value, "1"));
    assert(app_setting("notify_errors", value, sizeof value) == 1 && !strcmp(value, "1"));
    fixture(initial[variant], piece);
    uint32_t pairing = current_pairing, checksum = snapshot.header.checksum;
    if (mask >= 0) {
        standin_set("notify_done", mask & 1 ? "1" : "0");
        standin_set("notify_errors", mask & 2 ? "1" : "0");
        app_on_settings();
        due(); /* Perinkpheral OS asks the refresh poll */
        assert(current_pairing == pairing && snapshot.header.checksum == checksum && count == 6);
    }
    fixture(changed[variant], piece);
    int expected = mask < 0 ? 2 : ((mask & 1) != 0) + ((mask & 2) != 0);
    assert(notices.header.count == expected && standin()->wants_screen == (expected != 0));
    for (int i = 0; i < expected; i++) {
        event_t event;
        assert(get_event(i, &event));
        assert(event.kind == (i == 0 && (mask < 0 || (mask & 1)) ? STR_DOWNLOADED : STR_ERROR));
    }
    fixture(changed[variant], piece);
    assert(notices.header.count == expected);
    app_on_load();
    assert(notices.header.count == expected && count == 6);
    for (int i = 0; i < expected; i++) {
        app_on_back();
    }
    standin()->wants_screen = false;
    standin_set("notify_done", "1");
    standin_set("notify_errors", "1");
    app_on_settings();
    due(); /* Perinkpheral OS asks the refresh poll */
    fixture(changed[variant], piece);
    app_on_load();
    fixture(changed[variant], piece);
    due();
    assert(!notices.header.count && !standin()->wants_screen);
}
static void poll(bool done, bool error, int piece)
{
    char body[512];
    int  n = snprintf(body, sizeof body,
                      "[{\"hash\":\"0000000000000000000000000000000000000001\",\"name\":\"Tracked\","
                      "\"amount_left\":%d,\"size\":100,\"dlspeed\":10,\"upspeed\":0,\"eta\":5,"
                      "\"state\":\"%s\"}]",
                      done ? 0 : 50,
                      error  ? "error"
                      : done ? "uploading"
                             : "downloading");
    standin_data(request_tag(LIST), -1, 200, body, n, piece, STANDIN_WHOLE, 0);
    assert(count == 1 && record(0).complete == done && (record(0).state == ERROR) == error);
}
static void suppressed_type(bool done, int piece)
{
    setup(QB, false);
    poll(false, false, piece);
    const char *key = done ? "notify_done" : "notify_errors";
    standin_set(key, "0");
    app_on_settings();
    due(); /* Perinkpheral OS asks the refresh poll */
    poll(done, !done, piece);
    app_on_load();
    due();
    poll(done, !done, piece);
    assert(!notices.header.count && !standin()->wants_screen);
    standin_set(key, "1");
    app_on_settings();
    due(); /* Perinkpheral OS asks the refresh poll */
    poll(done, !done, piece);
    assert(!notices.header.count && !standin()->wants_screen);
    poll(false, false, piece);
    poll(done, !done, piece);
    event_t event;
    assert(notices.header.count == 1 && standin()->wants_screen);
    assert(get_event(0, &event) && event.kind == (done ? STR_DOWNLOADED : STR_ERROR));
}
int main(void)
{
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        for (int variant = 0; variant < 4; variant++) {
            for (int mask = -1; mask < 4; mask++) {
                toggles(variant, mask, piece);
            }
        }
        suppressed_type(false, piece);
        suppressed_type(true, piece);
    }
    return 0;
}
