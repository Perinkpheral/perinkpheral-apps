/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    const int pieces[] = { 1, 7, 1000 };
    for (int i = 0; i < 3; i++) {
        setup(QB, false);
        standin_pair_t headers[] = { { "Set-Cookie", "HOME=token; path=/" },
                                     { "Set-Cookie", "preference=dark; path=/" } };
        standin_answer_headers(headers, 2);
        standin_data(request_tag(LOGIN), -1, 200, "Ok.", 3, pieces[i], STANDIN_WHOLE, 0);
        assert(connection.status == READY && !strcmp(connection.session, "HOME=token; preference=dark"));
        assert(standin()->request_count == 1);
        assert(strstr(standin()->requests[0].headers, "Cookie: HOME=token; preference=dark\n"));
        standin()->request_count = 0;
        fixture("qbittorrent", pieces[i]);
        app_on_load();
        open_card();
        app_on_button(BTN_OK_PRESSED);
        assert(standin()->request_count == 1);
        assert(strstr(standin()->requests[0].headers, "Cookie: HOME=token; preference=dark\n"));
    }
    return 0;
}
