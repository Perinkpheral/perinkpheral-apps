/* SPDX-License-Identifier: MIT */
#define app_draw_text record_text
#include "helpers.h"
#undef app_draw_text

extern int32_t app_draw_text(int32_t x, int32_t y, int32_t font, const char *text);
static int32_t streak_font, streak_x, streak_y, streak_width;

int32_t record_text(int32_t x, int32_t y, int32_t font, const char *text)
{
    int32_t width = app_draw_text(x, y, font, text);
    int32_t length = app_text_length(text);
    if ((length == 4 && memcmp(text, "1000", 4) == 0) || (length == 3 && memcmp(text, "999", 3) == 0)) {
        streak_font = font;
        streak_x = x;
        streak_y = y;
        streak_width = width;
    }
    return width;
}

int main(void)
{
    handlers();
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-previous.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-oldest.json"));
    standin_draw();
    /* Feb 21..Nov 16 2024 = 270 days, plus two 365-day collections = 1000.
     * Departure: details start at 256, streak starts at 98. Display's 4 * 42 = 168
     * overlaps; large's 4 * 28 = 112 ends at 210 and leaves 46 px. */
    assert(strstr(standin()->draw_text, "1000\n"));
    assert(streak_font == (HOST_FONT_LARGE | HOST_FONT_TABULAR));
    assert(streak_x == 98 && streak_width == 112);
    assert(256 - streak_x - streak_width == 46);
    assert(streak_y == 32); /* 32 px capitals centred in the 88 px hero at y = 16. */
    /* Three display digits occupy 126 px: 256 - 98 - 126 = 32, so retain display. */
    cache.history_days--;
    standin_draw();
    assert(strstr(standin()->draw_text, "999\n"));
    assert(streak_font == (HOST_FONT_DISPLAY | HOST_FONT_TABULAR));
    assert(streak_width == 126);
    assert(256 - streak_x - streak_width == 32);
    puts("1000-day streak steps down one font size while 999 stays display size: ok");
    return 0;
}
