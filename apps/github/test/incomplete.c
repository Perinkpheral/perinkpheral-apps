/* SPDX-License-Identifier: MIT */
#define app_draw_text record_streak
#include "helpers.h"
#undef app_draw_text

extern int32_t app_draw_text(int32_t x, int32_t y, int32_t font, const char *text);
static int32_t streak_font, streak_width;
static char    streak_text[16];

int32_t record_streak(int32_t x, int32_t y, int32_t font, const char *text)
{
    int32_t width = app_draw_text(x, y, font, text);
    if ((font & ~HOST_FONT_TABULAR) == HOST_FONT_DISPLAY || (font & ~HOST_FONT_TABULAR) == HOST_FONT_LARGE) {
        app_text_copy(streak_text, sizeof streak_text, text);
        streak_font = font;
        streak_width = width;
    }
    return width;
}

static void restored(uint64_t frame)
{
    standin_leave();
    standin_restart();
    standin_load();
    focus();
    assert(standin_draw() == frame);
}

static void failed_first_history(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    uint64_t lower_bound = standin_draw();
    /* Nov 17 2025..Nov 16 2026 = 365 known days. The unreturned older
     * days cannot establish the beginning. The plus is in the same draw call.
     * Four display characters take 168 px; four large ones take 112 px. */
    assert(strstr(standin()->draw_text, "365+\n"));
    assert(strcmp(streak_text, "365+") == 0);
    assert(streak_font == (HOST_FONT_LARGE | HOST_FONT_TABULAR));
    assert(streak_width == 112);
    restored(lower_bound); /* Persist the uncertainty even while a request is pending. */
    assert(standin()->sends == 2);
    answer(503, 0);
    assert(standin_draw() == lower_bound);
    restored(lower_bound);
    assert(standin()->sends == 2);
    /* A late answer for a failed request cannot turn the lower bound exact. */
    answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
    assert(standin_draw() == lower_bound);

    standin_pass(DEFAULT_REFRESH * 1000LL);
    standin_refresh(REFRESH_POLL);
    assert(standin()->sends == 3);
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    assert(standin()->sends == 4);
    assert(standin_draw() == lower_bound);
    answer(200, fixture("../../../tests/fixtures/github/previous-streak.json"));
    uint64_t complete = standin_draw();
    /* Nov 13 is empty; Nov 14..16 adds three days: 365 + 3 = 368 exactly. */
    assert(strstr(standin()->draw_text, "368\n"));
    assert(strcmp(streak_text, "368") == 0);
    assert(streak_font == (HOST_FONT_DISPLAY | HOST_FONT_TABULAR));
    restored(complete);
    assert(standin()->sends == 4);
}

static void failed_later_history(void)
{
    standin_reset();
    standin_load();
    focus();
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-previous.json"));
    uint64_t lower_bound = standin_draw();
    /* Two uninterrupted 365-day windows establish only a 730-day lower bound. */
    assert(strstr(standin()->draw_text, "730+\n"));
    answer(503, 0);
    assert(standin_draw() == lower_bound);
    restored(lower_bound);
    standin_pass(DEFAULT_REFRESH * 1000LL);
    standin_refresh(REFRESH_POLL);
    answer(200, fixture("../../../tests/fixtures/github/long-streak.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-previous.json"));
    answer(200, fixture("../../../tests/fixtures/github/long-number-oldest.json"));
    uint64_t complete = standin_draw();
    /* Feb 21..Nov 16 2024 adds 270 days: 365 + 365 + 270 = 1000. */
    assert(strstr(standin()->draw_text, "1000\n"));
    assert(!strchr(streak_text, '+'));
    restored(complete);
}

int main(void)
{
    handlers();
    failed_first_history();
    failed_later_history();
    puts("Incomplete streaks keep their plus, font and retry across restarts: ok");
    return 0;
}
