// SPDX-License-Identifier: MIT AND BSD-3-Clause
// Copyright (c) 2026 GrakovNe
// Copyright (c) 2014 The Chromium Authors. All rights reserved.
// Mechanics and hitboxes are ported from arnellebalane/trex-runner (BSD-3-Clause).
#include "dino_logic.h"

#define DINO_SMALL_WIDTH         17
#define DINO_SMALL_HEIGHT        35
#define DINO_LARGE_WIDTH         25
#define DINO_LARGE_HEIGHT        50
#define DINO_PTERO_WIDTH         46
#define DINO_PTERO_HEIGHT        40
#define DINO_CAKE_WIDTH          24
#define DINO_CAKE_HEIGHT         24
#define DINO_MAX_GAP_NUMERATOR   3
#define DINO_MAX_GAP_DENOMINATOR 2
#define DINO_GAP_COEFFICIENT_NUM 3
#define DINO_GAP_COEFFICIENT_DEN 5
#define DINO_SCORE_NUM           25
#define DINO_SCORE_DEN           1000
#define DINO_RANDOM_FALLBACK     0x6d2b79f5u

static const dino_rect_t SMALL_BOXES[] = {
    { 0, 7, 5, 27 },
    { 4, 0, 6, 34 },
    { 10, 4, 7, 14 },
};
static const dino_rect_t LARGE_BOXES[] = {
    { 0, 12, 7, 38 },
    { 8, 0, 7, 49 },
    { 13, 10, 10, 38 },
};
static const dino_rect_t PTERO_BOXES[] = {
    { 15, 15, 16, 5 }, { 18, 21, 24, 6 }, { 2, 14, 4, 3 }, { 6, 10, 4, 7 }, { 10, 8, 6, 9 },
};
static const dino_rect_t RUNNING_BOXES[] = {
    { 22, 0, 17, 16 }, { 1, 18, 30, 9 }, { 10, 35, 14, 8 },
    { 1, 24, 29, 5 },  { 5, 30, 21, 4 }, { 9, 34, 15, 4 },
};
static const dino_rect_t DUCKING_BOXES[] = { { 1, 18, 55, 25 } };

static int32_t rounded_q16(int64_t value)
{
    if (value < 0) {
        return (int32_t)-((-value + DINO_Q16 / 2) / DINO_Q16);
    }
    return (int32_t)((value + DINO_Q16 / 2) / DINO_Q16);
}

static int32_t pixels_from_q16(int32_t value)
{
    return value / DINO_Q16;
}

static int32_t random_range(dino_world_t *world, int32_t minimum, int32_t maximum)
{
    uint32_t span = (uint32_t)(maximum - minimum + 1);
    return minimum + (int32_t)(dino_random(world) % span);
}

uint32_t dino_random(dino_world_t *world)
{
    uint32_t value = world->random_state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    world->random_state = value ? value : DINO_RANDOM_FALLBACK;
    return world->random_state;
}

static void clear_world(dino_world_t *world, uint32_t seed)
{
    world->phase = DINO_PHASE_WAITING;
    world->player = (dino_player_t){ 0 };
    world->obstacle_count = 0;
    world->history_count = 0;
    world->history[0] = world->history[1] = -1;
    world->speed = DINO_SPEED_INITIAL;
    world->score = 0;
    world->distance = 0;
    world->running_time_us = 0;
    world->random_state = seed ? seed : DINO_RANDOM_FALLBACK;
    world->frame = 0;
    world->cake_enabled = false;
    world->cake_spawned = false;
    world->cake_active = false;
    world->party_hat = false;
    world->cake_x = world->cake_y = 0;
    world->duck_forced = false;
    world->cloud_count = 1;
    world->clouds_x[0] = 340 * DINO_Q16;
    world->clouds_y[0] = 40;
    world->cloud_gap = 250;
    world->night_active = false;
    world->night_frames = 0;
    world->night_next_score = DINO_NIGHT_SCORE;
    world->moon_phase = 0;
    world->moon_x = world->moon_y = 0;
    world->stars_x[0] = world->stars_x[1] = 0;
    world->stars_y[0] = world->stars_y[1] = 0;
    world->score_flash_frames = 0;
    world->waiting_ticks = 0;
    world->blink_done = false;
    for (int32_t i = 0; i < DINO_MAX_OBSTACLES; i++) {
        world->obstacles[i] = (dino_obstacle_t){ 0 };
    }
}

