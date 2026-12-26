#include "host.h"
#include "menu/time_text.h"

#define DAY (24 * 60 * 60)

static char text[40];

static const char *date (int hour, int minute, bool with_year) {
    struct tm when = { .tm_year = 126, .tm_mon = 11, .tm_mday = 5, .tm_hour = hour, .tm_min = minute };
    time_text_date(&when, with_year, text, sizeof(text));
    return text;
}

static const char *duration (uint64_t seconds) {
    time_text_duration(seconds, text, sizeof(text));
    return text;
}

static const char *days_ago (int64_t date, int64_t now) {
    time_text_days_ago(date, now, text, sizeof(text));
    return text;
}

static const char *last_played (int64_t date, int64_t now) {
    time_text_last_played(date, now, text, sizeof(text));
    return text;
}

int main (void) {
    setenv("TZ", "UTC", 1);
    CHECK(strcmp(date(4, 3, true), "Dec 5, 2026, 4:03 AM") == 0);
    CHECK(strcmp(date(0, 30, false), "Dec 5, 12:30 AM") == 0);
    CHECK(strcmp(date(12, 0, false), "Dec 5, 12:00 PM") == 0);
    CHECK(strcmp(date(23, 59, false), "Dec 5, 11:59 PM") == 0);
    time_text_date(NULL, true, text, sizeof(text));
    CHECK(strcmp(text, "No date") == 0);

    CHECK(strcmp(duration(40), "40 sec") == 0);
    CHECK(strcmp(duration(25 * 60 + 59), "25 min") == 0);
    CHECK(strcmp(duration(100 * 60), "1h 40m") == 0);
    CHECK(strcmp(duration(65 * 60), "1h 05m") == 0);

    // Played at 11 PM, and now it is 1 AM.
    int64_t now = 1800000000 / DAY * DAY + 3600;
    CHECK(strcmp(days_ago(now - 7200, now), "Yesterday") == 0 && strcmp(last_played(now - 7200, now), "Played yesterday") == 0);
    CHECK(strcmp(days_ago(now - 60, now), "Today") == 0 && strcmp(last_played(now - 60, now), "Played today") == 0);
    CHECK(strcmp(days_ago(now - 3 * DAY, now), "3 days ago") == 0);
    CHECK(strcmp(days_ago(now - 15 * DAY, now), "2 weeks ago") == 0);
    CHECK(strcmp(days_ago(now - 65 * DAY, now), "2 months ago") == 0);
    CHECK(strcmp(days_ago(now - 800 * DAY, now), "2 years ago") == 0);
    CHECK(strcmp(last_played(now - 10 * DAY, now), "Played Jan 5") == 0);
    CHECK(strcmp(last_played(now - 400 * DAY, now), "Played Dec 2025") == 0);

    // The clock was set back, or is missing.
    CHECK(strcmp(days_ago(now + 60, now), "Today") == 0 && strcmp(days_ago(now, -1), "Played") == 0);
    CHECK(days_ago(0, now)[0] == '\0' && strcmp(last_played(0, now), "Not played yet") == 0);
    return 0;
}
