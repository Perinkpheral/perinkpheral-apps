// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GrakovNe
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "dino_logic.h"
#include "host_api.h"
#include "pictures.h"
#include "strings.h"

#define GAME_TOP            60
#define FRAME_TIMER         0
#define ACCENT_TIMER        1
#define FRAME_INTERVAL_MS   250
#define FRAMES_PER_TICK     15
#define FROZEN_TIMER_MS     3600000
#define GROUND_LINE_Y       (GAME_TOP + DINO_GROUND_Y + DINO_TREX_HEIGHT)
// The horizon tile in pictures/sprites.txt keeps its ground line on this row.
#define HORIZON_LINE_ROW    4
#define HIGH_SCORE_DELAY_MS 5000
#define SESSION_VERSION     2
#define RECORDS_KEY         "records"
#define MARGIN              16

typedef enum {
    SCREEN_WAITING,
    SCREEN_RUNNING,
    SCREEN_PAUSED,
    SCREEN_GAME_OVER,
    SCREEN_RECORDS,
    SCREEN_VICTORY,
} screen_t;

typedef enum {
    RECORDS_TABLE,
    RECORDS_ACCENT,
} records_view_t;

typedef struct {
    int32_t      version;
    dino_world_t world;
    int32_t      screen, records_view, new_record_index;
    int32_t      qualified, new_high, highlight, accent_done;
} dino_session_t;
APP_SESSION_FITS(dino_session_t);

static dino_world_t   world;
static dino_records_t records;
static screen_t       screen;
static records_view_t records_view;
static int32_t        new_record_index;
static bool           records_qualified, new_high, highlight, accent_done;
static bool           records_dirty, restore_failed, storage_error;
static int32_t        down_begin_screen = -1;
static int64_t        accent_since_ms;

static int32_t q16_pixels(int32_t value)
{
    if (value < 0) {
        return (int32_t)-((-value + DINO_Q16 / 2) / DINO_Q16);
    }
    return (int32_t)((value + DINO_Q16 / 2) / DINO_Q16);
}

static bool flag_setting(const char *key)
{
    return app_setting_is(key, "1");
}

static uint32_t run_seed(void)
{
    int32_t seed;
    if (app_setting_number("seed", 0, &seed) && seed != 0) {
        return (uint32_t)seed;
    }
    return (uint32_t)time_uptime_ms() ^ time_boot_id();
}

static bool birthday(void)
{
    host_local_time_t now;
    return time_local(&now) == HOST_OK && now.month == 9 && now.day == 2;
}

static int32_t initial_score(void)
{
    int32_t score;
    if (app_setting_number("debug_score", 0, &score)) {
        return score;
    }
    return flag_setting("debug_win") ? DINO_MAX_SCORE - 10 : 0;
}

static bool records_valid(const dino_records_t *value)
{
    if (value->version != DINO_RECORDS_VERSION || value->count < 0 || value->count > DINO_RECORDS_MAX ||
        value->next_id <= 0) {
        return false;
    }
    for (int32_t i = 0; i < value->count; i++) {
        if (value->entries[i].score < 0 || value->entries[i].score > DINO_MAX_SCORE ||
            value->entries[i].id == 0) {
            return false;
        }
    }
    return true;
}

static void load_records(void)
{
    dino_records_t loaded;
    int32_t        result = app_state_load(RECORDS_KEY, &loaded, sizeof loaded, DINO_RECORDS_VERSION);
    if (result == HOST_OK && records_valid(&loaded)) {
        records = loaded;
        restore_failed = false;
    } else if (result == HOST_ERR_NOT_FOUND) {
        dino_records_init(&records);
        restore_failed = false;
    } else {
        dino_records_init(&records);
        restore_failed = true;
    }
    records_dirty = false;
    storage_error = restore_failed;
}

static bool save_records(void)
{
    if (restore_failed) {
        storage_error = true;
        return false;
    }
    if (!records_dirty) {
        return true;
    }
    if (app_state_save(RECORDS_KEY, &records, sizeof records)) {
        records_dirty = false;
        storage_error = false;
        return true;
    }
    storage_error = true;
    return false;
}

