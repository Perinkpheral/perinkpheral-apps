/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#include "../worldclock.c"
#include "../zone_rule.c"
#include "standin.h"

/* timeapi.io's answers of 2026-12-01 for the places, cut to the picked members. */
#define LONDON                                                                                               \
    "{\"standardUtcOffset\":{\"seconds\":0},\"hasDayLightSaving\":true,\"dstInterval\":{\"dstOffsetToUtc\":" \
    "{\"seconds\":3600},\"dstStart\":\"2027-03-28T01:00:00Z\",\"dstEnd\":\"2027-10-31T01:00:00Z\"}}"
#define NEW_YORK                                                                                             \
    "{\"standardUtcOffset\":{\"seconds\":-18000},\"hasDayLightSaving\":true,\"dstInterval\":"                \
    "{\"dstOffsetToUtc\":{\"seconds\":-14400},\"dstStart\":\"2027-03-14T07:00:00Z\",\"dstEnd\":"             \
    "\"2027-11-07T06:00:00Z\"}}"
#define SYDNEY                                                                                               \
    "{\"standardUtcOffset\":{\"seconds\":36000},\"hasDayLightSaving\":true,\"dstInterval\":"                 \
    "{\"dstOffsetToUtc\":{\"seconds\":39600},\"dstStart\":\"2026-10-03T16:00:00.0000000Z\",\"dstEnd\":"      \
    "\"2027-04-03T16:00:00Z\"}}"
#define TOKYO "{\"standardUtcOffset\":{\"seconds\":32400},\"hasDayLightSaving\":false,\"dstInterval\":null}"
#define KATHMANDU                                                                                            \
    "{\"standardUtcOffset\":{\"seconds\":20700},\"hasDayLightSaving\":false,\"dstInterval\":null}"
#define MOSCOW "{\"standardUtcOffset\":{\"seconds\":10800},\"hasDayLightSaving\":false,\"dstInterval\":null}"

#define NOW 1795968030 /* 2026-11-29 16:00:30 UTC */

static const char *const LATITUDES[] = { "51.5074", "35.6762", "27.7172", "40.7128" };

/* A place as the page stores it: its name and the two numbers; an empty name unsets it. */
static void choose(int32_t slot, const char *name, const char *latitude, const char *longitude)
{
    standin_set(CITY_KEYS[slot], name);
    standin_set(LATITUDE_KEYS[slot], latitude);
    standin_set(LONGITUDE_KEYS[slot], longitude);
}

/* Whether the place asked: poll_run() calls within a second of each other wait for it. */
static bool asked(int32_t slot)
{
    for (int32_t tries = 0; tries < 4; tries++) {
        if (standin_poll_take(slot)) {
            return true;
        }
        standin_pass(1100);
    }
    return false;
}

static void answer(int32_t slot, const char *body)
{
    standin_picked(slot, -1, 200, body, (int32_t)strlen(body));
}

static int32_t offset_at(const char *body, int64_t utc)
{
    choose(0, "Place", "1.0", "2.0");
    answer(0, body);
    zone_rule_t rule;
    assert(place_rule(0, &rule));
    return zone_rule_offset(&rule, utc);
}

static int64_t at(int32_t year, int32_t month, int32_t day, int32_t hour, int32_t minute)
{
    return (int64_t)app_days_from_date(year, month, day) * 86400 + hour * 3600 + minute * 60;
}

/* The changes read back as tzdata writes them, in the local time before each. */
static void rules_follow_tzdata(void)
{
    zone_rule_t rule;
    assert(zone_rule_from_answer(0, true, 3600, "2027-03-28T01:00:00Z", "2027-10-31T01:00:00Z", &rule));
    assert(rule.start.month == 3 && rule.start.week == ZONE_LAST_WEEK && rule.start.weekday == 0 &&
           rule.start.minute == 60);
    assert(rule.end.month == 10 && rule.end.week == ZONE_LAST_WEEK && rule.end.minute == 120);
    assert(
        zone_rule_from_answer(-18000, true, -14400, "2027-03-14T07:00:00Z", "2027-11-07T06:00:00Z", &rule));
    assert(rule.start.month == 3 && rule.start.week == 2 && rule.start.minute == 120);
    assert(rule.end.month == 11 && rule.end.week == 1 && rule.end.minute == 120);
    /* Sydney changes on a Sunday that is still Saturday in UTC. */
    assert(zone_rule_from_answer(36000, true, 39600, "2026-10-03T16:00:00Z", "2027-04-03T16:00:00Z", &rule));
    assert(rule.start.month == 10 && rule.start.week == 1 && rule.start.weekday == 0 &&
           rule.start.minute == 120);
    assert(rule.end.month == 4 && rule.end.week == 1 && rule.end.weekday == 0 && rule.end.minute == 180);

    char        text[ZONE_RULE_TEXT];
    zone_rule_t back;
    assert(zone_rule_write(&rule, text, sizeof text) && zone_rule_read(text, &back));
    assert(!memcmp(&rule, &back, sizeof rule));
    assert(zone_rule_from_answer(20700, false, 0, NULL, NULL, &rule) && !rule.saves && rule.standard == 345);
    assert(zone_rule_write(&rule, text, sizeof text) && !strcmp(text, "345"));
    assert(!zone_rule_from_answer(0, true, 3600, "soon", "2027-10-31T01:00:00Z", &rule));
    assert(!zone_rule_read("1,2,13.1.0/0,4.1.0/0", &back));
}

