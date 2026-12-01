/* SPDX-License-Identifier: MIT */
#include "zone_rule.h"

#include <stddef.h>
#include "app_days.h"
#include "app_text.h"

#define SECONDS_PER_MINUTE 60
#define SECONDS_PER_DAY    86400
#define MINUTES_PER_DAY    1440
#define DAYS_PER_WEEK      7

/* Day 0, 1 January 1970, was a Thursday. */
static int32_t weekday_of(int32_t days)
{
    return ((days + 4) % DAYS_PER_WEEK + DAYS_PER_WEEK) % DAYS_PER_WEEK;
}

static int64_t floor_divide(int64_t value, int64_t by)
{
    int64_t quotient = value / by;
    return value % by < 0 ? quotient - 1 : quotient;
}

/* `count` decimal digits at `text`; -1 when one is missing. */
static int32_t digits(const char *text, int32_t count)
{
    int32_t value = 0;
    for (int32_t i = 0; i < count; i++) {
        if (text[i] < '0' || text[i] > '9') {
            return -1;
        }
        value = value * 10 + (text[i] - '0');
    }
    return value;
}

/* "2027-03-28T01:00:00Z" and the like, seconds and fractions ignored; false otherwise. */
static bool parse_instant(const char *text, int64_t *utc)
{
    if (text == NULL || app_text_length(text) < 16 || text[4] != '-' || text[7] != '-' || text[10] != 'T' ||
        text[13] != ':') {
        return false;
    }
    int32_t year = digits(text, 4), month = digits(text + 5, 2), day = digits(text + 8, 2);
    int32_t hour = digits(text + 11, 2), minute = digits(text + 14, 2);
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 ||
        minute < 0 || minute > 59) {
        return false;
    }
    *utc = (int64_t)app_days_from_date(year, month, day) * SECONDS_PER_DAY + hour * 3600 + minute * 60;
    return true;
}

static int32_t days_in_month(int32_t year, int32_t month)
{
    int32_t next_year = month == 12 ? year + 1 : year, next_month = month == 12 ? 1 : month + 1;
    return app_days_from_date(next_year, next_month, 1) - app_days_from_date(year, month, 1);
}

/* The change a moment makes, read in the local time of the offset before it. A weekday whose
 * next week falls in the next month is the month's last: tzdata writes such changes as
 * "lastSun", and the fourth one of some years is the last of others. */
static zone_change_t change_at(int64_t utc, int32_t minutes_before)
{
    int64_t local = utc + (int64_t)minutes_before * SECONDS_PER_MINUTE;
    int32_t days = (int32_t)floor_divide(local, SECONDS_PER_DAY);
    int32_t year, month, day;
    app_date_from_days(days, &year, &month, &day);
    zone_change_t change = {
        .month = month,
        .week = day + DAYS_PER_WEEK > days_in_month(year, month) ? ZONE_LAST_WEEK
                                                                 : (day - 1) / DAYS_PER_WEEK + 1,
        .weekday = weekday_of(days),
        .minute = (int32_t)(floor_divide(local, SECONDS_PER_MINUTE) - (int64_t)days * MINUTES_PER_DAY),
    };
    return change;
}

bool zone_rule_from_answer(int32_t standard_seconds, bool saves, int32_t saving_seconds, const char *start,
                           const char *end, zone_rule_t *rule)
{
    if (standard_seconds % SECONDS_PER_MINUTE != 0) {
        return false;
    }
    *rule = (zone_rule_t){ .standard = standard_seconds / SECONDS_PER_MINUTE };
    if (!saves) {
        return true;
    }
    int64_t start_utc, end_utc;
    if (saving_seconds % SECONDS_PER_MINUTE != 0 || saving_seconds == standard_seconds ||
        !parse_instant(start, &start_utc) || !parse_instant(end, &end_utc)) {
        return false;
    }
    rule->saves = true;
    rule->saving = saving_seconds / SECONDS_PER_MINUTE;
    rule->start = change_at(start_utc, rule->standard);
    rule->end = change_at(end_utc, rule->saving);
    return true;
}

