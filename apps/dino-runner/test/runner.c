// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../dino_runner.c"
#include "../dino_logic.c"
#include "standin.h"

static int32_t frame_timer_ms(void)
{
    assert((standin_timers() & ~(1u << FRAME_TIMER)) == 0);
    return standin_timer_left(FRAME_TIMER);
}

static void reset_app(void)
{
    standin_reset();
    standin_set("seed", "123");
    standin_load();
    standin_focus();
}

static void test_controls_and_session(void)
{
    reset_app();
    assert(screen == SCREEN_WAITING && frame_timer_ms() == 0);
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_RUNNING &&
           frame_timer_ms() == FRAME_INTERVAL_MS);
    assert(world.score == 0);
    standin_pass(FRAME_INTERVAL_MS);
    app_on_timer(FRAME_TIMER);
    assert(world.frame > 0 && frame_timer_ms() == FRAME_INTERVAL_MS);

    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_PAUSED && world.phase == DINO_PHASE_PAUSED && frame_timer_ms() == 0);
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_RUNNING &&
           frame_timer_ms() == FRAME_INTERVAL_MS);
    app_on_button(BTN_DOWN_KEYDOWN);
    assert(world.player.ducking);
    app_on_button(BTN_DOWN_KEYUP);
    assert(!world.player.ducking);
    app_on_button(BTN_UP_KEYDOWN);
    assert(world.player.jumping);
    app_on_button(BTN_UP_KEYUP);

    dino_world_t before = world;
    standin_leave();
    standin_load();
    standin_focus();
    assert(screen == SCREEN_RUNNING && frame_timer_ms() == FRAME_INTERVAL_MS);
    assert(memcmp(&before, &world, sizeof before) == 0);

    standin_forget_session();
    standin_load();
    standin_focus();
    assert(screen == SCREEN_WAITING && frame_timer_ms() == 0);
}

static void test_records_and_dates(void)
{
    reset_app();
    world.score = 123;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    assert(screen == SCREEN_GAME_OVER && records.count == 1 && records.entries[0].score == 123);
    assert(new_high && records_qualified && frame_timer_ms() == 0);
    standin_pass(1000);
    app_on_timer(FRAME_TIMER);
    assert(screen == SCREEN_GAME_OVER);
    app_on_button(BTN_DOWN_PRESSED);
    assert(screen == SCREEN_RECORDS && records_view == RECORDS_ACCENT);
    app_on_button(BTN_DOWN_PRESSED);
    assert(records_view == RECORDS_TABLE && frame_timer_ms() == 0);
    accent_done = false;
    screen = SCREEN_GAME_OVER;
    open_records();
    assert(records_view == RECORDS_ACCENT);
    standin_pass(HIGH_SCORE_DELAY_MS - 1);
    app_on_timer(FRAME_TIMER);
    assert(records_view == RECORDS_ACCENT);
    standin_pass(1);
    app_on_timer(FRAME_TIMER);
    assert(records_view == RECORDS_TABLE && frame_timer_ms() == 0);

    standin_leave();
    standin_forget_session();
    standin_load();
    standin_focus();
    assert(records.count == 1 && records.entries[0].score == 123);

    dino_records_init(&records);
    records.entries[0].score = 420;
    records.count = 1;
    char line[32];
    format_score(line, sizeof line, 137);
    assert(strcmp(line, "HI 00420  00137") == 0);

    host_local_time_t parts = { .year = 2026, .month = 9, .day = 2, .hour = 12 };
    int64_t           at;
    standin()->zone_offset = 0;
    assert(time_from_local(&parts, &at) == HOST_OK);
    char date[16];
    format_date(date, sizeof date, at);
    assert(strcmp(date, "2026-09-02") == 0);
    format_date(date, sizeof date, 0);
    assert(strcmp(date, "----------") == 0);
}

static void test_refresh_sequence(void)
{
    reset_app();
    app_on_button(BTN_OK_PRESSED);
    for (int i = 1; i <= CLEAN_REDRAW_INTERVAL_MS / FRAME_INTERVAL_MS; i++) {
        world.running_time_us = 0;
        world.obstacle_count = 0;
        standin_pass(FRAME_INTERVAL_MS);
        standin()->redraw_flags = 0;
        app_on_timer(FRAME_TIMER);
        assert(screen == SCREEN_RUNNING);
        if (i < CLEAN_REDRAW_INTERVAL_MS / FRAME_INTERVAL_MS) {
            assert(standin()->redraw_flags == HOST_REDRAW_NO_BLINK);
        } else {
            assert(standin()->redraw_flags == HOST_REDRAW_CLEAN);
        }
    }
}

static void test_cake_settings(void)
{
    reset_app();
    standin_set("debug_cake", "1");
    app_on_button(BTN_OK_PRESSED);
    assert(world.cake_enabled && world.cake_active && world.cake_spawned);

    reset_app();
    host_local_time_t parts = { .year = 2026, .month = 9, .day = 2, .hour = 12 };
    int64_t           at;
    standin()->zone_offset = 0;
    assert(time_from_local(&parts, &at) == HOST_OK);
    standin_clock(at);
    app_on_button(BTN_OK_PRESSED);
    assert(world.cake_enabled && !world.cake_active);

    reset_app();
    standin_set("debug_win", "1");
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.score == DINO_MAX_SCORE - 10);
    world.distance = (int64_t)DINO_MAX_SCORE * 40 * DINO_Q16;
    world.running_time_us = 0;
    dino_world_step(&world);
    assert(world.phase == DINO_PHASE_VICTORY && world.score == DINO_MAX_SCORE);
    finish_run();
    assert(screen == SCREEN_VICTORY && records.entries[0].score == DINO_MAX_SCORE);
}

int main(void)
{
    standin_handlers = (standin_handlers_t){
        .on_load = app_on_load,
        .on_focus = app_on_focus,
        .on_blur = app_on_blur,
        .on_terminate = app_on_terminate,
        .on_button = app_on_button,
        .on_timer = app_on_timer,
        .on_draw = app_on_draw,
    };
    test_controls_and_session();
    test_records_and_dates();
    test_refresh_sequence();
    test_cake_settings();
    puts("dino-runner: controls, sessions, records, dates and debug cake pass");
    return 0;
}
