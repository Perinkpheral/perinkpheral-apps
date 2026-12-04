// SPDX-License-Identifier: MIT
#include <assert.h>
#include <string.h>
#include "../traffic.c"

#define HEADER      "{\"now\":1773480000000,\"total\":"
#define GOOD        "{\"lat\":0,\"lon\":0,\"onGround\":false,\"callsign\":\"TEST1\"}"
#define LONG_NUMBER "123456789012345678901234567890123456789012345678901234567890123456789"
static const host_map_t viewport_at_origin = {
    .w = MAP_W, .h = MAP_H, .m_per_px = 2000, .projection = HOST_MAP_AEQD
};

static const traffic_t *parse(const char *json)
{
    static packed_flight_t storage[FLIGHTS_MAX];
    traffic_begin(&viewport_at_origin, storage);
    for (; *json; json++) {
        traffic_feed(json, 1);
    }
    return traffic_finish();
}

int main(void)
{
    const char mixed[] = HEADER "15,\"ac\":[" GOOD ","
                                "{\"lat\":null,\"lon\":0,\"onGround\":false},"
                                "{\"lat\":0,\"lon\":181,\"onGround\":false},"
                                "{\"lat\":0,\"lon\":0,\"onGround\":\"false\"},"
                                "{\"distanceKm\":\"bad\",\"lat\":0,\"lon\":0,\"onGround\":false},"
                                "{\"lat\":0,\"lon\":0,\"onGround\":false,\"distanceKm\":[]},"
                                "{\"lat\":0,\"lon\":0,\"onGround\":false,\"distanceKm\":501},"
                                "{\"lat\":" LONG_NUMBER ",\"lon\":0,\"onGround\":false},"
                                "null,[{}],{},"
                                "{\"lat\":40,\"lon\":0,\"onGround\":false},"
                                "{\"onGround\":true},"
                                "{\"lat\":0,\"lon\":0,\"onGround\":false,\"distanceKm\":null}," GOOD "]}";
    const traffic_t *flights = parse(mixed);
    assert(flights && flights->count == 3 && !flights->limited);
    assert(flight_decode(flights->flights[1], 2000).distance_km == -1);
    char callsign[CALLSIGN_MAX + 1];
    flight_callsign(flights->flights[2], callsign);
    assert(!strcmp(callsign, "TEST1"));

    flights = parse(HEADER "4,\"ac\":[" GOOD "]}");
    assert(flights && flights->count == 1 && flights->limited);
    flights = parse(HEADER "1,\"ac\":[]}");
    assert(flights && !flights->count && flights->limited);
    assert(!parse(HEADER "1,\"ac\":[false]}"));
    assert(!parse(HEADER "3,\"ac\":[null,[],{\"lat\":5,\"lon\":null,\"onGround\":false}]}"));

    const char ages[] = HEADER
        "3,\"ac\":["
        "{\"ageS\":3601,\"lat\":0,\"lon\":0,\"onGround\":false,\"callsign\":\"OLD\",\"est\":true},"
        "{\"lat\":0,\"lon\":0,\"onGround\":false,\"callsign\":\"LIMIT\",\"ageS\":3600},"
        "{\"lat\":0,\"lon\":0,\"onGround\":false,\"callsign\":\"FRESH\",\"ageS\":3599}]}";
    flights = parse(ages);
    assert(flights && flights->count == 2 && !flights->limited);
    flight_callsign(flights->flights[0], callsign);
    assert(!strcmp(callsign, "LIMIT"));
    flight_callsign(flights->flights[1], callsign);
    assert(!strcmp(callsign, "FRESH"));

    const char *filtered[] = { HEADER "1,\"ac\":[{\"lat\":0,\"lon\":0,\"onGround\":false,\"ageS\":25694}]}",
                               HEADER "1,\"ac\":[{\"lat\":0,\"lon\":0,\"onGround\":true}]}",
                               HEADER "2,\"ac\":[null,{\"lat\":40,\"lon\":0,\"onGround\":false}]}" };
    for (size_t i = 0; i < sizeof filtered / sizeof filtered[0]; i++) {
        flights = parse(filtered[i]);
        assert(flights && !flights->count && !flights->limited);
    }
    assert(!parse(HEADER "2,\"ac\":[{\"lat\":0,\"lon\":0,\"onGround\":false,\"ageS\":-1},"
                         "{\"ageS\":\"bad\",\"lat\":0,\"lon\":0,\"onGround\":false}]}"));

    assert(!parse(HEADER "0,\"ac\":[null]}"));
    assert(!parse(HEADER "1,\"ac\":[" GOOD ",]}"));
    assert(!parse(HEADER "1,\"ac\":[" GOOD "]"));
    assert(!parse(HEADER "0,\"ac\":{}}"));
    assert(!parse(HEADER "0,\"ac\":[],\"ac\":null}"));
    assert(!parse(HEADER LONG_NUMBER ",\"ac\":[]}"));
    assert(!parse(HEADER "1,\"ac\":[" LONG_NUMBER "e]}"));
    assert(!parse("{\"now\":1773480000000,\"ac\":[]}"));
    assert(!parse("{\"total\":0,\"ac\":[]}"));
    return 0;
}
