/* SPDX-License-Identifier: MIT */
/* Capture card geometry using gfx.c and kit_value(NULL, ...), without pixels. */
static int32_t   test_width = 400, size_end, eta_start;
static char      drawn_size[48], drawn_unit[16], drawn_eta[48];
static torrent_t layout_torrent;
static int32_t   layout_width(void)
{
    return test_width;
}
static int32_t measured_width(int32_t font, const char *text)
{
    return downloads_text_width(font, text, app_text_length(text));
}
static int32_t capture_value(int32_t x, int32_t y, int32_t font, const char *value, int32_t value_length,
                             const char *unit, int32_t unit_length)
{
    int32_t width = downloads_value_width(font, value, value_length, unit, unit_length);
    if (x == 16) {
        size_end = x + width;
        app_text_copy(drawn_size, sizeof drawn_size, value);
        app_text_copy(drawn_unit, sizeof drawn_unit, unit);
    }
    ui_draw_value(x, y, font, value, value_length, unit, unit_length);
    return width;
}
static int32_t capture_text(int32_t x, int32_t y, int32_t font, const char *text)
{
    if (font == HOST_FONT_TEXT) {
        eta_start = x;
        app_text_copy(drawn_eta, sizeof drawn_eta, text);
    }
    return app_draw_text(x, y, font, text);
}
static void layout_draw(void)
{
    card_info(0, &layout_torrent);
}
static void layout_checks(void)
{
    /* Exact boundaries of full wording, time only and hours only. The values
     * come from the firmware's fonts with the installed Cyrillic glyph pack. */
    static const struct {
        int         jersey, ru, width, size_width, eta_width, size_right, eta_left;
        const char *eta;
    } cases[] = { { 0, 0, 375, 89, 238, 105, 121, "100 h 10 min left" },
                  { 0, 0, 374, 89, 168, 105, 190, "100 h 10 min" },
                  { 0, 0, 305, 89, 168, 105, 121, "100 h 10 min" },
                  { 0, 0, 304, 89, 70, 105, 218, "100 h" },
                  { 0, 1, 431, 89, 294, 105, 121,
                    "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321\214 100 \321\207 10 "
                    "\320\274\320\270\320\275" },
                  { 0, 1, 430, 89, 168, 105, 246, "100 \321\207 10 \320\274\320\270\320\275" },
                  { 0, 1, 305, 89, 168, 105, 121, "100 \321\207 10 \320\274\320\270\320\275" },
                  { 0, 1, 304, 89, 70, 105, 218, "100 \321\207" },
                  { 1, 0, 288, 74, 166, 90, 106, "100 h 10 min left" },
                  { 1, 0, 287, 74, 124, 90, 147, "100 h 10 min" },
                  { 1, 0, 246, 74, 124, 90, 106, "100 h 10 min" },
                  { 1, 0, 245, 74, 54, 90, 175, "100 h" },
                  { 1, 1, 355, 72, 235, 88, 104,
                    "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321\214 100 \321\207 10 "
                    "\320\274\320\270\320\275" },
                  { 1, 1, 354, 72, 132, 88, 206, "100 \321\207 10 \320\274\320\270\320\275" },
                  { 1, 1, 252, 72, 132, 88, 104, "100 \321\207 10 \320\274\320\270\320\275" },
                  { 1, 1, 251, 72, 54, 88, 181, "100 \321\207" } };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        standin_reset();
        load_words(cases[i].ru ? words_ru : words_en);
        downloads_metrics_family(cases[i].jersey);
        test_width = cases[i].width;
        standin_handlers.on_draw = layout_draw;
        layout_torrent = (torrent_t){
            .size = 100000000000ULL, .eta = 360600, .state = DOWNLOADING, .name = "Long download"
        };
        standin_draw();
        assert(!strcmp(drawn_size, cases[i].ru ? "100,0" : "100.0"));
        assert(!strcmp(drawn_unit, cases[i].ru ? "\320\223\320\221" : "GB"));
        assert(!strcmp(drawn_eta, cases[i].eta));
        assert(size_end == cases[i].size_right);
        assert(eta_start == cases[i].eta_left);
        assert(downloads_text_width(HOST_FONT_TEXT, drawn_eta, app_text_length(drawn_eta)) ==
               cases[i].eta_width);
        assert(downloads_value_width(HOST_FONT_TEXT, drawn_size, app_text_length(drawn_size), drawn_unit,
                                     app_text_length(drawn_unit)) == cases[i].size_width);
        assert(eta_start - size_end >= 16);
        /* The list keeps its complete wording even when the card shortens it. */
        char caption[48];
        left_text(&layout_torrent, caption);
        assert(!strcmp(caption, cases[i].ru ? "\320\276\321\201\321\202\320\260\320\273\320\276\321\201\321"
                                              "\214 100 \321\207 10 \320\274\320\270\320\275"
                                            : "100 h 10 min left"));
    }
    /* The shared decimal writer keeps the first digits when the buffer fills. */
    char       digits[11];
    app_text_t text;
    text_start(&text, digits, 11);
    positive_number(&text, 4294967295u);
    assert(!strcmp(digits, "4294967295"));
    text_start(&text, digits, 5);
    positive_number(&text, 4294967295u);
    assert(!strcmp(digits, "4294"));
    text_start(&text, digits, 11);
    positive_number(&text, 0);
    assert(!strcmp(digits, "0"));
    test_width = 400;
}
