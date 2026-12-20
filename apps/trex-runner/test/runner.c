// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../dino_runner.c"
#include "../dino_logic.c"
#include "standin.h"
#include "pilot.h"

static int32_t frame_timer_ms(void)
{
    assert((standin_timers() & ~((1u << FRAME_TIMER) | (1u << TRANSITION_TIMER))) == 0);
    return standin_timer_left(FRAME_TIMER);
}

static void clear_settings(void)
{
    standin_set("seed", NULL);
    standin_set("debug_score", NULL);
    standin_set("debug_cake", NULL);
    standin_set("debug_duck", NULL);
    standin_set("debug_win", NULL);
}

static void reset_app(void)
{
    standin_reset();
    clear_settings();
    standin_set("seed", "123");
    standin_load();
    standin_focus();
}

static void reset_app_plain(void)
{
    standin_reset();
    clear_settings();
    standin_load();
    standin_focus();
}

static void press_down(void)
{
    app_on_button(BTN_DOWN_KEYDOWN);
    app_on_button(BTN_DOWN_KEYUP);
    app_on_button(BTN_DOWN_PRESSED);
}

static void test_controls_and_session(void)
{
    reset_app();
    assert(screen == SCREEN_WAITING && frame_timer_ms() == FRAME_INTERVAL_MS);
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_RUNNING && frame_timer_ms() == 83);
    assert(world.score == 0);
    uint64_t first_picture = standin_draw();
    standin()->redraw_flags = 0;
    app_on_button(BTN_UP_KEYDOWN);
    app_on_button(BTN_UP_KEYUP);
    app_on_button(BTN_DOWN_KEYDOWN);
    app_on_button(BTN_DOWN_KEYUP);
    assert(standin()->redraw_flags == 0);
    standin_pass(frame_timer_ms());
    app_on_timer(FRAME_TIMER);
    assert(world.frame == FRAMES_PER_TICK && frame_timer_ms() == 83);
    assert(standin_draw() == first_picture);
    assert(standin()->redraw_flags == 0);

    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_PAUSED && world.phase == DINO_PHASE_PAUSED && frame_timer_ms() == 0);
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_RUNNING && frame_timer_ms() == 83);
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
    assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_PAUSED);
    assert(world.score == before.score && world.frame == before.frame &&
           world.obstacle_count == before.obstacle_count);
    assert(standin_timer_left(FRAME_TIMER) == FROZEN_TIMER_MS);
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_RUNNING && frame_timer_ms() == 83);

    standin_forget_session();
    standin_load();
    standin_focus();
    assert(screen == SCREEN_WAITING && frame_timer_ms() == FRAME_INTERVAL_MS);
}

static void test_waiting_blink(void)
{
    reset_app();
    assert(frame_timer_ms() == FRAME_INTERVAL_MS);
    for (int32_t t = 1; t <= 32; t++) {
        standin()->redraw_flags = 0;
        standin_pass(FRAME_INTERVAL_MS);
        app_on_timer(FRAME_TIMER);
        bool change = t == 10 || t == 12 || t == 20 || t == 22 || t == 30 || t == 32;
        assert(standin()->redraw_flags == (change ? HOST_REDRAW_NO_BLINK : 0));
        assert(world.waiting_ticks == t);
        assert(frame_timer_ms() == (t < 32 ? FRAME_INTERVAL_MS : 0));
    }
    assert(world.blink_done && frame_timer_ms() == 0);
}

static void test_down_pressed_guard(void)
{
    reset_app_plain();
    app_on_button(BTN_OK_PRESSED);
    app_on_button(BTN_DOWN_KEYDOWN);
    world.score = 42;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    assert(screen == SCREEN_GAME_OVER);
    app_on_button(BTN_DOWN_KEYUP);
    app_on_button(BTN_DOWN_PRESSED);
    assert(screen == SCREEN_GAME_OVER);
    press_down();
    assert(screen == SCREEN_RECORDS);
}

