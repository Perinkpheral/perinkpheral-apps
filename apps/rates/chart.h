/* SPDX-License-Identifier: MIT */
#pragma once
#include "app_draw.h"
#include "app_fixed.h"
#include "strings.h"

static void format_rate(char *buffer, int32_t size, int32_t value, int32_t decimals)
{
    app_text_t text;
    app_text_start(&text, buffer, size);
    app_text_add_fixed(&text, value, decimals, 0);
    for (int i = 0; buffer[i]; i++) {
        if (buffer[i] == '.') {
            buffer[i] = app_string(STR_DECIMAL_POINT)[0];
            break;
        }
    }
}

/* The captions and point marks are application annotations: Perinkpheral OS clips its own chart
 * to the plot rectangle, so they are drawn here with their full ink. */
static void draw_market_chart(const host_chart_t *plot, const int32_t *values)
{
    if (ui_draw_chart(plot, values) != HOST_OK || plot->count < 2 || plot->height < 2) {
        return;
    }
    int32_t low = values[0], high = values[0];
    for (int32_t i = 1; i < plot->count; i++) {
        if (values[i] < low) {
            low = values[i];
        }
        if (values[i] > high) {
            high = values[i];
        }
    }
    const int32_t bounds[] = { high, low };
    int32_t       column = 0, right = plot->x + plot->width;
    for (int32_t i = 0; i < 2; i++) {
        char label[24];
        format_rate(label, sizeof label, bounds[i], plot->decimals);
        int32_t width = app_text_width(HOST_FONT_SMALL, label);
        if (width > column) {
            column = width;
        }
        int32_t baseline = i == 0 ? plot->y + gfx_font_cap_height(HOST_FONT_SMALL)
                                  : plot->y + plot->height - 1;
        app_draw_right(right, baseline - gfx_font_ascent(HOST_FONT_SMALL), HOST_FONT_SMALL, label);
    }
    int32_t width = plot->width - column - 6;
    if (width > 7) {
        width -= 3;
    } /* reserve half of the seven-pixel last mark */
    if (width <= 0) {
        return;
    }
    if (low == high) {
        if (low > INT32_MIN) {
            low--;
        }
        if (high < INT32_MAX) {
            high++;
        }
    }
    int32_t last = values[plot->count - 1];
    int32_t x = plot->x + width - 2;
    int32_t y = plot->y + plot->height - 2 -
                (int32_t)(((int64_t)last - low) * (plot->height - 2) / ((int64_t)high - low));
    gfx_draw_rect(x - 3, y - 3, 7, 7, HOST_RECT_FILLED);
}
