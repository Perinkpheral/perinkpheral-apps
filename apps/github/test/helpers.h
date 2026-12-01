/* SPDX-License-Identifier: MIT */
#pragma once
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../calendar_data.c"
#include "../github.c"
#include "standin.h"

static char           body[100000];
static inline int32_t fixture(const char *name)
{
    FILE *input = fopen(name, "rb");
    assert(input != NULL);
    size_t length = fread(body, 1, sizeof body, input);
    assert(!ferror(input) && feof(input));
    fclose(input);
    return (int32_t)length;
}
static inline void handlers(void)
{
    standin_handlers = (standin_handlers_t){ .on_load = app_on_load,
                                             .on_focus = app_on_focus,
                                             .on_terminate = app_on_terminate,
                                             .on_settings = app_on_settings,
                                             .on_data = app_on_data,
                                             .on_draw = app_on_draw,
                                             .on_timer = app_on_timer,
                                             .on_intent = app_on_intent,
                                             .on_button = app_on_button };
}
/* The pace is Perinkpheral OS's: a test says when the refresh poll is due. */
#define DEFAULT_REFRESH (6 * 3600)
/* Takes the screen. Perinkpheral OS asks the refresh poll of a new installation once; later
 * visits ask nothing, and a test that wants a refresh says so with standin_refresh(). */
static inline void focus(void)
{
    standin_focus();
    if (standin()->sends == 0) {
        standin_refresh(REFRESH_POLL);
    }
}
/* The tag of the answer the application waits for: the year's calendar, or older history. */
static inline int32_t answer_tag(void)
{
    return cache.history_to != 0 ? HISTORY_TAG : pace.tag;
}
static inline void answer(int32_t status, int32_t length)
{
    standin_data(answer_tag(), -1, status, body, length, 7, STANDIN_WHOLE, 0);
}
