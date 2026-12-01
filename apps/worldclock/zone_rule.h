/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* A place's time zone as timeapi.io describes it, kept as a recurring rule: the standard
 * offset, and for a zone with daylight saving its offset and the two changes. A change is
 * given in the local time in force before it, as POSIX and tzdata give it. */
typedef struct {
    int32_t month;   /* 1..12 */
    int32_t week;    /* 1..4: that week's weekday; ZONE_LAST_WEEK: the month's last one */
    int32_t weekday; /* 0 is Sunday */
    int32_t minute;  /* minute of the local day */
} zone_change_t;

typedef struct {
    int32_t       standard; /* minutes east of UTC */
    bool          saves;    /* daylight saving */
    int32_t       saving;   /* minutes east of UTC while saving */
    zone_change_t start, end;
} zone_rule_t;

#define ZONE_LAST_WEEK 5
#define ZONE_RULE_TEXT 48 /* zone_rule_write() needs at most this, the terminator included */

/* The rule of an answer: the standard offset in seconds, whether the zone saves, its saving
 * offset in seconds and the two next changes as ISO 8601 UTC instants ("2027-03-28T01:00:00Z").
 * A zone that does not save needs only the standard offset. False when the answer does not make
 * a rule. */
bool zone_rule_from_answer(int32_t standard_seconds, bool saves, int32_t saving_seconds, const char *start,
                           const char *end, zone_rule_t *rule);

/* Minutes east of UTC at a moment. */
int32_t zone_rule_offset(const zone_rule_t *rule, int64_t utc);

/* The rule as text for the store, and back. */
bool zone_rule_write(const zone_rule_t *rule, char *text, int32_t size);
bool zone_rule_read(const char *text, zone_rule_t *rule);
