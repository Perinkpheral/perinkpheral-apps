/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    const int   pieces[] = { 1, 7, 1000 };
    const char *address = "http://torrent.test:8080/"
                          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char
        *cookie = "_session_id=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef4321; Path=/"
                  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                  "; Expires=Mon, 30-Nov-2026 03:43:12 GMT";
    for (int i = 0; i < 3; i++) {
        setup(DELUGE, false);
        standin_set("address", address);
        app_on_load();
        connection.client = DELUGE;
        standin_pair_t header = { "Set-Cookie", cookie };
        assert(strlen(cookie) == 307);
        standin_answer_headers(&header, 1);
        standin_data(request_tag(LOGIN), -1, 200, "{\"id\":1,\"result\":true,\"error\":null}", 35, pieces[i],
                     STANDIN_WHOLE, 0);
        assert(!strcmp(connection.session,
                       "_session_id=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef4321"));
        assert(standin()->request_count == 1);
        assert(strstr(
            standin()->requests[0].headers,
            "Cookie: _session_id=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef4321\n"));
        assert(!strstr(standin()->requests[0].headers, "Path=") &&
               !strstr(standin()->requests[0].headers, "Expires="));
    }
    return 0;
}
