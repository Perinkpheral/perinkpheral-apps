/* SPDX-License-Identifier: MIT */
#include "support.h"

static const char COOKIE[] = "QBT_SID_18080=nOfI0QfxoQZs/rjbE6QFuH3u/T9YJs6r";
static const char SET_COOKIE[] = "QBT_SID_18080=nOfI0QfxoQZs/rjbE6QFuH3u/T9YJs6r; HttpOnly; SameSite=Lax; "
                                 "expires=Mon, 30-Nov-2026 03:43:12 GMT; path=/";

static standin_request_t take(const char *path)
{
    standin_t *host = standin();
    assert(host->request_count == 1);
    standin_request_t request = host->requests[0];
    host->request_count = 0;
    assert(!strcmp(request.url + strlen("http://torrent.test:8080"), path));
    return request;
}
static void answer(standin_request_t request, int status, const char *body, const char *cookie, int piece)
{
    standin_pair_t pair = { "set-cookie", cookie };
    standin_answer_headers(cookie ? &pair : NULL, cookie ? 1 : 0);
    standin_data(request.tag, -1, status, body, (int32_t)strlen(body), piece, STANDIN_WHOLE, 0);
}
static void live_answer(bool protected, int piece)
{
    setup(-1, false);
    standin_set("login", "admin");
    app_on_load();
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    answer(take("/api/v2/app/version"), protected ? 403 : 200, protected ? "Forbidden" : "v5.3.1", NULL,
           piece);
    standin_request_t request = take("/api/v2/auth/login");
    assert(request.method == HOST_HTTP_POST);
    assert(!strcmp((char *)request.body, "username=admin&password=pass"));
    answer(request, 204, "", SET_COOKIE, piece);
    assert(connection.status == READY && !strcmp(connection.session, COOKIE));
    if (protected) {
        request = take("/api/v2/app/version");
        assert(strstr(request.headers, COOKIE));
        answer(request, 200, "v5.3.1", NULL, piece);
    }
    assert(connection.client == QB && connection.qb5 == 1);
    request = take("/api/v2/torrents/info");
    assert(request.method == HOST_HTTP_GET && strstr(request.headers, COOKIE));
    fixture("qbittorrent", piece);
    assert(count == 6 && connection.status == READY);
    /* Both generations accept an empty 200 or 204, then reload the list. */
    for (int modern = 0; modern < 2; modern++) {
        connection.qb5 = modern;
        for (int status = 200; status <= 204; status += 4) {
            for (int resume = 0; resume < 2; resume++) {
                torrent_t t = record(0);
                torrent_action(t.id, resume);
                request = take(modern ? (resume ? "/api/v2/torrents/start" : "/api/v2/torrents/stop")
                                      : (resume ? "/api/v2/torrents/resume" : "/api/v2/torrents/pause"));
                assert(request.method == HOST_HTTP_POST && strstr(request.headers, COOKIE));
                assert(!strcmp((char *)request.body, "hashes=0000000000000000000000000000000000000001"));
                answer(request, status, "", NULL, piece);
                assert(connection.status == READY && !connection.pending);
                request = take("/api/v2/torrents/info");
                assert(strstr(request.headers, COOKIE));
                fixture("qbittorrent", piece);
            }
        }
    }
}
static void login_answers(int piece)
{
    static const struct {
        int         status;
        const char *body, *cookie;
        bool        good;
    } cases[] = { { 200, "Ok.", "SID=legacy; path=/", true },
                  { 200, "Ok.", NULL, true },
                  { 200, "", SET_COOKIE, true },
                  { 201, "", "SID=created; path=/", true },
                  { 204, "", SET_COOKIE, true },
                  { 299, "", SET_COOKIE, true },
                  { 200, "Fails.", NULL, false },
                  { 200, "Fails.", SET_COOKIE, false },
                  { 401, "", SET_COOKIE, false },
                  { 403, "", SET_COOKIE, false },
                  { 500, "Ok.", SET_COOKIE, false },
                  { 204, "Ok.", NULL, false },
                  { 200, "", NULL, false },
                  { 204, "", "HOME=custom; path=/", true },
                  { 204, "", "SID=; path=/", false },
                  { 204, "", "QBT_SID_18080=; path=/", false },
                  { 204, "", "QBT_SID_18080; path=/", false } };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        setup(QB, false);
        /* A previously stored cookie does not prove this login succeeded. */
        app_text_copy(connection.session, sizeof connection.session, "SID=stale");
        client_request(LOGIN);
        answer(take("/api/v2/auth/login"), cases[i].status, cases[i].body, cases[i].cookie, piece);
        assert(connection.client == QB);
        if (cases[i].good) {
            assert(connection.status == READY);
            standin_request_t request = take("/api/v2/torrents/info");
            assert(!strstr(request.headers, "SID=stale"));
            if (!cases[i].cookie) {
                assert(!strstr(request.headers, "Cookie:"));
            }
        } else {
            bool denied = cases[i].status == 401 || cases[i].status == 403 ||
                          !strcmp(cases[i].body, "Fails.");
            assert(connection.status == (denied ? REFUSED : UNREACHABLE) && !connection.session[0]);
            assert(!standin()->request_count);
        }
    }
}
static void legacy_answer(int piece)
{
    setup(-1, false);
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    answer(take("/api/v2/app/version"), 200, "v4.6.7", NULL, piece);
    answer(take("/api/v2/auth/login"), 200, "Ok.", "SID=legacy; HttpOnly; path=/", piece);
    assert(connection.client == QB && connection.qb5 == 0 && connection.status == READY);
    standin_request_t request = take("/api/v2/torrents/info");
    assert(strstr(request.headers, "Cookie: SID=legacy\n"));
    fixture("qbittorrent", piece);
    torrent_t t = record(0);
    torrent_action(t.id, false);
    answer(take("/api/v2/torrents/pause"), 200, "", NULL, piece);
    take("/api/v2/torrents/info");
    fixture("qbittorrent-paused", piece);
    torrent_action(t.id, true);
    answer(take("/api/v2/torrents/resume"), 204, "", NULL, piece);
    take("/api/v2/torrents/info");
    fixture("qbittorrent-resumed", piece);
    assert(count == 6 && connection.status == READY);
}
int main(void)
{
    const int pieces[] = { 1, 7, 1000 };
    for (int i = 0; i < 3; i++) {
        live_answer(false, pieces[i]);
        live_answer(true, pieces[i]);
        login_answers(pieces[i]);
        legacy_answer(pieces[i]);
    }
    return 0;
}
