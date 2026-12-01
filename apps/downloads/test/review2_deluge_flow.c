/* SPDX-License-Identifier: MIT */
#include "support.h"

static void reply(const char *request_body, const char *body)
{
    assert(standin()->request_count == 1);
    standin_request_t request = standin()->requests[0];
    standin()->request_count = 0;
    assert(!strcmp((char *)request.body, request_body));
    assert(strstr(request.headers, "Cookie: _session_id=fixture\n"));
    standin_data(request.tag, -1, 200, body, (int32_t)strlen(body), 1, STANDIN_WHOLE, 0);
}
int main(void)
{
    setup(DELUGE, false);
    standin_pair_t header = { "Set-Cookie", "_session_id=fixture; path=/" };
    standin_answer_headers(&header, 1);
    standin_data(request_tag(LOGIN), -1, 200, "{\"id\":1,\"result\":true,\"error\":null}", 35, 1,
                 STANDIN_WHOLE, 0);
    reply("{\"id\":1,\"method\":\"web.connected\",\"params\":[]}",
          "{\"id\":1,\"result\":false,\"error\":null}");
    reply("{\"id\":1,\"method\":\"web.get_hosts\",\"params\":[]}",
          "{\"id\":1,\"result\":[[\"5e86ebbe1f8e4803860a9cb55847b143\",\"127.0.0.1\",58846,"
          "\"localclient\"]],\"error\":null}");
    reply(
        "{\"id\":1,\"method\":\"web.connect\",\"params\":[\"5e86ebbe1f8e4803860a9cb55847b143\"]}",
        "{\"id\":1,\"result\":[\"core.get_torrents_status\",\"core.pause_torrent\",\"core.resume_torrent\"],"
        "\"error\":null}");
    assert(standin()->request_count == 1);
    assert(!strcmp((char *)standin()->requests[0].body,
                   "{\"id\":1,\"method\":\"web.update_ui\",\"params\":[[\"name\",\"total_remaining\","
                   "\"total_wanted\",\"download_payload_rate\",\"upload_payload_rate\",\"eta\",\"state\","
                   "\"message\",\"is_finished\"],{}]}"));
    standin()->request_count = 0;
    fixture("deluge", 1);
    assert(connection.status == READY && count == 6 && record(1).state == DOWNLOADING);
    return 0;
}
