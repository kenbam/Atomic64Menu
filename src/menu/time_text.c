/**
 * @file time_text.c
 * @brief How dates and times look on the screen
 * @ingroup menu
 */

#include <stdio.h>

#include "time_text.h"

#define DAY_SECONDS (24 * 60 * 60)

static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

static const char *get_month (const struct tm *when) {
    return months[(unsigned)when->tm_mon % 12];
}

void time_text_date (const struct tm *when, bool with_year, char *out, size_t size) {
    if (!when) {
        snprintf(out, size, "No date");
        return;
    }
    char year[16] = "";
    if (with_year) {
        snprintf(year, sizeof(year), "%d, ", when->tm_year + 1900);
    }
    snprintf(out, size, "%s %d, %s%d:%02d %s", get_month(when), when->tm_mday, year,
        ((when->tm_hour + 11) % 12) + 1, when->tm_min, when->tm_hour < 12 ? "AM" : "PM");
}

/** Short, because looks draw it on a label of a fixed size. */
void time_text_duration (uint64_t seconds, char *out, size_t size) {
    unsigned hours = seconds / 3600;
    unsigned minutes = (seconds % 3600) / 60;
    if (hours > 0) {
        snprintf(out, size, "%uh %02um", hours, minutes);
    } else if (minutes > 0) {
        snprintf(out, size, "%u min", minutes);
    } else {
        snprintf(out, size, "%u sec", (unsigned)seconds);
    }
}

/** Days on the calendar: yesterday evening is not today. */
static int count_days (int64_t date, int64_t now) {
    return now > date ? (now / DAY_SECONDS) - (date / DAY_SECONDS) : 0;
}

void time_text_days_ago (int64_t date, int64_t now, char *out, size_t size) {
    int days = count_days(date, now);
    if (date <= 0) {
        out[0] = '\0';
    } else if (now <= 0) {
        snprintf(out, size, "Played");      // There is no clock
    } else if (days < 2) {
        snprintf(out, size, days == 0 ? "Today" : "Yesterday");
    } else if (days < 14) {
        snprintf(out, size, "%d days ago", days);
    } else if (days < 60) {
        snprintf(out, size, "%d weeks ago", days / 7);
    } else if (days < 2 * 365) {
        snprintf(out, size, "%d months ago", days / 30);
    } else {
        snprintf(out, size, "%d years ago", days / 365);
    }
}

void time_text_last_played (int64_t date, int64_t now, char *out, size_t size) {
    int days = count_days(date, now);
    time_t t = (time_t)date;
    struct tm *when = date > 0 ? localtime(&t) : NULL;
    if (!when) {
        snprintf(out, size, "Not played yet");
    } else if (now <= 0 || days >= 300) {
        snprintf(out, size, "Played %s %d", get_month(when), when->tm_year + 1900);
    } else if (days >= 7) {
        snprintf(out, size, "Played %s %d", get_month(when), when->tm_mday);
    } else if (days < 2) {
        snprintf(out, size, days == 0 ? "Played today" : "Played yesterday");
    } else {
        snprintf(out, size, "Played %d days ago", days);
    }
}