static void schedule_timer(void)
{
    if (screen == SCREEN_WAITING) {
        timer_set(FRAME_TIMER, world.blink_done ? 0 : FRAME_INTERVAL_MS);
        return;
    }
    if (screen != SCREEN_RUNNING) {
        timer_set(FRAME_TIMER, 0);
        return;
    }
    /* A frozen run keeps the frame timer armed at a long delay: the timer set survives unload/focus. */
    timer_set(FRAME_TIMER, world.phase == DINO_PHASE_RUNNING ? FRAME_INTERVAL_MS : FROZEN_TIMER_MS);
}

static bool debug_run(void)
{
    int32_t number;
    return app_setting_number("debug_score", 0, &number) || flag_setting("debug_win") ||
           flag_setting("debug_cake") || flag_setting("debug_duck") ||
           (app_setting_number("seed", 0, &number) && number != 0);
}

static void finish_run(void)
{
    int32_t old_high = records.count ? records.entries[0].score : 0;
    bool    counted = !debug_run() && !restore_failed;
    new_high = counted && world.score > old_high;
    new_record_index = -1;
    if (counted && world.score > 0) {
        new_record_index = dino_records_add(&records, world.score, time_now());
    }
    records_qualified = new_record_index >= 0;
    highlight = records_qualified;
    accent_done = false;
    if (records_qualified) {
        records_dirty = true;
        save_records();
    }
    screen = world.phase == DINO_PHASE_VICTORY ? SCREEN_VICTORY : SCREEN_GAME_OVER;
    schedule_timer();
    screen_redraw(HOST_REDRAW_CLEAN);
}

static void start_game(void)
{
    bool debug_cake = flag_setting("debug_cake");
    dino_world_start(&world, run_seed(), initial_score(), debug_cake || birthday(), debug_cake);
    world.duck_forced = flag_setting("debug_duck");
    screen = SCREEN_RUNNING;
    records_view = RECORDS_TABLE;
    new_record_index = -1;
    records_qualified = new_high = highlight = accent_done = false;
    if (world.phase == DINO_PHASE_VICTORY) {
        finish_run();
        return;
    }
    schedule_timer();
    screen_redraw(HOST_REDRAW_NO_BLINK);
}

static void pause_game(void)
{
    if (screen != SCREEN_RUNNING) {
        return;
    }
    world.phase = DINO_PHASE_PAUSED;
    screen = SCREEN_PAUSED;
    schedule_timer();
    screen_redraw(HOST_REDRAW_CLEAN);
}

static void resume_game(void)
{
    if (screen != SCREEN_PAUSED || world.phase != DINO_PHASE_PAUSED) {
        return;
    }
    world.phase = DINO_PHASE_RUNNING;
    screen = SCREEN_RUNNING;
    schedule_timer();
    screen_redraw(HOST_REDRAW_NO_BLINK);
}

static void show_table(void)
{
    records_view = RECORDS_TABLE;
    accent_done = true;
    timer_set(ACCENT_TIMER, 0);
    schedule_timer();
    screen_redraw(HOST_REDRAW_CLEAN);
}

static void open_records(void)
{
    screen = SCREEN_RECORDS;
    if (new_high && records_qualified && !accent_done) {
        records_view = RECORDS_ACCENT;
        accent_since_ms = time_uptime_ms();
        timer_set(ACCENT_TIMER, HIGH_SCORE_DELAY_MS);
    } else {
        records_view = RECORDS_TABLE;
        accent_done = true;
    }
    schedule_timer();
    screen_redraw(HOST_REDRAW_CLEAN);
}

void app_on_load(void)
{
    load_records();
    dino_world_init(&world, run_seed());
    screen = SCREEN_WAITING;
    records_view = RECORDS_TABLE;
    new_record_index = -1;
    records_qualified = new_high = highlight = accent_done = false;
}