/* The moment of a change in a year, from the local time of the offset before it. */
static int64_t change_moment(const zone_change_t *change, int32_t year, int32_t minutes_before)
{
    int32_t day;
    if (change->week == ZONE_LAST_WEEK) {
        day = app_days_from_date(year, change->month, days_in_month(year, change->month));
        day -= (weekday_of(day) - change->weekday + DAYS_PER_WEEK) % DAYS_PER_WEEK;
    } else {
        day = app_days_from_date(year, change->month, 1 + (change->week - 1) * DAYS_PER_WEEK);
        day += (change->weekday - weekday_of(day) + DAYS_PER_WEEK) % DAYS_PER_WEEK;
    }
    return (int64_t)day * SECONDS_PER_DAY + (int64_t)(change->minute - minutes_before) * SECONDS_PER_MINUTE;
}

int32_t zone_rule_offset(const zone_rule_t *rule, int64_t utc)
{
    if (!rule->saves) {
        return rule->standard;
    }
    int32_t year, month, day;
    app_date_from_days(
        (int32_t)floor_divide(utc + (int64_t)rule->standard * SECONDS_PER_MINUTE, SECONDS_PER_DAY), &year,
        &month, &day);
    int64_t start = change_moment(&rule->start, year, rule->standard);
    int64_t end = change_moment(&rule->end, year, rule->saving);
    /* South of the equator the saving runs across the new year. */
    bool saving = start < end ? utc >= start && utc < end : utc >= start || utc < end;
    return saving ? rule->saving : rule->standard;
}

static void add_change(app_text_t *text, const zone_change_t *change)
{
    app_text_add(text, ",");
    app_text_add_number(text, change->month);
    app_text_add(text, ".");
    app_text_add_number(text, change->week);
    app_text_add(text, ".");
    app_text_add_number(text, change->weekday);
    app_text_add(text, "/");
    app_text_add_number(text, change->minute);
}

/* "<standard>" or "<standard>,<saving>,<month>.<week>.<weekday>/<minute>,..." in minutes. */
bool zone_rule_write(const zone_rule_t *rule, char *text, int32_t size)
{
    if (size < ZONE_RULE_TEXT) {
        return false;
    }
    app_text_t out;
    app_text_start(&out, text, size);
    app_text_add_number(&out, rule->standard);
    if (rule->saves) {
        app_text_add(&out, ",");
        app_text_add_number(&out, rule->saving);
        add_change(&out, &rule->start);
        add_change(&out, &rule->end);
    }
    return true;
}

/* A signed decimal number up to `stop`; advances `at`. */
static bool read_number(const char **at, char stop, int32_t *value)
{
    const char *scan = *at;
    bool        negative = *scan == '-';
    if (negative) {
        scan++;
    }
    int32_t number = 0, count = 0;
    for (; *scan >= '0' && *scan <= '9' && count < 6; scan++, count++) {
        number = number * 10 + (*scan - '0');
    }
    if (count == 0 || *scan != stop) {
        return false;
    }
    *value = negative ? -number : number;
    *at = stop == '\0' ? scan : scan + 1;
    return true;
}

static bool read_change(const char **at, char stop, zone_change_t *change)
{
    return read_number(at, '.', &change->month) && read_number(at, '.', &change->week) &&
           read_number(at, '/', &change->weekday) && read_number(at, stop, &change->minute) &&
           change->month >= 1 && change->month <= 12 && change->week >= 1 && change->week <= ZONE_LAST_WEEK &&
           change->weekday >= 0 && change->weekday < DAYS_PER_WEEK && change->minute >= 0 &&
           change->minute < 2 * MINUTES_PER_DAY;
}

bool zone_rule_read(const char *text, zone_rule_t *rule)
{
    const char *at = text;
    *rule = (zone_rule_t){ 0 };
    if (text == NULL) {
        return false;
    }
    const char *comma = text;
    while (*comma != '\0' && *comma != ',') {
        comma++;
    }
    if (*comma == '\0') {
        return read_number(&at, '\0', &rule->standard);
    }
    rule->saves = true;
    return read_number(&at, ',', &rule->standard) && read_number(&at, ',', &rule->saving) &&
           read_change(&at, ',', &rule->start) && read_change(&at, '\0', &rule->end);
}