void dino_world_init(dino_world_t *world, uint32_t seed)
{
    clear_world(world, seed);
}

static void spawn_cake(dino_world_t *world, int32_t x)
{
    world->cake_spawned = true;
    world->cake_active = true;
    world->cake_x = x;
    world->cake_y = DINO_GROUND_Y + DINO_TREX_HEIGHT - DINO_CAKE_HEIGHT;
}

void dino_world_start(dino_world_t *world, uint32_t seed, int32_t initial_score, bool cake_enabled,
                      bool cake_immediate)
{
    clear_world(world, seed);
    if (initial_score < 0) {
        initial_score = 0;
    }
    if (initial_score > DINO_MAX_SCORE) {
        initial_score = DINO_MAX_SCORE;
    }
    world->score = initial_score;
    world->distance = (int64_t)initial_score * 40 * DINO_Q16;
    world->cake_enabled = cake_enabled;
    world->phase = initial_score == DINO_MAX_SCORE ? DINO_PHASE_VICTORY : DINO_PHASE_RUNNING;
    if (cake_enabled && cake_immediate) {
        spawn_cake(world, 250);
    }
}

void dino_player_jump(dino_world_t *world)
{
    dino_player_t *player = &world->player;
    if (world->phase != DINO_PHASE_RUNNING || player->jumping || player->ducking) {
        return;
    }
    player->jumping = true;
    player->reached_min_height = false;
    player->speed_drop = false;
    player->jump_velocity = -(10 * DINO_Q16) - world->speed / 10;
}

void dino_player_jump_end(dino_world_t *world)
{
    dino_player_t *player = &world->player;
    if (player->reached_min_height && player->jump_velocity < DINO_DROP_VELOCITY) {
        player->jump_velocity = DINO_DROP_VELOCITY;
    }
}

void dino_player_down(dino_world_t *world)
{
    dino_player_t *player = &world->player;
    if (world->phase != DINO_PHASE_RUNNING) {
        return;
    }
    player->down_held = true;
    if (player->jumping) {
        player->speed_drop = true;
        player->jump_velocity = DINO_Q16;
    } else if (!player->ducking) {
        player->ducking = true;
    }
}

void dino_player_up(dino_world_t *world)
{
    dino_player_t *player = &world->player;
    player->down_held = false;
    player->speed_drop = false;
    player->ducking = false;
}

static void update_jump(dino_world_t *world)
{
    dino_player_t *player = &world->player;
    int32_t        velocity = player->speed_drop ? player->jump_velocity * 3 : player->jump_velocity;
    player->y += (int64_t)rounded_q16(velocity) * DINO_Q16;
    player->jump_velocity += DINO_GRAVITY;
    if (player->y < DINO_MIN_JUMP_HEIGHT || player->speed_drop) {
        player->reached_min_height = true;
    }
    if (player->y < DINO_JUMP_END_HEIGHT || player->speed_drop) {
        dino_player_jump_end(world);
    }
    if (player->y > 0) {
        player->y = 0;
        player->jump_velocity = 0;
        player->jumping = false;
        player->reached_min_height = false;
        player->speed_drop = false;
        player->ducking = player->down_held;
    }
}

static int32_t type_width(dino_obstacle_type_t type)
{
    switch (type) {
    case DINO_OBSTACLE_SMALL:
        return DINO_SMALL_WIDTH;
    case DINO_OBSTACLE_LARGE:
        return DINO_LARGE_WIDTH;
    default:
        return DINO_PTERO_WIDTH;
    }
}

static int32_t type_height(dino_obstacle_type_t type)
{
    switch (type) {
    case DINO_OBSTACLE_SMALL:
        return DINO_SMALL_HEIGHT;
    case DINO_OBSTACLE_LARGE:
        return DINO_LARGE_HEIGHT;
    default:
        return DINO_PTERO_HEIGHT;
    }
}

static int32_t type_min_gap(dino_obstacle_type_t type)
{
    return type == DINO_OBSTACLE_PTERO ? 150 : 120;
}

static int32_t type_multiple_speed(dino_obstacle_type_t type)
{
    switch (type) {
    case DINO_OBSTACLE_SMALL:
        return 3;
    case DINO_OBSTACLE_LARGE:
        return 5;
    default:
        return 999;
    }
}

static bool duplicate_obstacle(const dino_world_t *world, dino_obstacle_type_t type)
{
    int32_t count = 0;
    for (int32_t i = 0; i < world->history_count; i++) {
        count = world->history[i] == (int32_t)type ? count + 1 : 0;
    }
    return count >= 2;
}