void app_on_focus(void)
{
    dino_session_t saved;
    if (app_session_load(&saved, sizeof saved) && saved.version == SESSION_VERSION &&
        saved.screen >= SCREEN_WAITING && saved.screen <= SCREEN_VICTORY &&
        saved.world.phase >= DINO_PHASE_WAITING && saved.world.phase <= DINO_PHASE_VICTORY &&
        saved.world.obstacle_count >= 0 && saved.world.obstacle_count <= DINO_MAX_OBSTACLES &&
        saved.world.history_count >= 0 && saved.world.history_count <= 2) {
        world = saved.world;
        screen = (screen_t)saved.screen;
        if (screen == SCREEN_RUNNING) {
            /* A run that was going comes back frozen on its last frame; OK moves it again. */
            world.phase = DINO_PHASE_PAUSED;
        }
        records_view = (records_view_t)saved.records_view;
        new_record_index = saved.new_record_index;
        records_qualified = saved.qualified != 0;
        new_high = saved.new_high != 0;
        highlight = saved.highlight != 0;
        accent_done = saved.accent_done != 0;
        if (screen == SCREEN_RECORDS && records_view == RECORDS_ACCENT) {
            timer_set(ACCENT_TIMER, HIGH_SCORE_DELAY_MS);
        }
    } else {
        dino_world_init(&world, run_seed());
        screen = SCREEN_WAITING;
        records_view = RECORDS_TABLE;
        new_record_index = -1;
        records_qualified = new_high = highlight = accent_done = false;
    }
    schedule_timer();
    screen_redraw(screen == SCREEN_RUNNING ? HOST_REDRAW_NO_BLINK : HOST_REDRAW_CLEAN);
}

void app_on_blur(void)
{
    dino_session_t saved = {
        .version = SESSION_VERSION,
        .world = world,
        .screen = screen,
        .records_view = records_view,
        .new_record_index = new_record_index,
        .qualified = records_qualified,
        .new_high = new_high,
        .highlight = highlight,
        .accent_done = accent_done,
    };
    if (!app_session_save(&saved, sizeof saved)) {
        static const char message[] = "Could not save resume state; returning may reset this screen.";
        log_write(HOST_LOG_WARN, message, sizeof message - 1);
    }
    save_records();
}

void app_on_terminate(void)
{
    save_records();
}

void app_on_button(int32_t event)
{
    switch (event) {
    case BTN_UP_KEYDOWN:
        if (screen == SCREEN_WAITING) {
            start_game();
        } else if (screen == SCREEN_RUNNING) {
            dino_player_jump(&world);
        }
        break;
    case BTN_UP_KEYUP:
        if (screen == SCREEN_RUNNING) {
            dino_player_jump_end(&world);
        }
        break;
    case BTN_DOWN_KEYDOWN:
        down_begin_screen = screen;
        if (screen == SCREEN_RUNNING) {
            dino_player_down(&world);
        }
        break;
    case BTN_DOWN_KEYUP:
        if (screen == SCREEN_RUNNING) {
            dino_player_up(&world);
        }
        break;
    case BTN_DOWN_PRESSED:
        if (down_begin_screen != (int32_t)screen) {
            down_begin_screen = -1;
            break;
        }
        down_begin_screen = -1;
        switch (screen) {
        case SCREEN_WAITING:
        case SCREEN_GAME_OVER:
        case SCREEN_VICTORY:
            open_records();
            break;
        case SCREEN_RECORDS:
            if (records_view == RECORDS_ACCENT) {
                show_table();
            }
            break;
        default:
            break;
        }
        break;
    case BTN_OK_PRESSED:
        switch (screen) {
        case SCREEN_WAITING:
        case SCREEN_GAME_OVER:
        case SCREEN_VICTORY:
        case SCREEN_RECORDS:
            start_game();
            break;
        case SCREEN_RUNNING:
            if (world.phase == DINO_PHASE_PAUSED) {
                world.phase = DINO_PHASE_RUNNING;
                schedule_timer();
                screen_redraw(HOST_REDRAW_NO_BLINK);
            } else {
                pause_game();
            }
            break;
        case SCREEN_PAUSED:
            resume_game();
            break;
        }
        break;
    default:
        break;
    }
}

static bool blink_at(int32_t tick)
{
    return tick >= 10 && (tick % 10) < 2;
}

static bool waiting_blinking(void)
{
    return screen == SCREEN_WAITING && !world.blink_done && blink_at(world.waiting_ticks);
}