/* Daylight saving comes and goes every year, not only in the year of the answer. */
static void saving_recurs(void)
{
    assert(offset_at(LONDON, at(2027, 3, 28, 0, 59)) == 0);
    assert(offset_at(LONDON, at(2027, 3, 28, 1, 0)) == 60);
    assert(offset_at(LONDON, at(2028, 3, 26, 0, 59)) == 0); /* the last Sunday of March 2028 */
    assert(offset_at(LONDON, at(2028, 3, 26, 1, 0)) == 60);
    assert(offset_at(LONDON, at(2028, 10, 29, 0, 59)) == 60);
    assert(offset_at(LONDON, at(2028, 10, 29, 1, 0)) == 0);
    assert(offset_at(NEW_YORK, at(2028, 3, 12, 6, 59)) == -300); /* the second Sunday */
    assert(offset_at(NEW_YORK, at(2028, 3, 12, 7, 0)) == -240);
    assert(offset_at(NEW_YORK, at(2028, 11, 5, 6, 0)) == -300); /* the first Sunday */
    assert(offset_at(SYDNEY, at(2027, 1, 15, 0, 0)) == 660);
    assert(offset_at(SYDNEY, at(2027, 7, 15, 0, 0)) == 600);
    assert(offset_at(SYDNEY, at(2028, 4, 1, 15, 59)) == 660); /* until the first Sunday of April */
    assert(offset_at(SYDNEY, at(2028, 4, 1, 16, 0)) == 600);
    assert(offset_at(TOKYO, at(2028, 7, 1, 0, 0)) == 540);
}

/* A chosen place asks once; its answer gives its row the time of its own zone. */
static void chosen_places_get_their_time(void)
{
    choose(0, "London", LATITUDES[0], "-0.1278");
    choose(1, "Tokyo", LATITUDES[1], "139.6503");
    choose(2, "Kathmandu", LATITUDES[2], "85.3240");
    choose(3, "", "", "");
    for (int32_t slot = 0; slot < CITIES_MAX; slot++) {
        file_write(ZONE_FILES[slot], app_text_length(ZONE_FILES[slot]), 0, "", 0);
        while (standin_poll_take(slot)) {
        }
    }
    standin_settings();
    assert(asked(0) && asked(1) && asked(2) && !asked(3));
    standin_draw();
    assert(strstr(standin()->draw_text, "London") != NULL && strstr(standin()->draw_text, "?") != NULL);
    answer(0, LONDON);
    answer(1, TOKYO);
    answer(2, KATHMANDU);
    standin_draw();
    assert(strstr(standin()->draw_text, "16:00") != NULL); /* London, GMT in November */
    assert(strstr(standin()->draw_text, "01:00") != NULL); /* Tokyo, the day after */
    assert(strstr(standin()->draw_text, "21:45") != NULL); /* Kathmandu, +5:45 */
    assert(strstr(standin()->draw_text, "Monday +1") != NULL);
    assert(strstr(standin()->draw_text, "?") == NULL);
    /* Settings saved again with the same places ask nothing. */
    standin_settings();
    assert(!asked(0) && !asked(1) && !asked(2));
}

/* A place moved elsewhere drops its rule and asks again; the others keep theirs. */
static void a_moved_place_asks_again(void)
{
    choose(1, "Moscow", "55.7558", "37.6173");
    standin_settings();
    assert(!asked(0) && asked(1));
    zone_rule_t rule;
    assert(place_rule(0, &rule) && !place_rule(1, &rule));
    answer(1, MOSCOW);
    standin_draw();
    assert(strstr(standin()->draw_text, "19:00") != NULL && strstr(standin()->draw_text, "16:00") != NULL);
}

/* A failed or unusable answer keeps nothing: the row waits, and focus asks again. */
static void a_failed_answer_keeps_nothing(void)
{
    choose(3, "New York", LATITUDES[3], "-74.0060");
    standin_settings();
    assert(asked(3));
    standin_picked(3, -1, 502, "", 0);
    zone_rule_t rule;
    assert(!place_rule(3, &rule));
    answer(3, "{\"standardUtcOffset\":{\"seconds\":0},\"hasDayLightSaving\":true,\"dstInterval\":null}");
    assert(!place_rule(3, &rule));
    standin_focus();
    assert(asked(3));
    answer(3, NEW_YORK);
    assert(place_rule(3, &rule) && rule.saves);
}

/* A place left unset takes no row; nothing chosen draws the standard notice. */
static void unset_places(void)
{
    choose(0, "London", LATITUDES[0], "-0.1278");
    choose(1, "", "", "");
    choose(2, "Tokyo", LATITUDES[1], "139.6503");
    choose(3, "", "", "");
    standin_draw();
    assert(strstr(standin()->draw_text, "Kathmandu") == NULL &&
           strstr(standin()->draw_text, "Moscow") == NULL);
    for (int32_t slot = 0; slot < CITIES_MAX; slot++) {
        choose(slot, "", "", "");
    }
    standin_draw();
    assert(standin()->visible_failure);
}

int main(void)
{
    standin_reset();
    standin_handlers.on_draw = app_on_draw;
    standin_handlers.on_picked = app_on_picked;
    standin_handlers.on_settings = app_on_settings;
    standin_handlers.on_focus = app_on_focus;
    standin()->now = NOW;
    standin()->zone_offset = 0;
    app_on_focus();
    assert(standin_timer_left(MINUTE_TIMER) == 30000);
    rules_follow_tzdata();
    saving_recurs();
    chosen_places_get_their_time();
    a_moved_place_asks_again();
    a_failed_answer_keeps_nothing();

    standin()->zone_offset = 14 * 3600;
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    standin_draw();
    assert(strstr(standin()->draw_text, "Sunday -1") != NULL);

    standin()->now = 0;
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    assert(standin_timer_left(MINUTE_TIMER) == RETRY_MS);
    standin_draw();
    assert(standin()->visible_failure);

    standin()->now = NOW;
    unset_places();
    return 0;
}
