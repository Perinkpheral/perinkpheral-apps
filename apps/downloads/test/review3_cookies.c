/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    for (int piece = 1; piece <= 1000; piece = piece == 1 ? 7 : piece == 7 ? 1000 : 1001) {
        setup(QB, false);
        connection.qb5 = 2;
        standin_pair_t cookies[] = { { "Set-Cookie", "theme=dark; Path=/" },
                                     { "Set-Cookie", "SID=valid; HttpOnly; Path=/" },
                                     { "Set-Cookie", "HOME=custom; SameSite=Lax; Path=/" } };
        standin_answer_headers(cookies, 3);
        standin_data(request_tag(LOGIN), -1, 200, "Ok.", 3, piece, STANDIN_WHOLE, 0);
        assert(!strcmp(connection.session, "theme=dark; SID=valid; HOME=custom"));
        assert(standin()->request_count == 1);
        assert(strstr(standin()->requests[0].headers, "Cookie: theme=dark; SID=valid; HOME=custom\n"));
        standin()->request_count = 0;
        standin_answer_headers(NULL, 0);
        standin_data(request_tag(PROBE), -1, 200, "v4.6.7", 6, piece, STANDIN_WHOLE, 0);
        assert(standin()->request_count == 1);
        assert(strstr(standin()->requests[0].headers, "Cookie: theme=dark; SID=valid; HOME=custom\n"));
        standin()->request_count = 0;
        fixture("qbittorrent", piece);
        app_on_load();
        torrent_t t = record(0);
        torrent_action(t.id, false);
        assert(standin()->request_count == 1);
        assert(strstr(standin()->requests[0].headers, "Cookie: theme=dark; SID=valid; HOME=custom\n"));
    }
    setup(QB, false);
    standin_pair_t many[] = { { "Set-Cookie", "a=1; Path=/" },      { "Set-Cookie", "b=2; Path=/" },
                              { "Set-Cookie", "c=3; Path=/" },      { "Set-Cookie", "d=4; Path=/" },
                              { "Set-Cookie", "e=5; Path=/" },      { "Set-Cookie", "f=6; Path=/" },
                              { "Set-Cookie", "g=7; Path=/" },      { "Set-Cookie", "h=8; Path=/" },
                              { "Set-Cookie", "SID=valid; Path=/" } };
    standin_answer_headers(many, 9);
    standin_data(request_tag(LOGIN), -1, 200, "Ok.", 3, 1, STANDIN_WHOLE, 0);
    assert(!strcmp(connection.session, "a=1; b=2; c=3; d=4; e=5; f=6; g=7; h=8; SID=valid"));
    assert(standin()->request_count == 1);
    assert(strstr(standin()->requests[0].headers,
                  "Cookie: a=1; b=2; c=3; d=4; e=5; f=6; g=7; h=8; SID=valid\n"));
    return 0;
}
