/* SPDX-License-Identifier: MIT */
#include <stdbool.h>
#include <stddef.h>
#include "app_days.h"
#include "zones.h"

/* IANA tzdata 2026f, current rules from 2026 onward; see README.md. */
static const city_t cities[] = {
    { "London", 0, ZONE_EU },
    { "Dublin", 0, ZONE_EU },
    { "Lisbon", 0, ZONE_EU },
    { "Paris", 60, ZONE_EU },
    { "Madrid", 60, ZONE_EU },
    { "Rome", 60, ZONE_EU },
    { "Berlin", 60, ZONE_EU },
    { "Amsterdam", 60, ZONE_EU },
    { "Brussels", 60, ZONE_EU },
    { "Vienna", 60, ZONE_EU },
    { "Prague", 60, ZONE_EU },
    { "Warsaw", 60, ZONE_EU },
    { "Budapest", 60, ZONE_EU },
    { "Stockholm", 60, ZONE_EU },
    { "Oslo", 60, ZONE_EU },
    { "Copenhagen", 60, ZONE_EU },
    { "Helsinki", 120, ZONE_EU },
    { "Athens", 120, ZONE_EU },
    { "Bucharest", 120, ZONE_EU },
    { "Sofia", 120, ZONE_EU },
    { "Kyiv", 120, ZONE_EU },
    { "Minsk", 180, ZONE_FIXED },
    { "Moscow", 180, ZONE_FIXED },
    { "Saint Petersburg", 180, ZONE_FIXED },
    { "Istanbul", 180, ZONE_FIXED },
    { "Tbilisi", 240, ZONE_FIXED },
    { "Yerevan", 240, ZONE_FIXED },
    { "Baku", 240, ZONE_FIXED },
    { "New York", -300, ZONE_US },
    { "Washington", -300, ZONE_US },
    { "Chicago", -360, ZONE_US },
    { "Houston", -360, ZONE_US },
    { "Denver", -420, ZONE_US },
    { "Los Angeles", -480, ZONE_US },
    { "San Francisco", -480, ZONE_US },
    { "Seattle", -480, ZONE_US },
    { "Phoenix", -420, ZONE_FIXED },
    { "Anchorage", -540, ZONE_US },
    { "Honolulu", -600, ZONE_FIXED },
    { "Toronto", -300, ZONE_US },
    { "Montreal", -300, ZONE_US },
    { "Ottawa", -300, ZONE_US },
    { "Vancouver", -480, ZONE_CANADA_2026 },
    { "Edmonton", -420, ZONE_CANADA_2026 },
    { "Winnipeg", -360, ZONE_CANADA_2026 },
    { "St. John's", -210, ZONE_US },
    { "Mexico City", -360, ZONE_FIXED },
    { "Bogota", -300, ZONE_FIXED },
    { "Lima", -300, ZONE_FIXED },
    { "Quito", -300, ZONE_FIXED },
    { "Caracas", -240, ZONE_FIXED },
    { "Santiago", -240, ZONE_CHILE },
    { "Buenos Aires", -180, ZONE_FIXED },
    { "Sao Paulo", -180, ZONE_FIXED },
    { "Rio de Janeiro", -180, ZONE_FIXED },
    { "Reykjavik", 0, ZONE_FIXED },
    { "Casablanca", 60, ZONE_MOROCCO },
    { "Rabat", 60, ZONE_MOROCCO },
    { "Algiers", 60, ZONE_FIXED },
    { "Tunis", 60, ZONE_FIXED },
    { "Cairo", 120, ZONE_EGYPT },
    { "Lagos", 60, ZONE_FIXED },
    { "Accra", 0, ZONE_FIXED },
    { "Dakar", 0, ZONE_FIXED },
    { "Kinshasa", 60, ZONE_FIXED },
    { "Nairobi", 180, ZONE_FIXED },
    { "Addis Ababa", 180, ZONE_FIXED },
    { "Johannesburg", 120, ZONE_FIXED },
    { "Cape Town", 120, ZONE_FIXED },
    { "Antananarivo", 180, ZONE_FIXED },
    { "Dubai", 240, ZONE_FIXED },
    { "Riyadh", 180, ZONE_FIXED },
    { "Baghdad", 180, ZONE_FIXED },
    { "Tehran", 210, ZONE_FIXED },
    { "Jerusalem", 120, ZONE_ISRAEL },
    { "Beirut", 120, ZONE_LEBANON },
    { "Amman", 180, ZONE_FIXED },
    { "Kabul", 270, ZONE_FIXED },
    { "Karachi", 300, ZONE_FIXED },
    { "Delhi", 330, ZONE_FIXED },
    { "Mumbai", 330, ZONE_FIXED },
    { "Kolkata", 330, ZONE_FIXED },
    { "Kathmandu", 345, ZONE_FIXED },
    { "Dhaka", 360, ZONE_FIXED },
    { "Almaty", 300, ZONE_FIXED },
    { "Astana", 300, ZONE_FIXED },
    { "Tashkent", 300, ZONE_FIXED },
    { "Yangon", 390, ZONE_FIXED },
    { "Bangkok", 420, ZONE_FIXED },
    { "Hanoi", 420, ZONE_FIXED },
    { "Jakarta", 420, ZONE_FIXED },
    { "Singapore", 480, ZONE_FIXED },
    { "Kuala Lumpur", 480, ZONE_FIXED },
    { "Manila", 480, ZONE_FIXED },
    { "Beijing", 480, ZONE_FIXED },
    { "Shanghai", 480, ZONE_FIXED },
    { "Hong Kong", 480, ZONE_FIXED },
    { "Taipei", 480, ZONE_FIXED },
    { "Seoul", 540, ZONE_FIXED },
    { "Tokyo", 540, ZONE_FIXED },
    { "Ulaanbaatar", 480, ZONE_FIXED },
    { "Novosibirsk", 420, ZONE_FIXED },
    { "Vladivostok", 600, ZONE_FIXED },
    { "Sydney", 600, ZONE_AUSTRALIA },
    { "Melbourne", 600, ZONE_AUSTRALIA },
    { "Canberra", 600, ZONE_AUSTRALIA },
    { "Adelaide", 570, ZONE_AUSTRALIA },
    { "Brisbane", 600, ZONE_FIXED },
    { "Perth", 480, ZONE_FIXED },
    { "Lord Howe Island", 630, ZONE_LORD_HOWE },
    { "Auckland", 720, ZONE_NEW_ZEALAND },
    { "Wellington", 720, ZONE_NEW_ZEALAND },
    { "Chatham Islands", 765, ZONE_CHATHAM },
    { "Suva", 720, ZONE_FIXED },
    { "Port Moresby", 600, ZONE_FIXED },
    { "Apia", 780, ZONE_FIXED },
    { "McMurdo", 720, ZONE_NEW_ZEALAND },
};

