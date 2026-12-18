// SPDX-License-Identifier: MIT
/* The arithmetic of llama-server stats: names, the metrics text in any pieces, speeds, numbers
 * as shown and the order of the list. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../stats.c"

static void split(const char *id, const char *owner, const char *name, const char *quant)
{
    char o[MODEL_ID_MAX + 1], n[MODEL_ID_MAX + 1], q[MODEL_ID_MAX + 1];
    model_split(id, o, n, q);
    if (strcmp(o, owner) || strcmp(n, name) || strcmp(q, quant)) {
        fprintf(stderr, "%s: %s | %s | %s\n", id, o, n, q);
        assert(false);
    }
}

static void count(int64_t value, const char *expected)
{
    char text[16];
    format_count(value, text, sizeof text);
    if (strcmp(text, expected)) {
        fprintf(stderr, "%lld: %s, not %s\n", (long long)value, text, expected);
        assert(false);
    }
}

static void speed(int32_t value, const char *expected)
{
    char text[16];
    format_speed(value, text, sizeof text);
    assert(!strcmp(text, expected));
}

static const char METRICS[] =
    "# HELP llamacpp:prompt_tokens_total Number of prompt tokens processed.\n"
    "# TYPE llamacpp:prompt_tokens_total counter\n"
    "llamacpp:prompt_tokens_total 2.0707e+06\n"
    "llamacpp:prompt_tokens_cached_total 8.02951e+07\r\n"
    "llamacpp:tokens_predicted_total 696366\n"
    "llamacpp:tokens_predicted_seconds_total 14413.8\n"
    "llamacpp:spec_decode_num_draft_tokens_total 759663\n"
    "llamacpp:spec_decode_num_accepted_tokens_total 442710\n"
    "llamacpp:spec_decode_num_accepted_tokens_per_pos_total{position=\"0\"} 189394\n"
    "llamacpp:predicted_tokens_seconds 50.6273\n"
    "llamacpp:requests_processing 1\n"
    "llamacpp:requests_deferred 2";

static metrics_t read_in_pieces(const char *text, int32_t piece, bool *valid)
{
    metrics_reader_t reader;
    metrics_start(&reader);
    int32_t length = (int32_t)strlen(text);
    for (int32_t at = 0; at < length; at += piece) {
        int32_t size = length - at < piece ? length - at : piece;
        metrics_feed(&reader, (const uint8_t *)text + at, size);
    }
    *valid = metrics_finish(&reader);
    return reader.values;
}

int main(void)
{
    split("unsloth/Qwen4-35B-A3B-GGUF:Q4_K_XL", "unsloth", "Qwen4-35B-A3B", "Q4_K_XL");
    split("Qwen/Qwen3-0.6B-GGUF:Q8_0", "Qwen", "Qwen3-0.6B", "Q8_0");
    split("my-model", "", "my-model", "");
    split("local-model.gguf", "", "local-model", "");
    split("org/name-gguf", "org", "name", "");
    split("-GGUF", "", "-GGUF", ""); /* the ending alone is a name */
    split("a/b:c:d", "a", "b", "c:d");
    split("", "", "", "");

    char encoded[64];
    assert(model_encode("unsloth/Qwen4-35B-A3B-GGUF:Q4_K_XL", encoded, sizeof encoded));
    assert(!strcmp(encoded, "unsloth%2FQwen4-35B-A3B-GGUF%3AQ4_K_XL"));
    assert(model_encode("a b&c~", encoded, sizeof encoded) && !strcmp(encoded, "a%20b%26c~"));
    assert(!model_encode("a/b", encoded, 5)); /* "a%2Fb" and its end do not fit 5 */
    assert(model_encode("a/b", encoded, 6) && !strcmp(encoded, "a%2Fb"));

    assert(model_state_of("loaded") == MODEL_LOADED && model_state_of("sleeping") == MODEL_SLEEPING);
    assert(model_state_of("incomplete") == MODEL_OTHER && model_state_of("") == MODEL_OTHER);

    /* Any piece size reads the same values; labelled series and comments are skipped. */
    for (int32_t piece = 1; piece <= (int32_t)sizeof METRICS; piece++) {
        bool      valid;
        metrics_t m = read_in_pieces(METRICS, piece, &valid);
        assert(valid);
        assert(m.prompt_tokens == 2070700 && m.cached_tokens == 80295100);
        assert(m.predicted_tokens == 696366 && m.predicted_ms == 14413800);
        assert(m.draft_tokens == 759663 && m.accepted_tokens == 442710);
        assert(m.speed == 506 && m.processing == 1 && m.deferred == 2);
    }
    /* Without the counters the speed and the state are made of, a reading is not valid. */
    bool valid;
    read_in_pieces("llamacpp:prompt_tokens_total 5\n", 7, &valid);
    assert(!valid);
    read_in_pieces("<html>Not Found</html>", 4, &valid);
    assert(!valid);
    /* A line too long to keep is skipped whole, not read by its tail. */
    char long_line[400];
    snprintf(
        long_line, sizeof long_line,
        "llamacpp:x%0200d 1\nllamacpp:tokens_predicted_total 7\nllamacpp:tokens_predicted_seconds_total 1\n"
        "llamacpp:requests_processing 0\n",
        0);
    metrics_t m = read_in_pieces(long_line, 13, &valid);
    assert(valid && m.predicted_tokens == 7 && m.predicted_ms == 1000 && m.processing == 0);
    /* Negative or malformed values are not taken. */
    m = read_in_pieces("llamacpp:tokens_predicted_total -3\nllamacpp:tokens_predicted_total x\n", 5, &valid);
    assert(!valid && m.predicted_tokens == 0);

    metrics_t before = { .predicted_tokens = 1000, .predicted_ms = 20000 };
    metrics_t after = { .predicted_tokens = 1506, .predicted_ms = 30000 };
    assert(speed_between(&before, &after) == 506);
    assert(speed_between(&after, &after) == -1);  /* nothing ended between the readings */
    assert(speed_between(&after, &before) == -1); /* the model was loaded again: counters restarted */
    /* Six printed digits: 2.07070e+07 and 2.07071e+07 differ by rounding as much as by tokens. */
    metrics_t large = { .predicted_tokens = 20707000, .predicted_ms = 400000000 };
    metrics_t step = { .predicted_tokens = 20707100, .predicted_ms = 400002000 };
    assert(speed_between(&large, &step) == -1);
    metrics_t enough = { .predicted_tokens = 20737000, .predicted_ms = 400600000 };
    assert(speed_between(&large, &enough) == 500);

    assert(percent_of(442710, 759663) == 58 && percent_of(1, 0) == -1 && percent_of(0, 5) == 0);
    assert(percent_of(INT64_MAX / 2, INT64_MAX / 2) == 100);
    assert(cache_percent(80295100, 2070700) == 97 && cache_percent(0, 0) == -1 && cache_percent(0, 479) == 0);
    assert(cache_percent(INT64_MAX, 1) == -1);

    count(0, "0");
    count(15, "15");
    count(999, "999");
    count(1000, "1.00k");
    count(1234, "1.23k");
    count(9996, "10.0k");
    count(99950, "100k");
    count(696366, "696k");
    count(999600, "1.00M");
    count(2070700, "2.07M");
    count(80295100, "80.3M");
    count(1500000000, "1.50G");
    count(INT64_MAX, "9223P");
    count(-1, "-");

    speed(0, "0.0");
    speed(506, "50.6");
    speed(999, "99.9");
    speed(1000, "100");
    speed(12345, "1235");

    char gigabytes[16];
    format_gigabytes(24422034944LL + 26989948928LL + 6312633776LL, gigabytes, sizeof gigabytes);
    assert(!strcmp(gigabytes, "57.7"));
    format_gigabytes(633495552LL + 939524096LL + 37828616LL, gigabytes, sizeof gigabytes);
    assert(!strcmp(gigabytes, "1.6"));

    assert(scale_top(0) == 10 && scale_top(10) == 10 && scale_top(11) == 15 && scale_top(51) == 60);
    assert(scale_top(81) == 100 && scale_top(101) == 150 && scale_top(INT32_MAX) > 0);

    model_order_t busy = { MODEL_LOADED, 1, "Zeta", "Q8_0" }, idle = { MODEL_LOADED, 0, "Alpha", "Q8_0" };
    model_order_t sleeping = { MODEL_SLEEPING, 0, "Alpha", "" }, a4 = { MODEL_UNLOADED, 0, "alpha", "Q4" };
    model_order_t a8 = { MODEL_UNLOADED, 0, "Alpha", "Q8" }, other = { MODEL_OTHER, 0, "Aaa", "" };
    assert(model_compare(&busy, &idle) < 0 && model_compare(&idle, &sleeping) < 0);
    assert(model_compare(&sleeping, &a4) < 0 && model_compare(&a4, &a8) < 0 && model_compare(&a8, &a4) > 0);
    assert(model_compare(&a8, &other) > 0 && model_compare(&a4, &a4) == 0);
    puts("llama-server stats: ok");
    return 0;
}
