/* SPDX-License-Identifier: MIT */
#include "host_api.h"
static host_notice_t drawn_notice;
static int32_t       drawn_reason;
static int32_t       capture_notice(const host_notice_t *notice);
static int32_t       capture_reason(int32_t status);
#define ui_draw_notice capture_notice
#define ui_draw_reason capture_reason
#include "support.h"
#undef ui_draw_notice
#undef ui_draw_reason

static int32_t capture_notice(const host_notice_t *notice)
{
    drawn_notice = *notice;
    return ui_draw_notice(notice);
}
static int32_t capture_reason(int32_t status)
{
    drawn_reason = status;
    return ui_draw_reason(status);
}
static void assert_fits(const host_notice_t *notice)
{
    int32_t room = gfx_width() - 175;
    assert(app_text_width(HOST_FONT_TEXT, notice->first) <= room);
    assert(app_text_width(HOST_FONT_TEXT, notice->second) <= room);
    assert(!strstr(notice->first, "...") && !strstr(notice->second, "...."));
}
int main(void)
{
    setup(QB, false);
    configured = false;
    drawn_reason = 1;
    standin_draw();
    assert(drawn_reason == HOST_FAILED_NOT_READY);
    configured = true;
    const char *expected[] = { "No downloads", "Client offline", "Wrong login",
                               "No client",    "Client offline", "Login too long" };
    snapshot.slot = 0;
    for (int32_t status = READY; status <= CREDENTIALS_LONG; status++) {
        connection.status = status;
        standin_draw();
        assert(!strcmp(drawn_notice.first, expected[status]));
        assert_fits(&drawn_notice);
        if (status == NOT_FOUND) {
            assert(!strcmp(drawn_notice.second, "at this address"));
        }
        if (status == READY) {
            assert(drawn_notice.icon == HOST_ICON_INFO);
        }
    }
    storage_failed = true;
    standin_draw();
    assert_fits(&drawn_notice);
    storage_failed = false;

    setup(DELUGE, false);
    fixture("deluge", 1);
    fixture("deluge-changed", 1);
    standin_draw();
    assert(!strcmp(drawn_notice.first, "Downloaded") && !strcmp(drawn_notice.ok, "Close"));
    assert_fits(&drawn_notice);
    app_on_button(BTN_OK_PRESSED);
    standin_draw();
    assert(!strcmp(drawn_notice.first, "Error") && !strcmp(drawn_notice.ok, "Close"));
    assert_fits(&drawn_notice);
    app_on_button(BTN_OK_PRESSED);
    assert(!notices.header.count);

    record_fields_t p = { 0 };
    torrent_t       t = { 0 };
    p.types[7] = 's';
    app_text_copy(p.detail[0], sizeof p.detail[0], "Disk full");
    error_value(&t, &p, 7);
    assert(!strcmp(t.error, "Disk full"));
    app_text_copy(p.detail[0], sizeof p.detail[0], "This client message is far too long to show");
    error_value(&t, &p, 7);
    assert(!strcmp(t.error, "Client error"));
    app_text_copy(p.detail[0], sizeof p.detail[0], "A cut message...");
    p.cut[7] = true;
    error_value(&t, &p, 7);
    assert(!strcmp(t.error, "Client error"));
    return 0;
}