void app_on_timer(int32_t id)
{
    if (id == ACCENT_TIMER) {
        int64_t elapsed = time_uptime_ms() - accent_since_ms;
        if (screen == SCREEN_RECORDS && records_view == RECORDS_ACCENT) {
            if (elapsed >= HIGH_SCORE_DELAY_MS) {
                show_table();
            } else {
                timer_set(ACCENT_TIMER, HIGH_SCORE_DELAY_MS - elapsed);
            }
        }
        return;
    }
    if (id != FRAME_TIMER) {
        return;
    }
    if (screen == SCREEN_WAITING) {
        int32_t previous = world.waiting_ticks;
        world.waiting_ticks++;
        if (world.waiting_ticks >= 32) {
            world.blink_done = true;
        }
        timer_set(FRAME_TIMER, world.blink_done ? 0 : FRAME_INTERVAL_MS);
        if (blink_at(previous) != blink_at(world.waiting_ticks)) {
            screen_redraw(HOST_REDRAW_NO_BLINK);
        }
        return;
    }
    if (screen != SCREEN_RUNNING) {
        return;
    }
    if (world.phase != DINO_PHASE_RUNNING) {
        timer_set(FRAME_TIMER, FROZEN_TIMER_MS);
        return;
    }
    bool night_before = world.night_active;
    for (int32_t i = 0; i < FRAMES_PER_TICK; i++) {
        dino_world_step(&world);
        if (world.phase != DINO_PHASE_RUNNING) {
            finish_run();
            break;
        }
    }
    schedule_timer();
    if (screen == SCREEN_RUNNING) {
        screen_redraw(world.night_active != night_before ? HOST_REDRAW_CLEAN : HOST_REDRAW_NO_BLINK);
    }
}

static void format_hi(char *buffer, int32_t size)
{
    app_text_t text;
    app_text_start(&text, buffer, size);
    app_text_add(&text, app_string(STR_HI));
    app_text_add(&text, " ");
    app_text_add_padded(&text, records.count ? records.entries[0].score : 0, 5);
}

static void format_current(char *buffer, int32_t size, int32_t score)
{
    app_text_t text;
    app_text_start(&text, buffer, size);
    app_text_add_padded(&text, score, 5);
}

static void draw_score(void)
{
    char line[16];
    format_hi(line, sizeof line);
    app_draw_text(MARGIN, 10, HOST_FONT_SMALL | HOST_FONT_TABULAR, line);
    bool hidden = world.score_flash_frames > 0 && ((world.score_flash_frames / 15) % 2) == 0;
    if (!hidden) {
        format_current(line, sizeof line, world.score);
        app_draw_right(DINO_WIDTH - MARGIN, 10, HOST_FONT_SMALL | HOST_FONT_TABULAR, line);
    }
}

static const uint8_t *obstacle_picture(const dino_obstacle_t *obstacle)
{
    switch ((dino_obstacle_type_t)obstacle->type) {
    case DINO_OBSTACLE_SMALL:
        if (obstacle->size == 2) {
            return PICTURE_CACTUS_SMALL_GROUP2;
        }
        if (obstacle->size == 3) {
            return PICTURE_CACTUS_SMALL_GROUP3;
        }
        return PICTURE_CACTUS_SMALL;
    case DINO_OBSTACLE_LARGE:
        if (obstacle->size == 2) {
            return PICTURE_CACTUS_LARGE_GROUP2;
        }
        if (obstacle->size == 3) {
            return PICTURE_CACTUS_LARGE_GROUP3;
        }
        return PICTURE_CACTUS_LARGE;
    default:
        return obstacle->animation_us < DINO_PTERO_FRAME_US / 2 ? PICTURE_PTERO0 : PICTURE_PTERO1;
    }
}

static void draw_obstacles(void)
{
    for (int32_t i = 0; i < world.obstacle_count; i++) {
        const dino_obstacle_t *obstacle = &world.obstacles[i];
        int32_t                x = (int32_t)(obstacle->x / DINO_Q16);
        gfx_draw_picture(x, GAME_TOP + obstacle->y, obstacle_picture(obstacle), 1);
    }
}

