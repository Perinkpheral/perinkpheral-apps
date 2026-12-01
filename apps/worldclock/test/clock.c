/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#include "../worldclock.c"
#include "../zones.c"
#include "standin.h"

/* The four places the page fills, in the order of their settings. */
static void choose(const char *first, const char *second, const char *third, const char *fourth)
{
    standin_set("city1", first);
    standin_set("city2", second);
    standin_set("city3", third);
    standin_set("city4", fourth);
}

/* One frame, and the times it shows, in the order of the rows. */
static void drawn_times(char rows[CITIES_MAX][8])
{
    standin_draw();
    for (int32_t row = 0; row < CITIES_MAX; row++) {
        rows[row][0] = '\0';
    }
    /* The clock of each row is the frame's HH:MM, in the order the rows were drawn. */
    const char *at = standin()->draw_text;
    int32_t     row = 0;
    for (const char *scan = at; *scan != '\0' && row < CITIES_MAX; scan++) {
        if (scan[0] >= '0' && scan[0] <= '9' && scan[1] >= '0' && scan[1] <= '9' && scan[2] == ':' &&
            scan[3] >= '0' && scan[3] <= '9' && scan[4] >= '0' && scan[4] <= '9') {
            memcpy(rows[row], scan, 5);
            rows[row][5] = '\0';
            row++;
            scan += 4;
        }
    }
}

/* A chosen city receives the time of its own zone, and only its own. */
static void chosen_city_gets_its_time(void)
{
    choose("London", "Tokyo", "Kathmandu", "Atlantis");
    standin_draw();
    assert(strstr(standin()->draw_text, "16:00") != NULL); /* London, UTC in November. */
    assert(strstr(standin()->draw_text, "01:00") != NULL); /* Tokyo, +9, the day after. */
    assert(strstr(standin()->draw_text, "21:45") != NULL); /* Kathmandu, +5:45. */
    assert(strstr(standin()->draw_text, "Atlantis") != NULL);
    assert(strstr(standin()->draw_text, "?") != NULL); /* Unknown keeps its row, without a time. */
    assert(strstr(standin()->draw_text, "Monday +1") != NULL);
}

/* The page stores the name alone, but a value carrying its region still names the place. */
static void a_full_place_name_gets_its_time(void)
{
    choose("Saint Petersburg, Saint Petersburg, Russia", "", "", "");
    standin_draw();
    assert(strstr(standin()->draw_text, "19:00") != NULL);
    assert(strstr(standin()->draw_text, "Saint Petersburg") != NULL);
}

/* Choosing another city moves that row's time; the others keep theirs. */
static void a_different_choice_gets_a_different_time(void)
{
    char before[CITIES_MAX][8], after[CITIES_MAX][8];
    choose("London", "Tokyo", "", "");
    drawn_times(before);
    assert(!strcmp(before[0], "16:00") && !strcmp(before[1], "01:00"));
    choose("London", "Moscow", "", "");
    drawn_times(after);
    assert(!strcmp(after[0], "16:00")); /* untouched */
    assert(!strcmp(after[1], "19:00")); /* the city the user picked instead */
    assert(strcmp(before[1], after[1]) != 0);
}

/* A place left unset takes no row: the rows are the chosen places, not the settings. */
static void unset_places_leave_no_row(void)
{
    choose("London", "", "Tokyo", "");
    char rows[CITIES_MAX][8];
    drawn_times(rows);
    assert(!strcmp(rows[0], "16:00") && !strcmp(rows[1], "01:00"));
    assert(rows[2][0] == '\0');
    standin_draw();
    assert(strstr(standin()->draw_text, "Kathmandu") == NULL);
}

/* Names match without regard to case, as they did in the typed list. */
static void a_name_in_any_case_gets_its_time(void)
{
    choose("mOsCoW", "", "", "");
    standin_draw();
    assert(strstr(standin()->draw_text, "19:00") != NULL);
}

/* Nothing chosen: the standard notice, not a frame of empty rows. */
static void nothing_chosen(void)
{
    choose("", "", "", "");
    standin_draw();
    assert(standin()->visible_failure);
}

int main(void)
{
    standin_reset();
    standin_handlers.on_draw = app_on_draw;
    standin()->now = 1795968030; /* 2026-11-29 16:00:30 UTC. */
    standin()->zone_offset = 0;
    app_on_focus();
    assert(standin_timer_left(MINUTE_TIMER) == 30000);
    chosen_city_gets_its_time();
    a_full_place_name_gets_its_time();
    a_different_choice_gets_a_different_time();
    unset_places_leave_no_row();
    a_name_in_any_case_gets_its_time();

    standin()->zone_offset = 14 * 3600;
    choose("London", "Tokyo", "Kathmandu", "");
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    standin_draw();
    assert(strstr(standin()->draw_text, "Sunday -1") != NULL);

    standin_set("city1", "mOsCoW");
    app_on_settings();
    standin_draw();
    assert(strstr(standin()->draw_text, "19:00") != NULL);

    standin()->now = 0;
    app_on_intent(HOST_INTENT_TIME_CHANGED);
    assert(standin_timer_left(MINUTE_TIMER) == RETRY_MS);
    standin_draw();
    assert(standin()->visible_failure);

    standin()->now = 1795968030;
    nothing_chosen();
    return 0;
}
