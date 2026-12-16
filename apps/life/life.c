// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GrakovNe
/* Conway's Game of Life on a torus. Two fields hold the generations, each row in 64-bit words
 * with the leftmost cell in the most significant bit. A generation step counts the neighbours of
 * 64 cells at once with bitwise adders. Drawing widens one row of cells into one pixel line and
 * draws that line once per pixel row of the cell; empty rows are skipped. The field, packed bit
 * by bit, stays in the scene while the instance is unloaded.
 * OK runs or pauses; DOWN steps (held: ten); UP reseeds (held: patterns). */
#include "app_draw.h"
#include "app_state.h"
#include "app_text.h"
#include "host_api.h"
#include "strings.h"

#define WIDTH          400
#define HEIGHT         300
#define FIELD_BYTES    ((100 * 75 + 7) / 8)
#define LINE_BYTES     (WIDTH / 8)
#define STEP_TIMER     0
#define SCENE_VERSION  2
#define ROWS_MAX       (HEIGHT / 4)
#define WORDS_MAX      ((WIDTH / 4 + 63) / 64)
#define STATUS_MARGIN  6
#define STATUS_PADDING 5

enum { PAUSED, EMPTY };
typedef uint64_t row_t[WORDS_MAX];
static row_t     fields[2][ROWS_MAX];
/* One pixel line; the slack takes the last, partly used byte of cells widened in whole. */
static uint8_t  line[LINE_BYTES + 8];
static uint64_t widened[256];
static int32_t  current, columns, rows, cell, widened_cell, generation, reason;
static bool     running;
static uint32_t random_state;

typedef struct {
    int32_t  version, cell, generation, reason;
    uint32_t random_state;
    bool     running;
    uint8_t  field[FIELD_BYTES];
} life_scene_state_t;

_Static_assert(sizeof(life_scene_state_t) <= HOST_SESSION_MAX, "Life field fits scene storage");

static int32_t cell_size(void)
{
    return app_setting_is("cell", "4 px") ? 4 : app_setting_is("cell", "8 px") ? 8 : 5;
}
static int32_t period(void)
{
    return app_setting_is("speed", "Fast") ? 600 : 2000;
}
static uint32_t random_number(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}
static int32_t words(void)
{
    return (columns + 63) / 64;
}
static uint64_t cell_bit(const uint64_t *row, int32_t x)
{
    return row[x / 64] >> (63 - x % 64) & 1;
}
static void put(row_t *field, int32_t x, int32_t y)
{
    field[y][x / 64] |= 1ull << (63 - x % 64);
}
/* Eight cells from x = 8 * index on; past the last column they are dead. */
static uint8_t row_byte(const uint64_t *row, int32_t index)
{
    return (uint8_t)(row[index / 8] >> (56 - 8 * (index % 8)));
}
static void zero_fields(void)
{
    for (int32_t y = 0; y < ROWS_MAX; y++) {
        for (int32_t k = 0; k < WORDS_MAX; k++) {
            fields[0][y][k] = fields[1][y][k] = 0;
        }
    }
}
static void clear_fields(void)
{
    zero_fields();
    current = generation = 0;
    running = false;
    reason = PAUSED;
    timer_set(STEP_TIMER, 0);
}
static void new_field(bool reseed)
{
    cell = cell_size();
    columns = WIDTH / cell;
    rows = HEIGHT / cell;
    clear_fields();
    if (reseed) {
        int32_t seed;
        random_state = app_setting_number("seed", 0, &seed) ? (uint32_t)seed
                                                            : (uint32_t)time_uptime_ms() ^ time_boot_id();
        if (!random_state) {
            random_state = 0x6d2b79f5u;
        }
    }
    for (int32_t y = 0; y < rows; y++) {
        for (int32_t x = 0; x < columns; x++) {
            if (random_number() % 3 == 0) {
                put(fields[current], x, y);
            }
        }
    }
}