static void draw_dino(void)
{
    int32_t        y = GAME_TOP + DINO_GROUND_Y + q16_pixels(world.player.y);
    const uint8_t *picture;
    if (world.phase == DINO_PHASE_CRASHED) {
        picture = PICTURE_TREX_CRASHED;
    } else if (world.player.ducking) {
        picture = (world.frame / 8) % 2 ? PICTURE_TREX_DUCK1 : PICTURE_TREX_DUCK0;
    } else if (waiting_blinking()) {
        picture = PICTURE_TREX_BLINK;
    } else if (world.player.jumping || screen == SCREEN_WAITING) {
        picture = PICTURE_TREX_JUMP;
    } else {
        picture = (world.frame / 5) % 2 ? PICTURE_TREX_RUN1 : PICTURE_TREX_RUN0;
    }
    gfx_draw_picture(DINO_TREX_X, y, picture, 1);
    if (world.party_hat) {
        int32_t hat_x = DINO_TREX_X + 19, hat_y = y - 12;
        if (world.player.ducking) {
            hat_x = DINO_TREX_X + 36;
            hat_y = y + 6;
        } else if (world.phase == DINO_PHASE_CRASHED) {
            hat_y = y - 10;
        }
        gfx_draw_picture(hat_x, hat_y, PICTURE_HAT, 1);
    }
}

static const uint8_t *const MOON_PICTURES[DINO_MOON_PHASES] = {
    PICTURE_MOON0, PICTURE_MOON1, PICTURE_MOON2, PICTURE_MOON3, PICTURE_MOON4, PICTURE_MOON5, PICTURE_MOON6,
};

static void draw_sky(void)
{
    if (world.night_active) {
        gfx_set_color(HOST_INK);
        gfx_draw_rect(0, 0, DINO_WIDTH, gfx_height(), HOST_RECT_FILLED);
        gfx_set_color(HOST_PAPER);
        gfx_draw_picture(world.moon_x / DINO_Q16, world.moon_y, MOON_PICTURES[world.moon_phase], 1);
        for (int32_t i = 0; i < DINO_MAX_STARS; i++) {
            gfx_draw_picture(world.stars_x[i] / DINO_Q16, world.stars_y[i], PICTURE_STAR, 1);
        }
    }
    for (int32_t i = 0; i < world.cloud_count; i++) {
        gfx_draw_picture(world.clouds_x[i] / DINO_Q16, world.clouds_y[i], PICTURE_CLOUD, 1);
    }
}

static void draw_world(void)
{
    draw_sky();
    int32_t tile_w = PICTURE_HORIZON[0];
    int32_t off = (int32_t)(world.distance / DINO_Q16) % tile_w;
    for (int32_t x = -off; x < DINO_WIDTH; x += tile_w) {
        gfx_draw_picture(x, GROUND_LINE_Y - HORIZON_LINE_ROW, PICTURE_HORIZON, 1);
    }
    draw_obstacles();
    if (world.cake_active) {
        gfx_draw_picture(world.cake_x, GAME_TOP + world.cake_y, PICTURE_CAKE, 1);
    }
    draw_dino();
}

static void draw_centered(int32_t y, int32_t font, const char *text)
{
    app_draw_centered(DINO_WIDTH / 2, y, font, text);
}

static void draw_restart(int32_t y)
{
    gfx_draw_picture((DINO_WIDTH - 36) / 2, y, PICTURE_RESTART, 1);
}

static void draw_game(void)
{
    draw_world();
    if (screen != SCREEN_WAITING) {
        draw_score();
    }
    switch (screen) {
    case SCREEN_WAITING:
        draw_centered(64, HOST_FONT_MEDIUM, app_string(STR_TITLE));
        draw_centered(235, HOST_FONT_SMALL, app_string(STR_START_HINT));
        draw_centered(255, HOST_FONT_SMALL, app_string(STR_RECORDS_HINT));
        break;
    case SCREEN_PAUSED:
        draw_centered(75, HOST_FONT_MEDIUM, app_string(STR_PAUSED));
        draw_centered(250, HOST_FONT_SMALL, app_string(STR_RESUME));
        break;
    case SCREEN_GAME_OVER:
        draw_centered(75, HOST_FONT_MEDIUM, app_string(STR_GAME_OVER));
        draw_restart(120);
        draw_centered(250, HOST_FONT_SMALL, app_string(STR_RESTART));
        break;
    case SCREEN_VICTORY:
        draw_centered(60, HOST_FONT_MEDIUM, app_string(STR_VICTORY));
        draw_centered(100, HOST_FONT_SMALL, app_string(STR_VICTORY_SCORE));
        draw_restart(128);
        draw_centered(250, HOST_FONT_SMALL, app_string(STR_RESTART));
        break;
    default:
        break;
    }
}