static void remember_obstacle(dino_world_t *world, dino_obstacle_type_t type)
{
    if (world->history_count == 2) {
        world->history[0] = world->history[1];
        world->history_count = 1;
    }
    world->history[world->history_count++] = type;
}

static int32_t obstacle_gap(dino_world_t *world, dino_obstacle_type_t type, int32_t width)
{
    int32_t minimum = rounded_q16((int64_t)width * world->speed + (int64_t)type_min_gap(type) *
                                                                      DINO_GAP_COEFFICIENT_NUM * DINO_Q16 /
                                                                      DINO_GAP_COEFFICIENT_DEN);
    int32_t maximum = (minimum * DINO_MAX_GAP_NUMERATOR + DINO_MAX_GAP_DENOMINATOR / 2) /
                      DINO_MAX_GAP_DENOMINATOR;
    return random_range(world, minimum, maximum);
}

static bool add_obstacle(dino_world_t *world, dino_obstacle_type_t type)
{
    if (world->obstacle_count >= DINO_MAX_OBSTACLES || duplicate_obstacle(world, type) ||
        (type == DINO_OBSTACLE_PTERO && world->speed < (6 * DINO_Q16 + DINO_Q16 / 2))) {
        return false;
    }
    int32_t size = random_range(world, 1, 3);
    if (size > 1 && world->speed < type_multiple_speed(type) * DINO_Q16) {
        size = 1;
    }
    dino_obstacle_t *obstacle = &world->obstacles[world->obstacle_count];
    *obstacle = (dino_obstacle_t){ 0 };
    obstacle->type = (uint8_t)type;
    obstacle->size = (uint8_t)size;
    obstacle->width = type_width(type) * size;
    obstacle->height = type_height(type);
    obstacle->x = (DINO_WIDTH + type_width(type)) * DINO_Q16;
    obstacle->y = type == DINO_OBSTACLE_PTERO   ? (int32_t[]){ 100, 75, 50 }[random_range(world, 0, 2)]
                  : type == DINO_OBSTACLE_SMALL ? 105
                                                : 90;
    obstacle->gap = obstacle_gap(world, type, obstacle->width) * DINO_Q16;
    if (type == DINO_OBSTACLE_PTERO) {
        obstacle->speed_offset = (int32_t)(dino_random(world) & 1 ? 52429 : -52429);
    }
    world->obstacle_count++;
    remember_obstacle(world, type);
    return true;
}

static bool add_new_obstacle(dino_world_t *world)
{
    for (int32_t attempt = 0; attempt < 16; attempt++) {
        dino_obstacle_type_t type = (dino_obstacle_type_t)random_range(world, 0, 2);
        if (add_obstacle(world, type)) {
            return true;
        }
    }
    return add_obstacle(world, DINO_OBSTACLE_SMALL);
}

static void move_obstacles(dino_world_t *world)
{
    int32_t kept = 0;
    for (int32_t i = 0; i < world->obstacle_count; i++) {
        dino_obstacle_t obstacle = world->obstacles[i];
        int32_t         movement = (world->speed + obstacle.speed_offset) / DINO_Q16;
        obstacle.x -= movement * DINO_Q16;
        obstacle.animation_us += DINO_FRAME_US;
        if (obstacle.type == DINO_OBSTACLE_PTERO && obstacle.animation_us >= DINO_PTERO_FRAME_US) {
            obstacle.animation_us -= DINO_PTERO_FRAME_US;
        }
        if (obstacle.x + obstacle.width * DINO_Q16 >= 0) {
            world->obstacles[kept++] = obstacle;
        }
    }
    world->obstacle_count = kept;
    if (kept == 0) {
        add_new_obstacle(world);
        return;
    }
    dino_obstacle_t *last = &world->obstacles[kept - 1];
    int64_t          following_at = last->x + (last->width + pixels_from_q16(last->gap)) * DINO_Q16;
    if (!last->following_created && following_at < DINO_WIDTH * DINO_Q16) {
        last->following_created = add_new_obstacle(world);
    }
}

static bool overlaps(dino_rect_t a, dino_rect_t b)
{
    return a.x < b.x + b.width && a.x + a.width > b.x && a.y < b.y + b.height && a.y + a.height > b.y;
}

