/* SPDX-License-Identifier: MIT */
/* A deterministic mock server's state, isolated from the production application.
 * Add a mock-only query so static simulator responses can model authentication,
 * pause/resume and a later completion without a real server or socket of our own. */
#include "host_api.h"
static int32_t scenario_send(int32_t tag, int32_t method, const char *url, int32_t url_length,
                             const char *headers, int32_t headers_length, const void *body,
                             int32_t body_length);
#define http_send scenario_send
#include "production.h"
#undef http_send

static int32_t list_round, phase;
static bool    daemon_connected;
static int32_t scenario_send(int32_t tag, int32_t method, const char *url, int32_t url_length,
                             const char *headers, int32_t headers_length, const void *body,
                             int32_t body_length)
{
    (void)url_length;
    int32_t                  operation = tag - request_tag(0);
    static const char *const operations[] = { "probe",  "login", "list",    "pause",
                                              "resume", "hosts", "connect", "connected" };
    char                     changed[600];
    app_text_t               text;
    app_text_start(&text, changed, sizeof changed);
    app_text_add(&text, url);
    app_text_add(&text, "?fixture=");
    app_text_add(&text, operations[operation]);
    if (operation == PROBE && connection.client == TRANSMISSION && connection.session[0]) {
        app_text_add(&text, "-session");
        if (!connection.modern && app_setting_is("fixture_modern", "1")) {
            app_text_add(&text, "-legacy");
        }
    }
    if (operation == PROBE && app_setting_is("fixture_basic", "1")) {
        bool authenticated = false;
        for (const char *at = headers; *at; at++) {
            authenticated |= app_text_starts(at, "Authorization: Basic bGFiOnBhc3M=\n");
        }
        app_text_add(&text, authenticated ? "-auth" : "-no-auth");
    }
    if (operation == PAUSE) {
        phase = 1;
    } else if (operation == RESUME) {
        phase = 2;
    } else if (operation == CONNECT) {
        daemon_connected = true;
    } else if (operation == LIST) {
        if (connection.client == DELUGE && !daemon_connected) {
            app_text_add(&text, "-disconnected");
        } else if (connection.client == TRANSMISSION && !connection.modern &&
                   app_setting_is("fixture_modern", "1")) {
            app_text_add(&text, "-legacy");
        } else {
            if (++list_round >= 4) {
                phase = 3;
            }
            app_text_add(&text, "-");
            app_text_add_number(&text, phase);
        }
    }
    return http_send(tag, method, changed, app_text_length(changed), headers, headers_length, body,
                     body_length);
}
