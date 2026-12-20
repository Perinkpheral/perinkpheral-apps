// SPDX-License-Identifier: MIT
// Replay short UP taps through the regular button handler. Estimate position
// from the last published picture and the time since that refresh.
static void tap_before_obstacle(void)
{
    if (world.player.jumping) {
        return;
    }
    for (int32_t i = 0; i < panel.obstacle_count; i++) {
        const dino_obstacle_t *obstacle = &panel.obstacles[i];
        int32_t                speed = panel.speed / DINO_Q16;
        int32_t                elapsed = (int32_t)(world.frame - panel.frame);
        int32_t                x = obstacle->x / DINO_Q16 - elapsed * speed;
        if (x + obstacle->width < DINO_TREX_X + 5) {
            continue;
        }
        int32_t nose = DINO_TREX_X + 40;
        if (x > nose && x <= nose + 9 * speed) {
            app_on_button(BTN_UP_KEYDOWN);
            app_on_button(BTN_UP_KEYUP);
        }
        return;
    }
}
