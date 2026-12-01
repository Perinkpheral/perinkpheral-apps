/* SPDX-License-Identifier: MIT */
#include "support.h"

static bool parses(const char *json)
{
    start_stream();
    parse_piece((const uint8_t *)json, (int32_t)strlen(json));
    return stream_finish() && !response.bad_records;
}
int main(void)
{
    setup(QB, false);
    const char *bad[] = { "",
                          "[",
                          "[null]",
                          "[1]",
                          "[[]]",
                          "[{}]",
                          "[true]",
                          "[{},]",
                          "{\"a\":01}",
                          "{\"a\":1.}",
                          "{\"a\":1e+}",
                          "{\"a\":tru}",
                          "{}{}",
                          "{\"a\":\"\\x\"}",
                          "{\"a\":\"\\uD800x\"}",
                          "{\"a\":\"\\uDC00\"}",
                          "{\"a\":\"\xc0\x80\"}" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        assert(!parses(bad[i]));
    }
    assert(parses("[]") && response.envelope_shape && !coming_count);
    assert(parses("{\"unused\": [1e-3, -2.5E+2, null, true, false, \"\\uD83D\\uDE80\"]}"));
    char        body[2048];
    const char *format = "[{\"hash\":\"0000000000000000000000000000000000000001\","
                         "\"name\":\"%s\",\"progress\":6.7e-1,\"amount_left\":1980000000,\"size\":6000000000,"
                         "\"dlspeed\":4200000,"
                         "\"upspeed\":200000,\"eta\":240,\"state\":\"downloading\"}]";
    snprintf(body, sizeof body, format, "a\\uD83D\\uDE80\\\"b");
    assert(parses(body) && incoming_record(0).percent == 6700);
    assert(!strcmp(incoming_record(0).name, "a\xf0\x9f\x9a\x80\"b"));
    char name[200];
    memset(name, 'W', sizeof name - 1);
    name[sizeof name - 1] = 0;
    snprintf(body, sizeof body, format, name);
    assert(parses(body) && strlen(incoming_record(0).name) == 63 && strstr(incoming_record(0).name, "..."));
    int64_t n;
    assert(scaled_number("6.7e-1", 4, &n) && n == 6700);
    assert(scaled_number("32.125", 2, &n) && n == 3213);
    assert(scaled_number("-1", 0, &n) && n == -1);
    assert(scaled_number("1e-100", 4, &n) && n == 0);
    assert(!scaled_number("9223372036854775808", 0, &n));
    assert(!scaled_number("1e100", 0, &n));
    fixture("qbittorrent", 1);
    uint32_t sum = snapshot.header.checksum;
    standin_data(request_tag(LIST), -1, 200, "[null]", 6, 1, STANDIN_WHOLE, 0);
    assert(count == 6 && snapshot.header.checksum == sum);
    app_on_load();
    assert(count == 6 && record(0).percent == 6700);
    return 0;
}