typedef struct {
    uint8_t x, y;
} point_t;
static void pattern(const point_t *points, int32_t count, int32_t x, int32_t y)
{
    for (int32_t i = 0; i < count; i++) {
        int32_t px = x + points[i].x, py = y + points[i].y;
        if (px >= 0 && py >= 0 && px < columns && py < rows) {
            put(fields[current], px, py);
        }
    }
}
#define PATTERN(points, x, y) pattern(points, (int32_t)(sizeof points / sizeof points[0]), x, y)
static void classic_patterns(void)
{
    static const point_t glider[] = { { 1, 0 }, { 2, 1 }, { 0, 2 }, { 1, 2 }, { 2, 2 } };
    static const point_t gun[] = { { 24, 0 }, { 22, 1 }, { 24, 1 }, { 12, 2 }, { 13, 2 }, { 20, 2 },
                                   { 21, 2 }, { 34, 2 }, { 35, 2 }, { 11, 3 }, { 15, 3 }, { 20, 3 },
                                   { 21, 3 }, { 34, 3 }, { 35, 3 }, { 0, 4 },  { 1, 4 },  { 10, 4 },
                                   { 16, 4 }, { 20, 4 }, { 21, 4 }, { 0, 5 },  { 1, 5 },  { 10, 5 },
                                   { 14, 5 }, { 16, 5 }, { 17, 5 }, { 22, 5 }, { 24, 5 }, { 10, 6 },
                                   { 16, 6 }, { 24, 6 }, { 11, 7 }, { 15, 7 }, { 12, 8 }, { 13, 8 } };
    /* A pulsar is four reflections of this quadrant. */
    static const point_t quadrant[] = { { 2, 0 }, { 3, 0 }, { 4, 0 }, { 0, 2 }, { 5, 2 }, { 0, 3 },
                                        { 5, 3 }, { 0, 4 }, { 5, 4 }, { 2, 5 }, { 3, 5 }, { 4, 5 } };
    clear_fields();
    PATTERN(gun, 2, 2);
    PATTERN(glider, columns - 8, rows - 8);
    PATTERN(glider, columns - 8, 3);
    for (int32_t i = 0; i < (int32_t)(sizeof quadrant / sizeof quadrant[0]); i++) {
        int32_t x = quadrant[i].x, y = quadrant[i].y;
        put(fields[current], 5 + x, rows - 16 + y);
        put(fields[current], 5 + 12 - x, rows - 16 + y);
        put(fields[current], 5 + x, rows - 16 + 12 - y);
        put(fields[current], 5 + 12 - x, rows - 16 + 12 - y);
    }
}
static void pause(int32_t why)
{
    running = false;
    reason = why;
    timer_set(STEP_TIMER, 0);
}
/* out[x] = in[x - 1] and out[x] = in[x + 1] around the torus. The bits past the last column of
 * `in` are clear; those of an eastward shift are not, and the step masks them. */
static void shift_east(const uint64_t *in, uint64_t *out)
{
    uint64_t carry = cell_bit(in, columns - 1);
    for (int32_t k = 0; k < words(); k++) {
        out[k] = in[k] >> 1 | carry << 63;
        carry = in[k] & 1;
    }
}
static void shift_west(const uint64_t *in, uint64_t *out)
{
    int32_t count = words();
    for (int32_t k = 0; k < count; k++) {
        out[k] = in[k] << 1 | (k + 1 < count ? in[k + 1] >> 63 : 0);
    }
    out[count - 1] |= (in[0] >> 63) << (63 - (columns - 1) % 64);
}

/* Each column of three cells is summed into two bit planes; the sums of a column and of its two
 * neighbours make the count of the block of nine, the cell itself included. A cell lives on with a
 * count of three, or of four when it is alive. */
