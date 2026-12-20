// SPDX-License-Identifier: MIT AND BSD-3-Clause
// Copyright (c) 2026 GrakovNe
// Copyright (c) 2014 The Chromium Authors. All rights reserved.
// Game mechanics derived from arnellebalane/trex-runner; see NOTICE.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define DINO_WIDTH           400
#define DINO_GROUND_Y        93
#define DINO_TREX_X          50
#define DINO_MAX_SCORE       99999
#define DINO_RECORDS_MAX     5
#define DINO_MAX_OBSTACLES   4
#define DINO_FRAME_US        16667
#define DINO_CLEAR_TIME_US   3000000
#define DINO_PTERO_FRAME_US  166667
#define DINO_TREX_HEIGHT     47
#define DINO_Q16             65536
#define DINO_SPEED_INITIAL   (4 * DINO_Q16)
#define DINO_SPEED_MAX       (8 * DINO_Q16)
#define DINO_ACCELERATION    42
#define DINO_GRAVITY         39322
#define DINO_DROP_VELOCITY   (-5 * DINO_Q16)
#define DINO_MIN_JUMP_HEIGHT (-30 * DINO_Q16)
#define DINO_MAX_JUMP_HEIGHT 30
#define DINO_JUMP_END_HEIGHT ((DINO_MAX_JUMP_HEIGHT - DINO_GROUND_Y) * DINO_Q16)
#define DINO_RECORDS_VERSION 1
#define DINO_MAX_CLOUDS      6
#define DINO_MAX_STARS       2
#define DINO_CLOUD_WIDTH     46
#define DINO_CLOUD_DIV       5
#define DINO_CLOUD_GAP_MIN   100
#define DINO_CLOUD_GAP_MAX   400
#define DINO_NIGHT_SCORE     700
#define DINO_NIGHT_FRAMES    720
#define DINO_FLASH_FRAMES    60
#define DINO_MOON_PHASES     7

typedef enum {
    DINO_PHASE_WAITING,
    DINO_PHASE_RUNNING,
    DINO_PHASE_PAUSED,
    DINO_PHASE_CRASHED,
    DINO_PHASE_VICTORY,
} dino_phase_t;

typedef enum {
    DINO_OBSTACLE_SMALL,
    DINO_OBSTACLE_LARGE,
    DINO_OBSTACLE_PTERO,
} dino_obstacle_type_t;

typedef struct {
    int32_t x, y, width, height;
} dino_rect_t;

typedef struct {
    int32_t y, jump_velocity;
    bool    jumping, ducking, speed_drop, reached_min_height, down_held;
} dino_player_t;

typedef struct {
    int32_t x, y, width, height, gap, speed_offset, animation_us;
    uint8_t type, size;
    bool    following_created;
} dino_obstacle_t;

typedef struct {
    dino_phase_t    phase;
    dino_player_t   player;
    dino_obstacle_t obstacles[DINO_MAX_OBSTACLES];
    int32_t         obstacle_count;
    int32_t         history[2];
    int32_t         history_count;
    int32_t         speed, score;
    int64_t         distance, running_time_us;
    uint32_t        random_state, frame;
    bool            cake_enabled, cake_spawned, cake_active, party_hat;
    int32_t         cake_x, cake_y;
    bool            duck_forced;
    int32_t         clouds_x[DINO_MAX_CLOUDS], clouds_y[DINO_MAX_CLOUDS];
    int32_t         cloud_count, cloud_gap;
    bool            night_active;
    int32_t         night_frames, night_next_score, moon_phase, moon_x, moon_y;
    int32_t         stars_x[DINO_MAX_STARS], stars_y[DINO_MAX_STARS];
    int32_t         score_flash_frames, waiting_ticks;
    bool            blink_done;
} dino_world_t;

typedef struct {
    int32_t  score;
    int64_t  at;
    uint32_t id;
} dino_record_t;

typedef struct {
    int32_t       version, count, next_id;
    dino_record_t entries[DINO_RECORDS_MAX];
} dino_records_t;

void     dino_world_init(dino_world_t *world, uint32_t seed);
void     dino_world_start(dino_world_t *world, uint32_t seed, int32_t initial_score, bool cake_enabled,
                          bool cake_immediate);
void     dino_world_step(dino_world_t *world);
void     dino_player_jump(dino_world_t *world);
void     dino_player_jump_end(dino_world_t *world);
void     dino_player_down(dino_world_t *world);
void     dino_player_up(dino_world_t *world);
bool     dino_world_collision(const dino_world_t *world);
int32_t  dino_score_for_distance(int64_t distance);
uint32_t dino_random(dino_world_t *world);
void     dino_records_init(dino_records_t *records);
int32_t  dino_records_add(dino_records_t *records, int32_t score, int64_t at);
