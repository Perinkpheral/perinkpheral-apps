/* SPDX-License-Identifier: MIT */
#define app_draw_text record_streak
#include "helpers.h"
#undef app_draw_text

extern int32_t app_draw_text(int32_t x, int32_t y, int32_t font, const char *text);
static int32_t streak_font, streak_x, streak_width;
static char    streak_text[16];

int32_t record_streak(int32_t x, int32_t y, int32_t font, const char *text)
{
    int32_t width = app_draw_text(x, y, font, text);
    if (x == 98) {
        app_text_copy(streak_text, sizeof streak_text, text);
        streak_font = font;
        streak_x = x;
        streak_width = width;
        int32_t cap = gfx_font_cap_height(font);
        assert(y + gfx_font_ascent(font) - cap == MARGIN + (HERO_PICTURE - cap) / 2);
    }
    return width;
}

static void delivered(const char *name)
{
    assert(standin()->request_count == 1);
    standin()->request_count = 0;
    answer(200, fixture(name));
}

static void fits(int32_t font)
{
    standin_draw();
    assert(strcmp(streak_text, "1096+") == 0);
    assert(streak_font == (font | HOST_FONT_TABULAR));
    char today[16], week[24];
    number_text(today, sizeof today, calendar_today(&cache.calendar, utc_today()), 2);
    number_text(week, sizeof week, calendar_week(&cache.calendar, utc_today()), 2);
    int32_t w1 = detail_width(week, app_string(STR_THIS_WEEK));
    int32_t w2 = detail_width(today, app_string(STR_TODAY));
    int32_t details_left = gfx_width() - MARGIN - (w1 > w2 ? w1 : w2);
    assert(details_left - streak_x - streak_width >= 24);
}

int main(void)
{
    handlers();
    standin_reset();
    standin_load();
    focus();
    delivered("../../../tests/fixtures/github/long-streak.json");
    delivered("../../../tests/fixtures/github/long-number-previous.json");
    delivered("../../../tests/fixtures/github/plus-previous.json");
    answer(503, 0);
    /* 365 + 365 + 366 known days; the oldest window includes Feb 29 2024. */
    assert(current_streak(utc_today()) == 1096 && cache.history_incomplete);
    fits(HOST_FONT_MEDIUM);
    uint64_t frame = standin()->picture;
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == frame);
    fits(HOST_FONT_MEDIUM);
    /* Wider detail counts require one more step. The whole value still fits. */
    cache.calendar.contributions[cache.calendar.count - 1] = 10000;
    fits(HOST_FONT_TEXT);
    puts("1096+ steps down until the whole streak leaves a 24 px gap, including after restart: ok");
    return 0;
}