static void step(void)
{
    row_t   *now = fields[current], *next = fields[1 - current];
    int32_t  count = words();
    uint64_t any = 0;
    for (int32_t y = 0; y < rows; y++) {
        const uint64_t *above = now[y ? y - 1 : rows - 1], *middle = now[y],
                       *below = now[y + 1 < rows ? y + 1 : 0];
        row_t low = { 0 }, high = { 0 }, low_east, low_west, high_east, high_west;
        for (int32_t k = 0; k < count; k++) {
            uint64_t pair = above[k] ^ middle[k];
            low[k] = pair ^ below[k];
            high[k] = (above[k] & middle[k]) | (below[k] & pair);
        }
        shift_east(low, low_east);
        shift_west(low, low_west);
        shift_east(high, high_east);
        shift_west(high, high_west);
        for (int32_t k = 0; k < count; k++) {
            uint64_t ones = low_east[k] ^ low[k] ^ low_west[k];
            uint64_t carry = (low_east[k] & low[k]) | (low_west[k] & (low_east[k] ^ low[k]));
            /* The twos: high_east, high, high_west and carry; how many of them is odd, then whether
             * the pairs add more. */
            uint64_t p = high_east[k] ^ high[k], p_both = high_east[k] & high[k];
            uint64_t q = high_west[k] ^ carry, q_both = high_west[k] & carry;
            uint64_t odd = p ^ q, more = p_both | q_both | (p & q);
            uint64_t three = ones & odd & ~more;
            uint64_t four = ~ones & ~odd & more & ~(p_both & q_both);
            uint64_t cells = three | (four & middle[k]);
            if (k + 1 == count && columns % 64) {
                cells &= ~0ull << (64 - columns % 64);
            }
            next[y][k] = cells;
            any |= cells;
        }
    }
    current = 1 - current;
    /* The counter may saturate after years; the field keeps evolving. */
    if (generation < INT32_MAX) {
        generation++;
    }
    if (!any) {
        pause(EMPTY);
    }
}
/* The scene keeps the field as one run of bits, row after row, as earlier versions did. */
static void pack_field(uint8_t *packed)
{
    for (int32_t i = 0; i < FIELD_BYTES; i++) {
        packed[i] = 0;
    }
    for (int32_t y = 0; y < rows; y++) {
        for (int32_t index = 0; index < (columns + 7) / 8; index++) {
            int32_t bit = y * columns + 8 * index, shift = bit % 8;
            uint8_t cells = row_byte(fields[current][y], index);
            packed[bit / 8] |= (uint8_t)(cells >> shift);
            /* Past the end lie only the dead cells after the last column. */
            if (shift && bit / 8 + 1 < FIELD_BYTES) {
                packed[bit / 8 + 1] |= (uint8_t)(cells << (8 - shift));
            }
        }
    }
}
static void unpack_field(const uint8_t *packed)
{
    zero_fields();
    for (int32_t y = 0; y < rows; y++) {
        for (int32_t index = 0; index < (columns + 7) / 8; index++) {
            int32_t bit = y * columns + 8 * index, shift = bit % 8;
            int32_t cells = packed[bit / 8] << shift;
            if (shift && bit / 8 + 1 < FIELD_BYTES) {
                cells |= packed[bit / 8 + 1] >> (8 - shift);
            }
            int32_t past = 8 * index + 8 - columns;
            if (past > 0) {
                cells &= 0xFF << past;
            }
            fields[current][y][index / 8] |= (uint64_t)(cells & 0xFF) << (56 - 8 * (index % 8));
        }
    }
}
void app_on_focus(void)
{
    life_scene_state_t saved;
    if (session_get(&saved, sizeof saved) != sizeof saved || saved.version != SCENE_VERSION ||
        saved.cell != cell_size()) {
        new_field(true);
        return;
    }
    cell = saved.cell;
    columns = WIDTH / cell;
    rows = HEIGHT / cell;
    generation = saved.generation;
    reason = saved.reason;
    random_state = saved.random_state;
    running = saved.running;
    current = 0;
    unpack_field(saved.field);
    if (running) {
        timer_set(STEP_TIMER, period());
    }
}

