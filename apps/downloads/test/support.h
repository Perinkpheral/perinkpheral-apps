/* SPDX-License-Identifier: MIT */
#pragma once
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../downloads.c"
#include "standin.h"
#include "due.h"

static inline void set_hash(char id[41], unsigned value)
{
    snprintf(id, 41, "%040x", value);
}
static inline int hash_tail(const char id[41])
{
    unsigned value;
    assert(sscanf(id + 38, "%2x", &value) == 1);
    return (int)value;
}
static inline void setup(int32_t client, bool modern)
{
    standin_reset();
    standin_handlers.on_data = app_on_data;
    standin_handlers.on_draw = app_on_draw;
    standin_set("address", "http://torrent.test:8080");
    standin_set("login", "owner");
    standin_set("password", "pass");
    app_on_load();
    connection.client = client;
    connection.modern = modern;
}
static inline void fixture(const char *name, int32_t piece)
{
    char path[160], body[8192];
    snprintf(path, sizeof path, "../../../tests/fixtures/downloads/%s.json", name);
    FILE *file = fopen(path, "rb");
    assert(file);
    size_t length = fread(body, 1, sizeof body, file);
    assert(!ferror(file) && length < sizeof body);
    fclose(file);
    standin_data(request_tag(LIST), -1, 200, body, (int32_t)length, piece, STANDIN_WHOLE, 0);
}
static inline torrent_t record(int32_t index)
{
    torrent_t t;
    assert(get_record(index, &t));
    return t;
}
static inline torrent_t incoming_record(int32_t index)
{
    torrent_t   t;
    const char *name = snapshot.names[snapshot.slot == 0 ? 1 : 0];
    assert(index >= 0 && index < coming_count);
    assert(file_read(name, (int32_t)strlen(name), HEADER_SIZE + incoming.order[index] * (int32_t)sizeof t, &t,
                     sizeof t) == sizeof t);
    return t;
}
