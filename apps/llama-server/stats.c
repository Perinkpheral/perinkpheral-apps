// SPDX-License-Identifier: MIT
#include "stats.h"

#include "app_fixed.h"
#include "app_text.h"

model_state_t model_state_of(const char *value)
{
    static const struct {
        const char   *text;
        model_state_t state;
    } STATES[] = {
        { "loaded", MODEL_LOADED },     { "loading", MODEL_LOADING },         { "unloaded", MODEL_UNLOADED },
        { "sleeping", MODEL_SLEEPING }, { "downloading", MODEL_DOWNLOADING },
    };
    for (int32_t i = 0; i < (int32_t)(sizeof STATES / sizeof STATES[0]); i++) {
        if (app_text_equal(value, STATES[i].text)) {
            return STATES[i].state;
        }
    }
    return MODEL_OTHER;
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

/* Whether `text` of `length` bytes ends with `ending`, letters in any case. */
static bool ends_with(const char *text, int32_t length, const char *ending)
{
    int32_t ending_length = app_text_length(ending);
    if (ending_length > length) {
        return false;
    }
    for (int32_t i = 0; i < ending_length; i++) {
        if (lower(text[length - ending_length + i]) != ending[i]) {
            return false;
        }
    }
    return true;
}

static void copy_part(char *out, const char *from, int32_t length)
{
    if (length > MODEL_ID_MAX) {
        length = MODEL_ID_MAX;
    }
    for (int32_t i = 0; i < length; i++) {
        out[i] = from[i];
    }
    out[length] = '\0';
}

void model_split(const char *id, char *owner, char *name, char *quant)
{
    int32_t length = app_text_length(id), slash = -1, colon = -1;
    for (int32_t i = 0; i < length; i++) {
        if (id[i] == '/' && colon < 0) {
            slash = i;
        } else if (id[i] == ':' && colon < 0) {
            colon = i;
        }
    }
    int32_t start = slash + 1, end = colon >= 0 ? colon : length;
    copy_part(owner, id, slash > 0 ? slash : 0);
    copy_part(quant, id + end + (colon >= 0 ? 1 : 0), colon >= 0 ? length - colon - 1 : 0);
    /* The repository says it holds GGUF files; a file name says it is one. */
    static const char *const ENDINGS[] = { "-gguf", ".gguf" };
    for (int32_t i = 0; i < 2; i++) {
        if (end - start > app_text_length(ENDINGS[i]) && ends_with(id + start, end - start, ENDINGS[i])) {
            end -= app_text_length(ENDINGS[i]);
        }
    }
    copy_part(name, id + start, end - start);
}

bool model_encode(const char *id, char *out, int32_t size)
{
    static const char HEX[] = "0123456789ABCDEF";
    int32_t           at = 0;
    for (const char *c = id; *c; c++) {
        unsigned char byte = (unsigned char)*c;
        bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
                     (byte >= '0' && byte <= '9') || byte == '-' || byte == '.' || byte == '_' || byte == '~';
        if (at + (plain ? 1 : 3) >= size) {
            return false;
        }
        if (plain) {
            out[at++] = (char)byte;
        } else {
            out[at++] = '%';
            out[at++] = HEX[byte >> 4];
            out[at++] = HEX[byte & 15];
        }
    }
    out[at] = '\0';
    return true;
}

void metrics_start(metrics_reader_t *reader)
{
    *reader = (metrics_reader_t){ 0 };
}

static void read_line(metrics_reader_t *reader)
{
    static const struct {
        const char *name;
        int32_t     decimals;
        uint32_t    bit;
    } NAMES[] = {
        { "llamacpp:prompt_tokens_total", 0, 0 },
        { "llamacpp:prompt_tokens_cached_total", 0, 0 },
        { "llamacpp:tokens_predicted_total", 0, METRIC_PREDICTED },
        { "llamacpp:tokens_predicted_seconds_total", 3, METRIC_PREDICTED_MS },
        { "llamacpp:spec_decode_num_draft_tokens_total", 0, 0 },
        { "llamacpp:spec_decode_num_accepted_tokens_total", 0, 0 },
        { "llamacpp:predicted_tokens_seconds", SPEED_DECIMALS, 0 },
        { "llamacpp:requests_processing", 0, METRIC_PROCESSING },
        { "llamacpp:requests_deferred", 0, 0 },
    };
    char   *line = reader->line;
    int32_t space = 0;
    while (line[space] && line[space] != ' ') {
        space++;
    }
    if (line[0] == '#' || line[space] != ' ') {
        return;
    }
    line[space] = '\0';
    const char *text = line + space + 1;
    for (int32_t i = 0; i < (int32_t)(sizeof NAMES / sizeof NAMES[0]); i++) {
        int64_t value;
        if (!app_text_equal(line, NAMES[i].name) || !app_fixed_parse(text, NAMES[i].decimals, &value) ||
            value < 0) {
            continue;
        }
        metrics_t *m = &reader->values;
        int64_t   *counters[] = { &m->prompt_tokens, &m->cached_tokens, &m->predicted_tokens,
                                  &m->predicted_ms,  &m->draft_tokens,  &m->accepted_tokens };
        if (i < 6) {
            *counters[i] = value;
        } else {
            int32_t small = value > INT32_MAX ? INT32_MAX : (int32_t)value;
            *(i == 6 ? &m->speed : i == 7 ? &m->processing : &m->deferred) = small;
        }
        m->seen |= NAMES[i].bit;
        return;
    }
}

void metrics_feed(metrics_reader_t *reader, const uint8_t *data, int32_t length)
{
    for (int32_t i = 0; i < length; i++) {
        char c = (char)data[i];
        if (c == '\n') {
            if (!reader->overlong) {
                reader->line[reader->length] = '\0';
                read_line(reader);
            }
            reader->length = 0;
            reader->overlong = false;
        } else if (c != '\r' && !reader->overlong) {
            if (reader->length < METRICS_LINE_MAX) {
                reader->line[reader->length++] = c;
            } else {
                reader->overlong = true;
            }
        }
    }
}

bool metrics_finish(metrics_reader_t *reader)
{
    if (reader->length && !reader->overlong) {
        reader->line[reader->length] = '\0';
        read_line(reader);
    }
    reader->length = 0;
    return (reader->values.seen & METRICS_REQUIRED) == METRICS_REQUIRED;
}

int32_t speed_between(const metrics_t *before, const metrics_t *after)
{
    int64_t tokens = after->predicted_tokens - before->predicted_tokens;
    int64_t ms = after->predicted_ms - before->predicted_ms;
    /* The server prints six significant digits: a difference under a thousandth of the total is
     * mostly rounding, and the readings are kept apart until it grows. */
    if (tokens <= 0 || ms <= 0 || tokens < after->predicted_tokens / 1000 ||
        ms < after->predicted_ms / 1000) {
        return -1;
    }
    int64_t speed = app_fixed_ratio(tokens * 1000, ms, SPEED_DECIMALS);
    return speed > INT32_MAX ? INT32_MAX : (int32_t)speed;
}

int32_t percent_of(int64_t part, int64_t whole)
{
    if (whole <= 0 || part < 0) {
        return -1;
    }
    /* Large counters are scaled down first so that part * 100 cannot overflow. */
    while (whole > INT64_MAX / 200) {
        whole /= 10;
        part /= 10;
    }
    return (int32_t)((part * 100 + whole / 2) / whole);
}

int32_t cache_percent(int64_t cached, int64_t processed)
{
    if (cached < 0 || processed < 0 || cached > INT64_MAX - processed) {
        return -1;
    }
    return percent_of(cached, cached + processed);
}

void format_count(int64_t value, char *out, int32_t size)
{
    static const char SUFFIXES[] = "kMGTP";
    app_text_t        text;
    app_text_start(&text, out, size);
    if (value < 0) {
        app_text_add(&text, "-");
        return;
    }
    if (value < 1000) {
        app_text_add_number(&text, (int32_t)value);
        return;
    }
    int32_t unit = 0;
    int64_t scale = 1000;
    while (unit < 4 && value >= scale * 1000) {
        scale *= 1000;
        unit++;
    }
    /* Three significant digits; a rounding that adds a digit drops a decimal or moves to the next
     * unit: 9996 is "10.0k", 999600 is "1.00M". */
    int32_t decimals = value >= scale * 100 ? 0 : value >= scale * 10 ? 1 : 2;
    for (;;) {
        int64_t step = scale;
        for (int32_t i = 0; i < decimals; i++) {
            step /= 10;
        }
        int64_t shown = value / step + (value % step >= step - step / 2 ? 1 : 0);
        if (shown < 1000 || (decimals == 0 && unit == 4)) {
            app_text_add_fixed(&text, shown, decimals, 0);
            break;
        }
        if (decimals > 0) {
            decimals--;
        } else {
            unit++;
            scale *= 1000;
            decimals = 2;
        }
    }
    char suffix[2] = { SUFFIXES[unit], '\0' };
    app_text_add(&text, suffix);
}

void format_speed(int32_t speed, char *out, int32_t size)
{
    app_text_t text;
    app_text_start(&text, out, size);
    /* A tenth is shown below 100 tok/s; above it the digits say enough. */
    if (speed < 1000) {
        app_text_add_fixed(&text, speed, SPEED_DECIMALS, 0);
    } else {
        app_text_add_number(&text, (speed + 5) / 10);
    }
}

void format_gigabytes(int64_t bytes, char *out, int32_t size)
{
    app_text_t text;
    app_text_start(&text, out, size);
    const int64_t tenth = 1000000000 / 10;
    app_text_add_fixed(&text, (bytes + tenth / 2) / tenth, 1, 0);
}

int32_t scale_top(int32_t value)
{
    /* Steps close enough that the line fills most of the height. */
    static const int32_t STEPS[] = { 10, 15, 20, 30, 40, 50, 60, 80 };
    for (int64_t magnitude = 1;; magnitude *= 10) {
        for (int32_t i = 0; i < (int32_t)(sizeof STEPS / sizeof STEPS[0]); i++) {
            int64_t top = magnitude * STEPS[i];
            if (top >= value || top >= INT32_MAX / 10) {
                return (int32_t)top;
            }
        }
    }
}

static int32_t compare_text(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = lower(*a), y = lower(*b);
        if (x != y || !x) {
            return (unsigned char)x - (unsigned char)y;
        }
    }
}

/* Loaded models lead, busy before idle; then those on their way, then the rest. */
static int32_t rank(const model_order_t *m)
{
    switch (m->state) {
    case MODEL_LOADED:
        return m->processing > 0 ? 0 : 1;
    case MODEL_LOADING:
        return 2;
    case MODEL_SLEEPING:
        return 3;
    case MODEL_DOWNLOADING:
        return 4;
    default:
        return 5;
    }
}

int32_t model_compare(const model_order_t *a, const model_order_t *b)
{
    int32_t by_rank = rank(a) - rank(b);
    if (by_rank) {
        return by_rank;
    }
    int32_t by_name = compare_text(a->name, b->name);
    return by_name ? by_name : compare_text(a->quant, b->quant);
}