static dino_rect_t player_outer(const dino_world_t *world)
{
    dino_player_t player = world->player;
    int32_t       width = player.ducking ? 59 : 44;
    return (dino_rect_t){ DINO_TREX_X + 1, DINO_GROUND_Y + rounded_q16(player.y) + 1, width - 2, 45 };
}

static dino_rect_t obstacle_outer(const dino_obstacle_t *obstacle)
{
    return (dino_rect_t){ pixels_from_q16(obstacle->x) + 1, obstacle->y + 1, obstacle->width - 2,
                          obstacle->height - 2 };
}

static bool obstacle_hits(const dino_world_t *world, const dino_obstacle_t *obstacle)
{
    dino_rect_t player = player_outer(world), outer = obstacle_outer(obstacle);
    if (!overlaps(player, outer)) {
        return false;
    }
    const dino_rect_t *boxes;
    int32_t            count;
    switch ((dino_obstacle_type_t)obstacle->type) {
    case DINO_OBSTACLE_SMALL:
        boxes = SMALL_BOXES;
        count = 3;
        break;
    case DINO_OBSTACLE_LARGE:
        boxes = LARGE_BOXES;
        count = 3;
        break;
    default:
        boxes = PTERO_BOXES;
        count = 5;
        break;
    }
    dino_rect_t        player_boxes[6];
    const dino_rect_t *player_config = world->player.ducking ? DUCKING_BOXES : RUNNING_BOXES;
    int32_t            player_count = world->player.ducking ? 1 : 6;
    for (int32_t i = 0; i < player_count; i++) {
        player_boxes[i] = (dino_rect_t){ player.x + player_config[i].x, player.y + player_config[i].y,
                                         player_config[i].width, player_config[i].height };
    }
    for (int32_t i = 0; i < count; i++) {
        dino_rect_t box = boxes[i];
        if (obstacle->size > 1 && i == 1) {
            box.width = obstacle->width - boxes[0].width - boxes[2].width;
        }
        if (obstacle->size > 1 && i == 2) {
            box.x = obstacle->width - box.width;
        }
        dino_rect_t adjusted = { outer.x + box.x, outer.y + box.y, box.width, box.height };
        for (int32_t p = 0; p < player_count; p++) {
            if (overlaps(player_boxes[p], adjusted)) {
                return true;
            }
        }
    }
    return false;
}

bool dino_world_collision(const dino_world_t *world)
{
    for (int32_t i = 0; i < world->obstacle_count; i++) {
        if (obstacle_hits(world, &world->obstacles[i])) {
            return true;
        }
    }
    return false;
}

int32_t dino_score_for_distance(int64_t distance)
{
    if (distance <= 0) {
        return 0;
    }
    int64_t pixels = (distance + DINO_Q16 / 2) / DINO_Q16;
    return (int32_t)((pixels * DINO_SCORE_NUM + DINO_SCORE_DEN / 2) / DINO_SCORE_DEN);
}

static void move_cake(dino_world_t *world)
{
    if (!world->cake_active) {
        return;
    }
    world->cake_x -= world->speed / DINO_Q16;
    dino_rect_t cake = { world->cake_x, world->cake_y, DINO_CAKE_WIDTH, DINO_CAKE_HEIGHT };
    if (overlaps(player_outer(world), cake)) {
        world->cake_active = false;
        world->party_hat = true;
    } else if (world->cake_x + DINO_CAKE_WIDTH < 0) {
        world->cake_active = false;
    }
}

static void update_sky(dino_world_t *world)
{
    int32_t cloud_speed = world->speed / DINO_CLOUD_DIV;
    int32_t kept = 0;
    for (int32_t i = 0; i < world->cloud_count; i++) {
        int32_t x = world->clouds_x[i] - cloud_speed;
        if (x + DINO_CLOUD_WIDTH * DINO_Q16 >= 0) {
            world->clouds_x[kept] = x;
            world->clouds_y[kept] = world->clouds_y[i];
            kept++;
        }
    }
    world->cloud_count = kept;
    if (world->cloud_count < DINO_MAX_CLOUDS) {
        int32_t rightmost = world->cloud_count ? world->clouds_x[world->cloud_count - 1] : 0;
        if (rightmost <= (DINO_WIDTH - world->cloud_gap) * DINO_Q16) {
            world->clouds_x[world->cloud_count] = DINO_WIDTH * DINO_Q16;
            world->clouds_y[world->cloud_count] = 30 + random_range(world, 0, 45);
            world->cloud_count++;
            world->cloud_gap = random_range(world, DINO_CLOUD_GAP_MIN, DINO_CLOUD_GAP_MAX);
        }
    }
    if (world->night_active) {
        world->night_frames--;
        world->moon_x -= DINO_Q16 / 4;
        if (world->moon_x < -DINO_WIDTH * DINO_Q16) {
            world->moon_x = DINO_WIDTH * DINO_Q16;
        }
        for (int32_t i = 0; i < DINO_MAX_STARS; i++) {
            world->stars_x[i] -= (3 * DINO_Q16) / 10;
            if (world->stars_x[i] < -DINO_WIDTH * DINO_Q16) {
                world->stars_x[i] = DINO_WIDTH * DINO_Q16;
            }
        }
        if (world->night_frames <= 0) {
            world->night_active = false;
        }
    }
}

