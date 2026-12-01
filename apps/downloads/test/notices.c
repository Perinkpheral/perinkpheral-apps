/* SPDX-License-Identifier: MIT */
#include "host_api.h"
static host_notice_t drawn;
static int32_t       capture_notice(const host_notice_t *notice);
#define ui_draw_notice capture_notice
#include "support.h"
#undef ui_draw_notice

static int32_t capture_notice(const host_notice_t *notice)
{
    drawn = *notice;
    return ui_draw_notice(notice);
}
static void expect_notice(int32_t kind, const char *name, const char *detail)
{
    event_t event;
    assert(get_event(0, &event) && event.kind == kind);
    assert(!strcmp(event.name, name) && !strcmp(event.detail, detail));
    standin_draw();
    assert(!strcmp(drawn.first, word(kind)) && !strcmp(drawn.detail, detail));
    char fitted[64];
    app_text_copy(fitted, sizeof fitted, name);
    fit_name(fitted, gfx_width() - 175);
    assert(!strcmp(drawn.second, fitted) && !strcmp(drawn.ok, "Close"));
    assert(drawn.icon == (kind == STR_ERROR ? HOST_ICON_WARNING : HOST_ICON_CHECK));
    int32_t requests = standin()->request_count, remaining = notices.header.count;
    standin_press(BTN_OK);
    assert(notices.header.count == remaining - 1 && standin()->request_count == requests);
}
static void handlers(void)
{
    standin_handlers.on_load = app_on_load;
    standin_handlers.on_focus = app_on_focus;
    standin_handlers.on_blur = app_on_blur;
    standin_handlers.on_terminate = app_on_terminate;
    standin_handlers.on_button = app_on_button;
    standin_handlers.on_back = app_on_back;
}

int main(void)
{
    const char *initial[] = { "qbittorrent", "transmission", "deluge", "transmission-modern" };
    const char *changed[] = { "qbittorrent-changed", "transmission-changed", "deluge-changed",
                              "transmission-modern-changed" };
    const char *blender = "Blender Open Movies Collection 4K, director's cuts";
    const char *ubuntu = "Ubuntu Desktop 24.04.1 LTS amd64";
    for (int client = 0; client < 4; client++) {
        for (int background = 0; background < 2; background++) {
            for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
                setup(client == 3 ? TRANSMISSION : client, client == 3);
                handlers();
                fixture(initial[client], piece);
                assert(!notices.header.count);
                standin_load();
                standin_focus();
                due(); /* Perinkpheral OS asks the refresh poll */
                place.selected = 1;
                open_card();
                if (background) {
                    standin_leave();
                    standin_load(); /* A background reply gets a fresh instance, without focus. */
                }
                standin()->redraw_flags = 0;
                fixture(changed[client], piece);
                assert(notices.header.count == 2);
                assert(standin()->redraw_flags & HOST_REDRAW_SOON);
                assert(standin()->wants_screen == (background != 0));
                fixture(changed[client], piece);
                assert(notices.header.count == 2); /* Repeated replies do not duplicate transitions. */
                if (background) {
                    standin_terminate();
                    standin_load();
                    standin_focus();
                    due(); /* Perinkpheral OS asks the refresh poll */
                }
                expect_notice(STR_DOWNLOADED, ubuntu, "6.0 GB");
                standin_leave();
                standin_load();
                standin_focus();
                due(); /* Perinkpheral OS asks the refresh poll */
                assert(notices.header.count == 1);
                expect_notice(STR_ERROR, blender, client == QB ? "Client error" : "Disk full");
                assert(place.card && !notices.header.count);
                standin_leave();
                standin_load();
                assert(!notices.header.count);
            }
        }
    }

    setup(QB, false);
    handlers();
    fixture("qbittorrent", 1);
    standin_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    torrent_t downloading = record(0), error = record(1);
    start_stream();
    downloading.percent = 10000;
    downloading.complete = true;
    downloading.state = SEEDING;
    retain_record(&downloading);
    retain_record(&error);
    assert(accept_records());
    error.state = ERROR;
    start_stream();
    retain_record(&error);
    retain_record(&downloading);
    assert(accept_records() && notices.header.count == 2);
    /* An error observed later stays behind an earlier completion, regardless of display rank. */
    expect_notice(STR_DOWNLOADED, ubuntu, "6.0 GB");
    expect_notice(STR_ERROR, blender, "Client error");
    error.state = DOWNLOADING;
    start_stream();
    retain_record(&error);
    assert(accept_records());
    error.state = ERROR;
    error.percent = 10000;
    error.complete = true;
    start_stream();
    retain_record(&error);
    assert(accept_records() && notices.header.count == 2);
    /* Reaching 100% in the same reply must not suppress the new error. */
    expect_notice(STR_ERROR, blender, "Client error");
    expect_notice(STR_DOWNLOADED, blender, "43.6 GB");
    return 0;
}
