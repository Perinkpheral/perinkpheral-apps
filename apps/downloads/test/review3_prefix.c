/* SPDX-License-Identifier: MIT */
#include "support.h"

static standin_request_t take(const char *url)
{
    assert(standin()->request_count == 1);
    standin_request_t request = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strcmp(request.url, url));
    return request;
}
static void reply(standin_request_t request, int status, const char *body)
{
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), 7, STANDIN_WHOLE, 0);
}
int main(void)
{
    setup(-1, false);
    standin_set("address", "http://nas/web/?view=all#top");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    reply(take("http://nas/web/api/v2/app/version"), 200, "v4.6.7");
    standin_pair_t cookie = { "Set-Cookie", "SID=valid; Path=/web" };
    standin_answer_headers(&cookie, 1);
    reply(take("http://nas/web/api/v2/auth/login"), 200, "Ok.");
    standin_answer_headers(NULL, 0);
    take("http://nas/web/api/v2/torrents/info");
    fixture("qbittorrent", 7);
    app_on_load();
    torrent_t t = record(0);
    torrent_action(t.id, false);
    take("http://nas/web/api/v2/torrents/pause");

    setup(-1, false);
    standin_set("address", "http://nas/custom/web/index.html");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    reply(take("http://nas/custom/web/index.html/api/v2/app/version"), 404, "");
    reply(take("http://nas/custom/web/index.html/transmission/rpc"), 404, "");
    reply(take("http://nas/custom/web/index.html/rpc"), 404, "");
    reply(take("http://nas/custom/web/index.html/json"), 404, "");
    reply(take("http://nas/custom/web/api/v2/app/version"), 404, "");
    reply(take("http://nas/custom/web/transmission/rpc"), 404, "");
    reply(take("http://nas/custom/web/rpc"), 404, "");
    reply(take("http://nas/custom/web/json"), 404, "");
    reply(take("http://nas/custom/api/v2/app/version"), 404, "");
    reply(take("http://nas/custom/transmission/rpc"), 404, "");
    take("http://nas/custom/rpc");
    return 0;
}