/* City names are ASCII: list setting items are printable ASCII. */
static uint32_t folded_character(const unsigned char **text)
{
    uint32_t value = *(*text)++;
    if (value >= 'A' && value <= 'Z') {
        value += 'a' - 'A';
    }
    return value;
}

static bool name_equal(const char *first, const char *second)
{
    const unsigned char *left = (const unsigned char *)first;
    const unsigned char *right = (const unsigned char *)second;
    while (*left && *right) {
        if (folded_character(&left) != folded_character(&right)) {
            return false;
        }
    }
    return *left == *right;
}

const city_t *city_find(const char *name)
{
    if (name == NULL) {
        return NULL;
    }
    for (int32_t i = 0; i < (int32_t)(sizeof cities / sizeof cities[0]); i++) {
        if (name_equal(name, cities[i].name)) {
            return &cities[i];
        }
    }
    /* Common English spellings refer to the same entry. */
    if (name_equal(name, "New Delhi")) {
        return city_find("Delhi");
    }
    if (name_equal(name, "St Petersburg") || name_equal(name, "St. Petersburg")) {
        return city_find("Saint Petersburg");
    }
    if (name_equal(name, "Kiev")) {
        return city_find("Kyiv");
    }
    return NULL;
}

/* Earliest day followed by the chosen weekday; -1 selects its last occurrence. */
static int64_t transition(int32_t year, int32_t month, int32_t earliest, int32_t weekday, int32_t hour,
                          int32_t offset_before)
{
    int32_t day = earliest < 0 ? app_days_from_date(year, month + 1, 1) - 1
                               : app_days_from_date(year, month, earliest);
    int32_t current_weekday = (day + 4) % 7;
    day += earliest < 0 ? -(current_weekday - weekday + 7) % 7 : (weekday - current_weekday + 7) % 7;
    return (int64_t)day * 86400 + hour * 3600 - offset_before * 60;
}

