// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../dino_logic.c"

static void put_obstacle(dino_world_t *world, dino_obstacle_type_t type, int32_t x, int32_t y, int32_t size)
{
    world->obstacle_count = 1;
    world->obstacles[0] = (dino_obstacle_t){
        .x = x * DINO_Q16,
        .y = y,
        .width = type_width(type) * size,
        .height = type_height(type),
        .type = (uint8_t)type,
        .size = (uint8_t)size,
    };
}

static void test_jump_and_duck(void)
{
    dino_world_t world;
    dino_world_start(&world, 7, 0, false, false);
    dino_player_jump(&world);
    assert(world.player.jumping);
    assert(world.player.jump_velocity == -(10 * DINO_Q16) - DINO_SPEED_INITIAL / 10);
    int32_t lowest = 0;
    for (int32_t i = 0; i < 100 && world.player.jumping; i++) {
        dino_world_step(&world);
        if (world.player.y < lowest) {
            lowest = world.player.y;
        }
    }
    assert(lowest <= -63 * DINO_Q16);
    assert(!world.player.jumping && world.player.y == 0);

    dino_world_start(&world, 7, 0, false, false);
    dino_player_down(&world);
    assert(world.player.ducking && world.player.down_held);
    dino_player_jump(&world);
    assert(!world.player.jumping);
    dino_player_up(&world);
    assert(!world.player.ducking && !world.player.down_held);

    dino_player_jump(&world);
    for (int32_t i = 0; i < 5; i++) {
        dino_world_step(&world);
    }
    dino_player_down(&world);
    assert(world.player.speed_drop && world.player.jump_velocity == DINO_Q16);
    while (world.player.jumping) {
        dino_world_step(&world);
    }
    assert(world.player.ducking);
    dino_player_up(&world);
    assert(!world.player.ducking);
}

static void test_collision_boxes(void)
{
    dino_world_t world;
    dino_world_start(&world, 11, 0, false, false);
    world.running_time_us = DINO_CLEAR_TIME_US + 1;
    put_obstacle(&world, DINO_OBSTACLE_SMALL, 50, 105, 1);
    assert(dino_world_collision(&world));
    put_obstacle(&world, DINO_OBSTACLE_SMALL, 120, 105, 1);
    assert(!dino_world_collision(&world));
    put_obstacle(&world, DINO_OBSTACLE_SMALL, 50, 105, 1);
    world.player.y = DINO_MIN_JUMP_HEIGHT;
    world.player.jumping = true;
    assert(!dino_world_collision(&world));

    dino_world_start(&world, 11, 0, false, false);
    world.running_time_us = DINO_CLEAR_TIME_US + 1;
    put_obstacle(&world, DINO_OBSTACLE_PTERO, 50, 75, 1);
    assert(dino_world_collision(&world));
    dino_player_down(&world);
    assert(!dino_world_collision(&world));

    dino_world_start(&world, 11, 0, false, false);
    put_obstacle(&world, DINO_OBSTACLE_SMALL, 50, 105, 1);
    dino_world_step(&world);
    assert(world.phase == DINO_PHASE_RUNNING);
    world.running_time_us = DINO_CLEAR_TIME_US + 1;
    dino_world_step(&world);
    assert(world.phase == DINO_PHASE_CRASHED);
}

static void test_generation(void)
{
    dino_world_t a, b;
    dino_world_start(&a, 123, 0, false, false);
    dino_world_start(&b, 123, 0, false, false);
    a.speed = b.speed = DINO_SPEED_MAX;
    for (int32_t i = 0; i < 80; i++) {
        a.obstacle_count = b.obstacle_count = 0;
        add_new_obstacle(&a);
        add_new_obstacle(&b);
        assert(a.obstacle_count == 1 && b.obstacle_count == 1);
        assert(a.obstacles[0].size >= 1 && a.obstacles[0].size <= 3);
        assert(a.obstacles[0].width ==
               type_width((dino_obstacle_type_t)a.obstacles[0].type) * a.obstacles[0].size);
        assert(a.obstacles[0].x ==
               (DINO_WIDTH + type_width((dino_obstacle_type_t)a.obstacles[0].type)) * DINO_Q16);
        const dino_obstacle_t *left = &a.obstacles[0], *right = &b.obstacles[0];
        assert(left->type == right->type && left->size == right->size);
        assert(left->x == right->x && left->y == right->y && left->gap == right->gap);
        assert(left->speed_offset == right->speed_offset && a.random_state == b.random_state);
    }

    dino_world_start(&a, 123, 0, false, false);
    a.speed = 6 * DINO_Q16;
    assert(!add_obstacle(&a, DINO_OBSTACLE_PTERO));
    a.speed = 6 * DINO_Q16 + DINO_Q16 / 2;
    assert(add_obstacle(&a, DINO_OBSTACLE_PTERO));
    assert(a.obstacles[0].size == 1);
    assert(a.obstacles[0].speed_offset == 52429 || a.obstacles[0].speed_offset == -52429);

    dino_world_start(&a, 123, 0, false, false);
    a.history_count = 2;
    a.history[0] = a.history[1] = DINO_OBSTACLE_SMALL;
    assert(!add_obstacle(&a, DINO_OBSTACLE_SMALL));
    assert(add_obstacle(&a, DINO_OBSTACLE_LARGE));
}

