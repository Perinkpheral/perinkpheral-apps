/* SPDX-License-Identifier: MIT */
#include "support.h"

static void hidden(int reason, bool card)
{
    setup(QB, false);
    connection.qb5 = 1;
    fixture("qbittorrent", 7);
    if (card) {
        open_card();
    }
    switch (reason) {
    case 0:
        standin_data(request_tag(LIST), -1, 503, "", 0, 7, STANDIN_WHOLE, 0);
        assert(connection.status == UNREACHABLE);
        break;
    case 1:
        connection.status = REFUSED;
        break;
    case 2:
        connection.status = NOT_FOUND;
        break;
    case 3:
        connection.status = DAEMON_OFFLINE;
        break;
    case 4:
        connection.status = CREDENTIALS_LONG;
        break;
    case 5:
        storage_failed = true;
        break;
    case 6:
        restore_failed = true;
        break;
    case 7:
        storage_failed = restore_failed = true;
        break;
    case 8:
        configured = false;
        break;
    }
    standin_draw();
    if (reason == 0) {
        assert(!strcmp(standin()->draw_text, "Client offline\n"));
    }
    assert(count == 6 && standin()->request_count == 0);
    place_t before = place;
    /* The review's Down, OK sequence used to stop Blender behind the notice. */
    app_on_button(BTN_DOWN_PRESSED);
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->request_count == 0);
    assert(place.selected == 0 && place.first == 0);
    assert(!memcmp(&place, &before, sizeof place));
    app_on_button(BTN_DOWN_LONG_PRESSED);
    app_on_button(BTN_UP_PRESSED);
    app_on_button(BTN_UP_LONG_PRESSED);
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->request_count == 0);
    assert(connection.pending == 0 && connection.expected == 0);
    assert(!memcmp(&place, &before, sizeof place));
    /* Once the torrent screen is healthy, the same controls work normally. */
    connection.status = READY;
    configured = true;
    storage_failed = restore_failed = false;
    app_on_button(BTN_DOWN_PRESSED);
    assert(place.selected == 1);
    if (!card) {
        app_on_button(BTN_OK_PRESSED);
        assert(place.card == 1 && standin()->request_count == 0);
    }
    app_on_button(BTN_OK_PRESSED);
    assert(standin()->request_count == 1);
    assert(!strcmp(standin()->requests[0].url, "http://torrent.test:8080/api/v2/torrents/stop"));
    assert(!strcmp((char *)standin()->requests[0].body, "hashes=0000000000000000000000000000000000000002"));
}
int main(void)
{
    for (int reason = 0; reason < 9; reason++) {
        hidden(reason, true);
        hidden(reason, false);
    }
    return 0;
}
