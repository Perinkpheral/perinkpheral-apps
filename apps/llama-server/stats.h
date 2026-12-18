// SPDX-License-Identifier: MIT
/* The arithmetic of llama-server stats, free of the host: model names, the metrics text, the
 * speed between two readings, the totals, the numbers as shown and the order of the list. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MODEL_ID_MAX   63 /* the longest id a picked list keeps whole */
#define SPEED_DECIMALS 1

/* The states of a router's model, as /models names them. */
typedef enum {
    MODEL_UNLOADED,
    MODEL_LOADING,
    MODEL_LOADED,
    MODEL_SLEEPING,
    MODEL_DOWNLOADING,
    MODEL_OTHER,
} model_state_t;

model_state_t model_state_of(const char *value);

/* "unsloth/Qwen4-35B-A3B-GGUF:Q4_K_XL" -> owner "unsloth", name "Qwen4-35B-A3B", quant "Q4_K_XL".
 * A missing part is empty. Each output holds MODEL_ID_MAX + 1 bytes. */
void model_split(const char *id, char *owner, char *name, char *quant);

/* `id` percent-encoded for a query value: what is not a letter, a digit or "-._~" becomes %XX.
 * Returns false if it does not fit `size`. */
bool model_encode(const char *id, char *out, int32_t size);

/* The counters of one model's /metrics answer. Absent counters stay 0. */
typedef struct {
    int64_t  prompt_tokens;    /* llamacpp:prompt_tokens_total */
    int64_t  cached_tokens;    /* llamacpp:prompt_tokens_cached_total */
    int64_t  predicted_tokens; /* llamacpp:tokens_predicted_total */
    int64_t  predicted_ms;     /* llamacpp:tokens_predicted_seconds_total, in milliseconds */
    int64_t  draft_tokens;     /* llamacpp:spec_decode_num_draft_tokens_total */
    int64_t  accepted_tokens;  /* llamacpp:spec_decode_num_accepted_tokens_total */
    int32_t  speed;            /* llamacpp:predicted_tokens_seconds, SPEED_DECIMALS */
    int32_t  processing;       /* llamacpp:requests_processing */
    int32_t  deferred;         /* llamacpp:requests_deferred */
    uint32_t seen;             /* one bit per counter read, METRIC_* */
} metrics_t;

enum {
    METRIC_PREDICTED = 1u << 0,
    METRIC_PREDICTED_MS = 1u << 1,
    METRIC_PROCESSING = 1u << 2,
};
/* A reading is valid when it has the counters the speed and the state are made of. */
#define METRICS_REQUIRED (METRIC_PREDICTED | METRIC_PREDICTED_MS | METRIC_PROCESSING)

/* The Prometheus text read in pieces of any size: a line at a time, the rest skipped. */
#define METRICS_LINE_MAX 96
typedef struct {
    metrics_t values;
    char      line[METRICS_LINE_MAX + 1];
    int32_t   length;
    bool      overlong; /* the current line did not fit and is skipped */
} metrics_reader_t;

void metrics_start(metrics_reader_t *reader);
void metrics_feed(metrics_reader_t *reader, const uint8_t *data, int32_t length);
/* Ends the text; true when the reading is valid. */
bool metrics_finish(metrics_reader_t *reader);

/* Tokens per second between two readings of the same model, SPEED_DECIMALS; -1 when no
 * generation ended between them, or too little for the six digits the server prints. */
int32_t speed_between(const metrics_t *before, const metrics_t *after);

/* part / whole in whole percent, rounded; -1 when whole is 0. */
int32_t percent_of(int64_t part, int64_t whole);

/* The prompt cache: cached tokens of all the prompt tokens, in percent; -1 without prompts. */
int32_t cache_percent(int64_t cached, int64_t processed);

/* Three significant digits with a suffix: 15, 479, 1.23k, 696k, 2.07M, 1.5G. */
void format_count(int64_t value, char *out, int32_t size);

/* A speed with SPEED_DECIMALS: 506 -> "50.6"; 1234 -> "123"; 12345 -> "1235". */
void format_speed(int32_t speed, char *out, int32_t size);

/* Bytes as gigabytes with one decimal: 57724617648 -> "57.7". */
void format_gigabytes(int64_t bytes, char *out, int32_t size);

/* The top of a chart scale: the next of 10, 15, 20, 30, 40, 50, 60, 80, 100, ... at or above `value`. */
int32_t scale_top(int32_t value);

/* The order of the list: busy before idle, loaded before the rest, then by name and quant. */
typedef struct {
    model_state_t state;
    int32_t       processing;
    const char   *name;
    const char   *quant;
} model_order_t;
int32_t model_compare(const model_order_t *a, const model_order_t *b);
