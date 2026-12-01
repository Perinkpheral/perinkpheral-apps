/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    for (int unloaded = 0; unloaded < 2; unloaded++) {
        setup(TRANSMISSION, false);
        fixture("transmission", 7);
        open_card();
        app_on_button(BTN_OK_PRESSED);
        assert(connection.pending == PAUSE && connection.expected == PAUSE);
        standin()->request_count = 0;
        standin_data(request_tag(PAUSE), -1, 200, "{\"result\":\"success\"}", 20, 1, STANDIN_CUT, 0);
        assert(receiving);
        if (unloaded) {
            app_on_terminate();
            app_on_load();
        }
        standin_pass(10000);
        if (unloaded) {
            app_on_focus();
            due(); /* Perinkpheral OS asks the refresh poll */
        } else {
            app_on_timer(1);
        }
        assert(connection.pending == (unloaded ? 0 : PAUSE) && connection.expected == 0);
        assert(standin()->request_count == (unloaded ? 1 : 0));
        assert(receiving == !unloaded);
        if (!unloaded) {
            /* While still loaded, the display deadline does not end a response. */
            app_on_data(request_tag(PAUSE), NULL, 0, HOST_DATA_FAILED, HOST_FAILED_NO_ANSWER);
            assert(connection.pending == 0 && connection.expected == 0 && !receiving);
            standin_pass(290000);
            due();
        }
        assert(standin()->request_count == 1);
        assert(!strcmp((char *)standin()->requests[0].body,
                       "{\"method\":\"torrent-get\",\"arguments\":{\"fields\":[\"name\",\"leftUntilDone\","
                       "\"sizeWhenDone\",\"rateDownload\",\"rateUpload\",\"eta\",\"status\",\"hashString\","
                       "\"error\",\"errorString\"]}}"));
        standin()->request_count = 0;
        fixture("transmission", 7);
        assert(connection.status == READY && count == 6);
        app_on_load();
        open_card();
        app_on_button(BTN_OK_PRESSED);
        assert(standin()->request_count == 1 && connection.pending == PAUSE);
    }
    return 0;
}
