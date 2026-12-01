/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    setup(QB, false);
    const char *prefixes[] = { "Ubuntu Desktop 24.", "Ubuntu Desktop 24 ", "Ubuntu Desktop 24-",
                               "Ubuntu Desktop 24.- -" };
    for (size_t i = 0; i < sizeof prefixes / sizeof *prefixes; i++) {
        char name[64], boundary[64];
        snprintf(name, sizeof name, "%s04.1 LTS amd64", prefixes[i]);
        snprintf(boundary, sizeof boundary, "%s...", prefixes[i]);
        int32_t width = app_text_width(HOST_FONT_TEXT, boundary);
        fit_name(name, width);
        assert(!strcmp(name, "Ubuntu Desktop 24..."));
        assert(app_text_width(HOST_FONT_TEXT, name) <= width);
    }
    const char *names[] = { "Ubuntu Desktop 24.04.1 LTS amd64",
                            "short.name-1",
                            "a.- -b",
                            "ending....",
                            "file-\xd0\xb0\xd0\xb1\xd0\xb2-archive",
                            "a\xf0\x9f\x9a\x80 long name" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        int32_t full = app_text_width(HOST_FONT_TEXT, names[i]);
        for (int32_t width = 0; width <= full; width++) {
            char name[64], json[80];
            app_text_copy(name, sizeof name, names[i]);
            fit_name(name, width);
            assert(app_text_width(HOST_FONT_TEXT, name) <= width);
            int32_t n = app_text_length(name);
            if (n && width < full) {
                assert(n >= 3 && !strcmp(name + n - 3, "..."));
                assert(n == 3 || (name[n - 4] != '.' && name[n - 4] != ' ' && name[n - 4] != '-'));
            } else if (width == full) {
                assert(!strcmp(name, names[i]));
            }
            snprintf(json, sizeof json, "\"%s\"", name);
            start_stream();
            parse_piece((const uint8_t *)json, (int32_t)strlen(json));
            assert(stream_finish()); /* Every width preserves UTF-8. */
        }
    }
    char name[64];
    string_value(name, 22, "Ubuntu Desktop 24.04.1 LTS", true);
    assert(!strcmp(name, "Ubuntu Desktop 24..."));
    string_value(name, 8, "abc\xd0\xb0\xd0\xb1", true);
    assert(!strcmp(name, "abc..."));
    return 0;
}
