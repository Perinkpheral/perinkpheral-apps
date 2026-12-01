/* SPDX-License-Identifier: MIT */
/* Use the firmware renderer with no surface: measurements never rasterize. */
#include <assert.h>
#include <stdio.h>
#include "gfx.h"
#include "kit.h"

void downloads_metrics_init(const char *path)
{
    static unsigned char pack[65536];
    FILE                *file = fopen(path, "rb");
    assert(file);
    size_t length = fread(pack, 1, sizeof pack, file);
    int    error = ferror(file);
    fclose(file);
    assert(!error);
    bool added = gfx_pack_add(pack, length);
    assert(added);
}
void downloads_metrics_family(int jersey)
{
    gfx_font_use(jersey ? GFX_FAMILY_JERSEY : GFX_FAMILY_DEPARTURE_MONO);
}
int downloads_text_width(int font, const char *text, int length)
{
    char bounded[128];
    assert(length >= 0 && length < (int)sizeof bounded);
    for (int i = 0; i < length; i++) {
        bounded[i] = text[i];
    }
    bounded[length] = 0;
    return font & 256 ? gfx_text_tabular_width(gfx_font(font & 255), bounded)
                      : gfx_text_font_width(gfx_font(font & 255), bounded);
}
int downloads_value_width(int font, const char *value, int value_length, const char *unit, int unit_length)
{
    (void)value_length;
    (void)unit_length;
    return kit_value(NULL, 0, 0, gfx_font(font & 255), (font & 256) != 0, value, unit);
}