void dino_world_step(dino_world_t *world)
{
    if (world->phase != DINO_PHASE_RUNNING) {
        return;
    }
    world->frame++;
    if (world->player.jumping) {
        update_jump(world);
    }
    if (world->duck_forced && !world->player.jumping) {
        world->player.ducking = true;
    }
    world->running_time_us += DINO_FRAME_US;
    if (world->running_time_us > DINO_CLEAR_TIME_US) {
        move_obstacles(world);
        if (world->cake_enabled && !world->cake_spawned) {
            spawn_cake(world, DINO_WIDTH + 30);
        }
    }
    move_cake(world);
    if (world->running_time_us > DINO_CLEAR_TIME_US && dino_world_collision(world)) {
        world->phase = DINO_PHASE_CRASHED;
        world->player.ducking = false;
        world->player.speed_drop = false;
        return;
    }
    int32_t score_before = world->score;
    world->distance += world->speed;
    if (world->speed < DINO_SPEED_MAX) {
        world->speed += DINO_ACCELERATION;
        if (world->speed > DINO_SPEED_MAX) {
            world->speed = DINO_SPEED_MAX;
        }
    }
    world->score = dino_score_for_distance(world->distance);
    if (score_before / 100 != world->score / 100) {
        world->score_flash_frames = DINO_FLASH_FRAMES;
    }
    if (world->score_flash_frames > 0) {
        world->score_flash_frames--;
    }
    if (!world->night_active && score_before < world->night_next_score &&
        world->score >= world->night_next_score) {
        world->night_active = true;
        world->night_frames = DINO_NIGHT_FRAMES;
        world->moon_phase = (world->moon_phase + 1) % DINO_MOON_PHASES;
        world->moon_x = (DINO_WIDTH - 50) * DINO_Q16;
        world->moon_y = 40;
        for (int32_t i = 0; i < DINO_MAX_STARS; i++) {
            world->stars_x[i] = (int32_t)random_range(world, 0, DINO_WIDTH) * DINO_Q16;
            world->stars_y[i] = 25 + random_range(world, 0, 50);
        }
        world->night_next_score += DINO_NIGHT_SCORE;
    }
    update_sky(world);
    if (world->score >= DINO_MAX_SCORE) {
        world->score = DINO_MAX_SCORE;
        world->phase = DINO_PHASE_VICTORY;
    }
}

void dino_records_init(dino_records_t *records)
{
    records->version = DINO_RECORDS_VERSION;
    records->count = 0;
    records->next_id = 1;
    for (int32_t i = 0; i < DINO_RECORDS_MAX; i++) {
        records->entries[i] = (dino_record_t){ 0 };
    }
}

static bool record_before(dino_record_t a, dino_record_t b)
{
    if (a.score != b.score) {
        return a.score > b.score;
    }
    if (a.at > 0 && b.at > 0 && a.at != b.at) {
        return a.at < b.at;
    }
    return a.id < b.id;
}

int32_t dino_records_add(dino_records_t *records, int32_t score, int64_t at)
{
    dino_record_t fresh = { score, at, (uint32_t)records->next_id };
    int32_t       position = 0;
    while (position < records->count && !record_before(fresh, records->entries[position])) {
        position++;
    }
    if (position >= DINO_RECORDS_MAX) {
        return -1;
    }
    int32_t count = records->count < DINO_RECORDS_MAX ? records->count + 1 : DINO_RECORDS_MAX;
    for (int32_t i = count - 1; i > position; i--) {
        records->entries[i] = records->entries[i - 1];
    }
    records->entries[position] = fresh;
    records->count = count;
    records->next_id = records->next_id == INT32_MAX ? 1 : records->next_id + 1;
    return position;
}