void app_on_blur(void)
{
    life_scene_state_t saved = { .version = SCENE_VERSION,
                                 .cell = cell,
                                 .generation = generation,
                                 .reason = reason,
                                 .random_state = random_state,
                                 .running = running };
    pack_field(saved.field);
    if (session_set(&saved, sizeof saved) != HOST_OK) {
        static const char message[] = "Could not save resume state; returning may reset this screen.";
        log_write(HOST_LOG_WARN, message, sizeof message - 1);
    }
}
void app_on_settings(void)
{
    if (cell != cell_size()) {
        new_field(true);
        screen_redraw(HOST_REDRAW_CLEAN);
    } else if (running) {
        timer_set(STEP_TIMER, period());
    }
}
void app_on_button(int32_t event)
{
    switch (event) {
    case BTN_OK_PRESSED:
        if (running) {
            pause(PAUSED);
            screen_redraw(HOST_REDRAW_CLEAN);
        } else {
            running = true;
            reason = PAUSED;
            timer_set(STEP_TIMER, period());
            screen_redraw(HOST_REDRAW_NO_BLINK);
        }
        break;
    case BTN_DOWN_PRESSED:
    case BTN_DOWN_LONG_PRESSED:
        if (running) {
            return;
        }
        reason = PAUSED;
        for (int32_t i = 0; i < (event == BTN_DOWN_LONG_PRESSED ? 10 : 1); i++) {
            step();
            if (reason != PAUSED) {
                break;
            }
        }
        screen_redraw(reason == PAUSED ? HOST_REDRAW_NORMAL : HOST_REDRAW_CLEAN);
        break;
    case BTN_UP_PRESSED:
        new_field(false);
        screen_redraw(HOST_REDRAW_CLEAN);
        break;
    case BTN_UP_LONG_PRESSED:
        classic_patterns();
        screen_redraw(HOST_REDRAW_CLEAN);
        break;
    default:
        break;
    }
}
void app_on_timer(int32_t id)
{
    if (id != STEP_TIMER || !running) {
        return;
    }
    step();
    screen_redraw(running ? HOST_REDRAW_NO_BLINK : HOST_REDRAW_CLEAN);
    if (running) {
        timer_set(STEP_TIMER, period());
    }
}
/* widened[v]: the eight cells of v, the leftmost in its most significant bit, each as `cell` pixels. */
static void widen_cells(void)
{
    for (int32_t value = 0; value < 256; value++) {
        uint64_t pixels = 0;
        for (int32_t bit = 7; bit >= 0; bit--) {
            pixels = pixels << cell | ((value >> bit & 1) ? (1ull << cell) - 1 : 0);
        }
        widened[value] = pixels;
    }
    widened_cell = cell;
}
/* Fills `line` with the pixels of row y; false, leaving it as it was, when the row is empty. */
static bool make_line(int32_t y)
{
    const uint64_t *row = fields[current][y];
    uint64_t        any = 0;
    for (int32_t k = 0; k < words(); k++) {
        any |= row[k];
    }
    if (!any) {
        return false;
    }
    if (widened_cell != cell) {
        widen_cells();
    }
    uint8_t *output = line;
    for (int32_t index = 0; index < (columns + 7) / 8; index++) {
        uint64_t pixels = widened[row_byte(row, index)];
        for (int32_t shift = 8 * (cell - 1); shift >= 0; shift -= 8) {
            *output++ = (uint8_t)(pixels >> shift);
        }
    }
    return true;
}
static int32_t status_caption(void)
{
    switch (reason) {
    case EMPTY:
        return STR_EMPTY;
    default:
        return running ? STR_RUNNING : STR_PAUSED;
    }
}

static void draw_status(void)
{
    char       line[96];
    app_text_t text;
    app_text_start(&text, line, sizeof line);
    app_text_add(&text, app_string(STR_GENERATION));
    app_text_add(&text, " ");
    app_text_add_number(&text, generation);
    app_text_add(&text, "  ");
    app_text_add(&text, app_string(status_caption()));

    int32_t     font = HOST_FONT_SMALL | HOST_FONT_TABULAR;
    int32_t     status_width = app_text_width(font, line);
    const char *hint = running ? app_string(STR_PAUSE_ACTION) : app_string(STR_PAUSED_ACTIONS);
    int32_t     hint_width = app_text_width(HOST_FONT_SMALL, hint);
    if (status_width + hint_width + 5 * STATUS_PADDING > WIDTH - 2 * STATUS_MARGIN) {
        hint_width = 0;
    }
    int32_t width = status_width + 2 * STATUS_PADDING + (hint_width ? hint_width + 3 * STATUS_PADDING : 0);
    int32_t height = gfx_font_height(font) + 2 * STATUS_PADDING;
    int32_t left = WIDTH - STATUS_MARGIN - width;
    int32_t top = HEIGHT - STATUS_MARGIN - height;
    int32_t backing_left = (left - 1) / cell * cell;
    int32_t backing_top = (top - 1) / cell * cell;
    int32_t backing_right = (left + width + cell) / cell * cell;

    gfx_set_color(HOST_PAPER);
    /* Covers whole cells around the box so no thin fragments remain at its edges. */
    gfx_draw_rect(backing_left, backing_top, backing_right - backing_left, HEIGHT - backing_top,
                  HOST_RECT_FILLED);
    gfx_set_color(HOST_INK);
    gfx_draw_rect(left, top, width, height, 0);
    if (hint_width) {
        app_draw_text(left + STATUS_PADDING, top + STATUS_PADDING, HOST_FONT_SMALL, hint);
        int32_t divider = left + hint_width + 2 * STATUS_PADDING;
        gfx_draw_line(divider, top + STATUS_PADDING, divider, top + height - STATUS_PADDING - 1);
    }
    app_draw_text(left + width - STATUS_PADDING - status_width, top + STATUS_PADDING, font, line);
}

void app_on_draw(void)
{
    for (int32_t y = 0; y < rows; y++) {
        if (make_line(y)) {
            for (int32_t pixel_row = y * cell; pixel_row < (y + 1) * cell; pixel_row++) {
                gfx_draw_bitmap(0, pixel_row, WIDTH, 1, line);
            }
        }
    }
    draw_status();
}