int32_t city_offset(const city_t *city, int64_t utc)
{
    int32_t year, month, day;
    app_date_from_days((int32_t)(utc / 86400), &year, &month, &day);
    int32_t base = city->offset_minutes;
    int32_t saving = 60;
    int64_t start, end;
    switch (city->rule) {
    case ZONE_EU:
        start = transition(year, 3, -1, 0, 1, 0);
        end = transition(year, 10, -1, 0, 1, 0);
        break;
    case ZONE_CANADA_2026:
        /* Vancouver, Edmonton and Winnipeg kept their March 2026 advance. */
        if (year > 2026) {
            return base + saving;
        }
        start = transition(year, 3, 8, 0, 2, base);
        end = (int64_t)app_days_from_date(year + 1, 1, 1) * 86400;
        break;
    case ZONE_US:
        start = transition(year, 3, 8, 0, 2, base);
        end = transition(year, 11, 1, 0, 2, base + saving);
        break;
    case ZONE_AUSTRALIA:
        start = transition(year, 10, 1, 0, 2, base);
        end = transition(year, 4, 1, 0, 2, base);
        break;
    case ZONE_NEW_ZEALAND:
    case ZONE_CHATHAM:
        /* Chatham changes at the same UTC instant as New Zealand's main islands. */
        start = transition(year, 9, -1, 0, 2, 720);
        end = transition(year, 4, 1, 0, 2, 720);
        break;
    case ZONE_CHILE:
        start = transition(year, 9, 2, 0, 4, 0);
        end = transition(year, 4, 2, 0, 3, 0);
        break;
    case ZONE_EGYPT:
        start = transition(year, 4, -1, 5, 0, base);
        end = transition(year, 10, -1, 4, 24, base + saving);
        break;
    case ZONE_ISRAEL:
        start = transition(year, 3, 23, 5, 2, base);
        end = transition(year, 10, -1, 0, 2, base + saving);
        break;
    case ZONE_LEBANON:
        start = transition(year, 3, -1, 0, 0, base);
        end = transition(year, 10, -1, 0, 0, base + saving);
        break;
    case ZONE_LORD_HOWE:
        saving = 30;
        start = transition(year, 10, 1, 0, 2, base);
        end = transition(year, 4, 1, 0, 2, base + saving);
        break;
    case ZONE_MOROCCO:
        /* 2026f: Ramadan suspension, then permanent UTC from September 20. */
        if (year > 2026 || utc >= (int64_t)app_days_from_date(2026, 9, 20) * 86400 + 3600) {
            return 0;
        }
        start = (int64_t)app_days_from_date(2026, 2, 15) * 86400 + 2 * 3600;
        end = (int64_t)app_days_from_date(2026, 3, 22) * 86400 + 2 * 3600;
        return utc >= start && utc < end ? 0 : base;
    default:
        return base;
    }
    bool summer = start < end ? utc >= start && utc < end : utc >= start || utc < end;
    return base + (summer ? saving : 0);
}