static void format_date(char *buffer, int32_t size, int64_t at)
{
    app_text_t text;
    app_text_start(&text, buffer, size);
    host_local_time_t parts;
    if (at == 0 || time_local_at(at, &parts) != HOST_OK) {
        app_text_add(&text, app_string(STR_UNKNOWN_DATE));
        return;
    }
    app_text_add_padded(&text, parts.year, 4);
    app_text_add(&text, "-");
    app_text_add_padded(&text, parts.month, 2);
    app_text_add(&text, "-");
    app_text_add_padded(&text, parts.day, 2);
}

typedef struct {
    int32_t place, score, date;
    int32_t box_x, box_width;
} records_layout_t;

static records_layout_t records_layout(void)
{
    records_layout_t layout;
    int32_t          gap = 24;
    int32_t          place = app_text_width(HOST_FONT_SMALL, "5.");
    int32_t          score = app_text_width(HOST_FONT_SMALL | HOST_FONT_TABULAR, "00000");
    int32_t          date = app_text_width(HOST_FONT_SMALL, "2026-12-20");
    int32_t          unknown = app_text_width(HOST_FONT_SMALL, app_string(STR_UNKNOWN_DATE));
    int32_t          total;
    if (unknown > date) {
        date = unknown;
    }
    total = place + gap + score + gap + date;
    layout.place = (DINO_WIDTH - total) / 2;
    layout.score = layout.place + place + gap;
    layout.date = layout.score + score + gap;
    layout.box_x = layout.place - 8;
    layout.box_width = total + 16;
    return layout;
}

static void draw_record_row(int32_t index, int32_t y, const records_layout_t *layout)
{
    bool filled = index == new_record_index && highlight;
    if (filled) {
        gfx_set_color(HOST_INK);
        gfx_draw_rect(layout->box_x, y - 4, layout->box_width, 26, HOST_RECT_FILLED);
        gfx_set_color(HOST_PAPER);
    } else {
        gfx_set_color(HOST_INK);
    }
    char       place[8], score[16], date[16];
    app_text_t text;
    app_text_start(&text, place, sizeof place);
    app_text_add_number(&text, index + 1);
    app_text_add(&text, ".");
    app_text_start(&text, score, sizeof score);
    if (index < records.count) {
        app_text_add_padded(&text, records.entries[index].score, 5);
        format_date(date, sizeof date, records.entries[index].at);
    } else {
        app_text_add(&text, app_string(STR_DASH));
        app_text_start(&text, date, sizeof date);
        app_text_add(&text, app_string(STR_UNKNOWN_DATE));
    }
    app_draw_text(layout->place, y, HOST_FONT_SMALL, place);
    app_draw_text(layout->score, y, HOST_FONT_SMALL | HOST_FONT_TABULAR, score);
    app_draw_text(layout->date, y, HOST_FONT_SMALL, date);
    gfx_set_color(HOST_INK);
}

static void draw_records(void)
{
    draw_centered(18, HOST_FONT_MEDIUM, app_string(STR_RECORDS));
    if (records_view == RECORDS_ACCENT) {
        draw_centered(78, HOST_FONT_MEDIUM, app_string(STR_NEW_HIGH_SCORE));
        char       score[16];
        app_text_t text;
        app_text_start(&text, score, sizeof score);
        app_text_add_padded(&text, world.score, 5);
        draw_centered(125, HOST_FONT_LARGE | HOST_FONT_TABULAR, score);
        draw_centered(250, HOST_FONT_SMALL, app_string(STR_NEW_GAME));
    } else {
        records_layout_t layout = records_layout();
        app_draw_text(layout.place, 56, HOST_FONT_SMALL, app_string(STR_TABLE_PLACE));
        app_draw_text(layout.score, 56, HOST_FONT_SMALL, app_string(STR_TABLE_SCORE));
        app_draw_text(layout.date, 56, HOST_FONT_SMALL, app_string(STR_TABLE_DATE));
        for (int32_t i = 0; i < DINO_RECORDS_MAX; i++) {
            draw_record_row(i, 82 + i * 32, &layout);
        }
        if (storage_error) {
            draw_centered(242, HOST_FONT_SMALL, app_string(STR_STORAGE_ERROR));
        }
        draw_centered(270, HOST_FONT_SMALL, app_string(STR_NEW_GAME));
    }
}

void app_on_draw(void)
{
    if (screen == SCREEN_RECORDS) {
        draw_records();
    } else {
        draw_game();
    }
}
