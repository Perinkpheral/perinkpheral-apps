/* SPDX-License-Identifier: MIT */
#include "app_state.h"
#include <stdbool.h>
static bool fail_connection;
static int  failed_saves, leaves;
static bool connection_save(const char *key, const void *bytes, int32_t size);
static void leave_screen(void);
#define app_state_save connection_save
#define screen_leave   leave_screen
#include "support.h"
#undef app_state_save
#undef screen_leave

static bool connection_save(const char *key, const void *bytes, int32_t size)
{
    if (!fail_connection || strcmp(key, "connection")) {
        return app_state_save(key, bytes, size);
    }
    fail_connection = false;
    failed_saves++;
    standin()->refuse_writes = HOST_ERR_FAILED;
    bool result = app_state_save(key, bytes, size);
    standin()->refuse_writes = HOST_OK;
    return result;
}
static void leave_screen(void)
{
    leaves++;
    screen_leave();
}
static void hidden(int reason, int piece)
{
    setup(QB, false);
    leaves = failed_saves = 0;
    fixture("qbittorrent", piece);
    standin_data(request_tag(LIST), -1, 503, "", 0, piece, STANDIN_WHOLE, 0);
    assert(connection.status == UNREACHABLE);
    int writes = standin()->file_writes;
    fail_connection = true;
    fixture("qbittorrent-changed", piece);
    assert(failed_saves == 1 && standin()->file_writes > writes);
    assert(storage_failed && notices.header.count == 2);
    standin_draw();
    assert(!strcmp(standin()->draw_text, "Storage error.\n"));
    if (reason == 1) {
        storage_failed = false;
        restore_failed = true;
    } else if (reason == 2) {
        restore_failed = true; /* both failures at once */
    } else if (reason == 3) {
        storage_failed = configured = false;
    }
    place.card = 1;
    app_on_back();
    assert(notices.header.count == 2 && leaves == 1 && place.card == 1);
    app_on_terminate();
    app_on_load();
    assert(notices.header.count == 2 && !storage_failed && !restore_failed);
    event_t event;
    assert(get_event(0, &event) && event.kind == STR_DOWNLOADED);
    assert(!strcmp(event.name, "Ubuntu Desktop 24.04.1 LTS amd64"));
    assert(!strcmp(event.detail, "6.0 GB"));
    standin_draw();
    assert(strstr(standin()->draw_text, "Downloaded\n"));
    app_on_back();
    assert(notices.header.count == 1 && leaves == 1);
    app_on_load();
    assert(notices.header.count == 1);
    assert(get_event(0, &event) && event.kind == STR_ERROR);
    assert(!strcmp(event.name, "Blender Open Movies Collection 4K, director's cuts"));
    assert(!strcmp(event.detail, "Client error"));
    app_on_back();
    app_on_load();
    assert(notices.header.count == 0 && leaves == 1);
}
int main(void)
{
    for (int reason = 0; reason < 4; reason++) {
        hidden(reason, 1);
        hidden(reason, 7);
        hidden(reason, 1000);
    }
    return 0;
}
