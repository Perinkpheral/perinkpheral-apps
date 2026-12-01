/* SPDX-License-Identifier: MIT */
#include "support.h"

static const char        PASSWORD[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static standin_request_t take(const char *url, const char *body)
{
    assert(standin()->request_count == 1);
    standin_request_t sent = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strcmp(sent.url, url));
    assert(!strcmp((char *)sent.body, body));
    return sent;
}
static void reply(standin_request_t sent, const char *body, int status, int piece)
{
    standin_data(sent.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
/* Deluge auth.py hashes the full password; Transmission's Basic-header budget
 * must not prevent its discovery. https://github.com/deluge-torrent/deluge/blob/develop/deluge/ui/web/auth.py */
int main(void)
{
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        setup(-1, false);
        standin_set("login", "");
        standin_set("password", PASSWORD);
        app_on_load();
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        reply(take("http://torrent.test:8080/api/v2/app/version", ""), "", 404, piece);
        assert(connection.status == READY);
        reply(take("http://torrent.test:8080/json",
                   "{\"id\":1,\"method\":\"auth.check_session\",\"params\":[]}"),
              "{\"id\":1,\"result\":false,\"error\":null}", 200, piece);
        standin_request_t sent = take("http://torrent.test:8080/json",
                                      "{\"id\":1,\"method\":\"auth.login\",\"params\":[\""
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"]}");
        assert(sent.body_length == 244);
        reply(sent, "{\"id\":1,\"result\":true,\"error\":null}", 200, piece);
        reply(take("http://torrent.test:8080/json", "{\"id\":1,\"method\":\"web.connected\",\"params\":[]}"),
              "{\"id\":1,\"result\":true,\"error\":null}", 200, piece);
        assert(standin()->request_count == 1);
        standin()->request_count = 0;
        fixture("deluge", piece);
        assert(connection.client == DELUGE && connection.status == READY && count == 6);

        /* An identified Transmission client still reports its own limit. */
        setup(TRANSMISSION, false);
        standin_set("login", "");
        standin_set("password", PASSWORD);
        fixture("transmission", piece);
        app_on_focus();
        due(); /* Perinkpheral OS asks the refresh poll */
        assert(connection.client == TRANSMISSION && connection.status == CREDENTIALS_LONG);
        assert(standin()->request_count == 0);
        standin_draw();
        assert(!strcmp(standin()->draw_text, "Login too long\n"));
    }
    return 0;
}