static void test_score_speed_and_victory(void)
{
    assert(dino_score_for_distance(0) == 0);
    assert(dino_score_for_distance(19 * DINO_Q16) == 0);
    assert(dino_score_for_distance(19 * DINO_Q16 + DINO_Q16 / 4) == 0);
    assert(dino_score_for_distance(20 * DINO_Q16) == 1);
    assert(dino_score_for_distance(60 * DINO_Q16) == 2);
    assert(dino_score_for_distance(100 * DINO_Q16) == 3);

    dino_world_t world;
    dino_world_start(&world, 5, 0, false, false);
    for (int32_t i = 0; i < 7000; i++) {
        world.running_time_us = 0;
        dino_world_step(&world);
    }
    assert(world.speed == DINO_SPEED_MAX);
    assert(world.score > 0 && world.score < DINO_MAX_SCORE);
    world.distance = (int64_t)DINO_MAX_SCORE * 40 * DINO_Q16;
    world.running_time_us = 0;
    dino_world_step(&world);
    assert(world.score == DINO_MAX_SCORE && world.phase == DINO_PHASE_VICTORY);
    int32_t score = world.score;
    dino_world_step(&world);
    assert(world.score == score);
}

static void test_records(void)
{
    dino_records_t records;
    dino_records_init(&records);
    assert(dino_records_add(&records, 100, 100) == 0);
    assert(dino_records_add(&records, 200, 200) == 0);
    assert(dino_records_add(&records, 200, 150) == 0);
    assert(dino_records_add(&records, 100, 50) == 2);
    assert(dino_records_add(&records, 50, 500) == 4);
    assert(records.count == 5);
    assert(records.entries[0].score == 200 && records.entries[0].at == 150);
    assert(records.entries[1].score == 200 && records.entries[1].at == 200);
    assert(records.entries[2].score == 100 && records.entries[2].at == 50);
    assert(records.entries[3].score == 100 && records.entries[3].at == 100);
    assert(records.entries[4].score == 50);
    assert(dino_records_add(&records, 25, 600) == -1);
    assert(records.count == 5 && records.next_id == 6);
    assert(dino_records_add(&records, 300, 600) == 0);
    assert(records.count == 5 && records.entries[0].score == 300);
    assert(records.entries[4].score == 100 && records.entries[4].at == 100);
    dino_records_init(&records);
    assert(dino_records_add(&records, 200, 1795262400) == 0);
    assert(dino_records_add(&records, 200, 0) == 1);
    assert(dino_records_add(&records, 200, 1795262500) == 2);
    assert(records.entries[0].id == 1 && records.entries[1].id == 2);
}

static void test_cake(void)
{
    dino_world_t world;
    dino_world_start(&world, 9, 0, true, true);
    assert(world.cake_active && world.cake_spawned && !world.party_hat);
    assert(world.cake_x == 250 && world.cake_y == DINO_GROUND_Y + DINO_TREX_HEIGHT - DINO_CAKE_HEIGHT);
    for (int32_t i = 0; i < 100 && world.cake_active; i++) {
        dino_world_step(&world);
    }
    assert(world.party_hat && !world.cake_active);

    dino_world_start(&world, 9, 0, true, true);
    world.cake_x = -DINO_CAKE_WIDTH;
    dino_world_step(&world);
    assert(!world.cake_active && !world.party_hat);
}

static void test_sky_night_and_flash(void)
{
    dino_world_t world;
    dino_world_start(&world, 9, 0, false, false);
    assert(world.cloud_count == 1 && world.clouds_x[0] == 340 * DINO_Q16 && world.clouds_y[0] == 40);
    int32_t x0 = world.clouds_x[0];
    dino_world_step(&world);
    assert(x0 - world.clouds_x[0] == world.speed / DINO_CLOUD_DIV);
    for (int32_t i = 0; i < 4000; i++) {
        dino_world_step(&world);
        world.obstacle_count = 0;
    }
    assert(world.cloud_count >= 1 && world.cloud_count <= DINO_MAX_CLOUDS);

    dino_world_start(&world, 9, 0, false, false);
    world.distance = 100 * 40 * DINO_Q16 - 2 * DINO_Q16;
    dino_world_step(&world);
    assert(world.score == 100 && world.score_flash_frames == DINO_FLASH_FRAMES - 1);
    dino_world_step(&world);
    dino_world_step(&world);
    assert(world.score_flash_frames == DINO_FLASH_FRAMES - 3);

    dino_world_start(&world, 9, 0, false, false);
    world.distance = 700 * 40 * DINO_Q16 - 2 * DINO_Q16;
    dino_world_step(&world);
    assert(world.score >= DINO_NIGHT_SCORE && world.night_active && world.moon_phase == 1);
    for (int32_t i = 0; i < DINO_NIGHT_FRAMES; i++) {
        dino_world_step(&world);
        world.obstacle_count = 0;
    }
    assert(!world.night_active);
}

int main(void)
{
    test_jump_and_duck();
    test_collision_boxes();
    test_generation();
    test_score_speed_and_victory();
    test_records();
    test_cake();
    test_sky_night_and_flash();
    puts("trex-runner: mechanics, hitboxes, generation, scoring, records, cake and sky pass");
    return 0;
}
