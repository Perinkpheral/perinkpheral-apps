/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include "support.h"

static void batch(bool error, bool complete)
{
    start_stream();
    for (int i = 1; i <= 20; i++) {
        torrent_t t = { .size = 100,
                        .state = error ? ERROR : DOWNLOADING,
                        .percent = complete ? 10000 : 5000,
                        .complete = complete,
                        .name = "Tracked" };
        set_hash(t.id, i);
        retain_record(&t);
    }
    assert(accept_records());
}
static void pairing_cleanup(void)
{
    for (int recovery = 0; recovery < 3; recovery++) {
        setup(QB, false);
        /* Include both translation blocks in the real 32 KiB writer quota. */
        standin_file_put("strings.ru", "x", 1);
        standin_file_put("manifest.ru", "x", 1);
        batch(false, false);
        batch(true, false);
        batch(false, false);
        batch(true, true);
        assert(notices.header.count == 60);
        app_on_back();
        assert(notices.header.count == 59);
        assert(file_size("notices-a", 9) == 5472);
        assert(file_size("notices-b", 9) == 5564);
        standin_set("password", "new-password");
        if (recovery == 1) {
            /* Settings may already be durable before a new instance loads. */
            assert(read_address());
            reset_connection();
            save_connection();
            app_on_load();
        } else {
            if (recovery == 2) {
                standin()->refuse_writes = HOST_ERR_FAILED;
            }
            app_on_settings();
            due(); /* Perinkpheral OS asks the refresh poll */
            if (recovery == 2) {
                assert(storage_failed);
                standin()->refuse_writes = HOST_OK;
                app_on_load();
            }
        }
        assert(file_size("notices-a", 9) == HOST_ERR_NOT_FOUND);
        assert(file_size("notices-b", 9) == HOST_ERR_NOT_FOUND);
        assert(file_size("notices-stage", 13) == HOST_ERR_NOT_FOUND);
        assert(count == 0 && notices.header.count == 0 && !storage_failed && !restore_failed);
        connection.client = QB;
        fixture("qbittorrent", 7);
        fixture("qbittorrent-changed", 7);
        assert(count == 6 && notices.header.count == 2 && !storage_failed);
        event_t event;
        assert(get_event(0, &event) && event.kind == STR_DOWNLOADED);
        assert(!strcmp(event.name, "Ubuntu Desktop 24.04.1 LTS amd64"));
        assert(!strcmp(event.detail, "6.0 GB"));
        app_on_load();
        assert(notices.header.count == 2 && !storage_failed);
    }
    setup(QB, false);
    fixture("qbittorrent", 7);
    /* An interrupted LIST can leave staging even without a committed notice queue. */
    assert(disk_begin(&staged, &staged.header));
    assert(file_size("notices-stage", 13) == 44);
    standin_set("password", "new-password");
    app_on_load();
    assert(file_size("notices-stage", 13) == HOST_ERR_NOT_FOUND);
    assert(count == 0 && notices.header.count == 0 && !storage_failed);
}
static void unchanged_poll(void)
{
    setup(QB, false);
    fixture("qbittorrent", 7);
    standin()->file_writes = 0;
    standin_pass(300000);
    due();
    fixture("qbittorrent", 1);
    assert(standin()->file_writes == 0);
    assert(snapshot.header.sequence == 1 && count == 6 && record(0).percent == 6700);
    app_on_load();
    standin()->file_writes = 0;
    fixture("qbittorrent", 1000);
    assert(standin()->file_writes == 0 && snapshot.header.sequence == 1);
    /* The first changed record is after an unchanged prefix. All six must survive. */
    fixture("qbittorrent-paused", 1);
    assert(snapshot.header.sequence == 2 && count == 6 && record(1).paused);
    assert(record(0).percent == 6700 && record(5).percent == 10000);
    app_on_load();
    assert(count == 6 && record(1).paused && record(0).size == 6000000000ULL);
    standin()->file_writes = 0;
    fixture("qbittorrent-paused", 7);
    assert(standin()->file_writes == 0 && snapshot.header.sequence == 2);
    const char *shorter = "[{\"hash\":\"0000000000000000000000000000000000000001\","
                          "\"name\":\"Ubuntu Desktop 24.04.1 LTS amd64\",\"amount_left\":1980000000,"
                          "\"size\":6000000000,\"dlspeed\":4200000,\"upspeed\":200000,"
                          "\"eta\":240,\"state\":\"downloading\"}]";
    standin_data(request_tag(LIST), -1, 200, shorter, (int32_t)strlen(shorter), 1, STANDIN_WHOLE, 0);
    app_on_load();
    assert(count == 1 && snapshot.header.sequence == 3 && record(0).percent == 6700);
    assert(record(0).up == 200000 && record(0).size == 6000000000ULL);
    standin()->file_writes = 0;
    standin_data(request_tag(LIST), -1, 200, shorter, (int32_t)strlen(shorter), 7, STANDIN_WHOLE, 0);
    assert(standin()->file_writes == 0 && snapshot.header.sequence == 3);
    fixture("qbittorrent-empty", 1);
    assert(count == 0 && snapshot.header.sequence == 4);
    standin()->file_writes = 0;
    fixture("qbittorrent-empty", 7);
    assert(standin()->file_writes == 0 && snapshot.header.sequence == 4);
    app_on_load();
    assert(count == 0 && snapshot.slot >= 0);
}
int main(int argc, char **argv)
{
    if (argc == 1 || atoi(argv[1]) == 1) {
        pairing_cleanup();
    }
    if (argc == 1 || atoi(argv[1]) == 2) {
        unchanged_poll();
    }
    return 0;
}