static void test_records_and_dates(void)
{
    reset_app_plain();
    world.score = 123;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    assert(screen == SCREEN_GAME_OVER && records.count == 1 && records.entries[0].score == 123);
    assert(new_high && records_qualified && frame_timer_ms() == 0);
    assert(standin_timer_left(TRANSITION_TIMER) == TRANSITION_DELAY_MS);
    standin_pass(1000);
    standin_timer(TRANSITION_TIMER);
    assert(screen == SCREEN_GAME_OVER);
    standin_pass(TRANSITION_DELAY_MS - 1000);
    standin_timer(TRANSITION_TIMER);
    assert(screen == SCREEN_RECORDS && records_view == RECORDS_ACCENT);
    standin_draw();
    assert(strstr(standin()->draw_text, "NEW HIGH SCORE") != NULL);
    assert(strstr(standin()->draw_text, "00123") != NULL);
    assert(strstr(standin()->draw_text, "DOWN: TABLE") != NULL);
    assert(strstr(standin()->draw_text, "OK: NEW GAME") != NULL);
    assert(strstr(standin()->draw_text, "RECORDS") == NULL);
    press_down();
    assert(records_view == RECORDS_TABLE && frame_timer_ms() == 0);
    standin_draw();
    assert(strstr(standin()->draw_text, "RECORDS") != NULL);
    assert(strstr(standin()->draw_text, "DOWN: TABLE") == NULL);
    app_on_button(BTN_OK_PRESSED);
    world.score = 150;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    press_down();
    assert(records_view == RECORDS_ACCENT);
    standin_pass(TRANSITION_DELAY_MS - 1);
    app_on_timer(TRANSITION_TIMER);
    assert(records_view == RECORDS_ACCENT);
    standin_pass(1);
    app_on_timer(TRANSITION_TIMER);
    assert(records_view == RECORDS_TABLE && frame_timer_ms() == 0);

    standin_leave();
    standin_forget_session();
    standin_load();
    standin_focus();
    assert(records.count == 2 && records.entries[0].score == 150);
    app_on_button(BTN_OK_PRESSED);
    world.score = 123;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    standin_pass(TRANSITION_DELAY_MS);
    standin_timer(TRANSITION_TIMER);
    assert(screen == SCREEN_RECORDS && records_view == RECORDS_TABLE);
    assert(!new_high && highlight && new_record_index == 2);
    assert(standin_timer_left(TRANSITION_TIMER) == 0);

    app_on_button(BTN_OK_PRESSED);
    world.score = 400;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    app_on_button(BTN_OK_PRESSED);
    assert(standin_timer_left(TRANSITION_TIMER) == 0);
    app_on_timer(TRANSITION_TIMER);
    assert(screen == SCREEN_RUNNING);

    dino_records_init(&records);
    records.entries[0].score = 420;
    records.count = 1;
    char line[16];
    format_hi(line, sizeof line);
    assert(strcmp(line, "HI 00420") == 0);
    format_current(line, sizeof line, 137);
    assert(strcmp(line, "00137") == 0);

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
    int32_t elapsed = 0;
    for (int i = 1; i <= 120; i++) {
        world.running_time_us = 0;
        world.obstacle_count = 0;
        elapsed += frame_timer_ms();
        standin_pass(frame_timer_ms());
        standin()->redraw_flags = 0;
        app_on_timer(FRAME_TIMER);
        assert(screen == SCREEN_RUNNING);
        assert(standin()->redraw_flags == (i % 3 == 0 ? HOST_REDRAW_NO_BLINK : 0));
        if (i % 3 == 0) {
            assert(elapsed == i / 3 * FRAME_INTERVAL_MS);
        }
    }
    world.distance = (int64_t)(DINO_NIGHT_SCORE - 1) * 40 * DINO_Q16;
    for (int i = 0; i < 3; i++) {
        app_on_timer(FRAME_TIMER);
    }
    assert(world.night_active && standin()->redraw_flags == HOST_REDRAW_NO_BLINK);
    standin()->redraw_flags = 0;
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_PAUSED && standin()->redraw_flags == HOST_REDRAW_CLEAN);
}

static void test_interrupted_input(void)
{
    reset_app();
    app_on_button(BTN_OK_PRESSED);
    app_on_button(BTN_DOWN_KEYDOWN);
    app_on_button(BTN_OK_PRESSED);
    app_on_button(BTN_DOWN_KEYUP);
    app_on_button(BTN_OK_PRESSED);
    assert(!world.player.down_held && !world.player.ducking);
    app_on_button(BTN_DOWN_KEYDOWN);
    standin_leave();
    standin_load();
    standin_focus();
    app_on_button(BTN_OK_PRESSED);
    app_on_button(BTN_UP_KEYDOWN);
    assert(!world.player.down_held && world.player.jumping);
    world.score = 102;
    world.score_flash_frames = 10;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    standin_draw();
    assert(strstr(standin()->draw_text, "00102") != NULL);
}

static void test_long_runs(void)
{
    reset_app();
    for (int seed = 1; seed <= 1000; seed++) {
        char value[12];
        snprintf(value, sizeof value, "%d", seed);
        standin_set("seed", value);
        start_game();
        assert(world.random_state == (uint32_t)seed);
        while (world.score < 500 && world.frame < 4000) {
            tap_before_obstacle();
            standin_pass(frame_timer_ms());
            app_on_timer(FRAME_TIMER);
            assert(screen == SCREEN_RUNNING && world.phase == DINO_PHASE_RUNNING);
        }
        assert(world.score >= 500);
    }
}

static void test_debug_runs_keep_no_records(void)
{
    reset_app_plain();
    standin_set("debug_score", "500");
    app_on_button(BTN_OK_PRESSED);
    assert(world.score == 500);
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    assert(screen == SCREEN_GAME_OVER && records.count == 0);
    assert(!records_qualified && !new_high);

    reset_app_plain();
    standin_set("debug_cake", "1");
    app_on_button(BTN_OK_PRESSED);
    world.score = 90;
    world.phase = DINO_PHASE_CRASHED;
    finish_run();
    assert(records.count == 0);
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
    standin_set("debug_duck", "1");
    app_on_button(BTN_OK_PRESSED);
    assert(world.duck_forced);
    dino_world_step(&world);
    assert(world.player.ducking);

    reset_app();
    standin_set("debug_win", "1");
    app_on_button(BTN_OK_PRESSED);
    assert(screen == SCREEN_RUNNING && world.score == DINO_MAX_SCORE - 10);
    world.distance = (int64_t)DINO_MAX_SCORE * 40 * DINO_Q16;
    world.running_time_us = 0;
    dino_world_step(&world);
    assert(world.phase == DINO_PHASE_VICTORY && world.score == DINO_MAX_SCORE);
    finish_run();
    assert(screen == SCREEN_VICTORY && records.count == 0);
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
    test_waiting_blink();
    test_down_pressed_guard();
    test_records_and_dates();
    test_refresh_sequence();
    test_interrupted_input();
    test_long_runs();
    test_debug_runs_keep_no_records();
    test_cake_settings();
    puts("trex-runner: controls, sessions, records, dates and debug cake pass");
    return 0;
}
