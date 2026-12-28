#include <stdbool.h>
#include <stdio.h>
#include <libdragon.h>
#include <sys/time.h>
#include "../sound.h"
#include "views.h"
#include "utils/date_text.h"

#define YEAR_MIN 1996
#define YEAR_MAX 2095

typedef enum {
    RTC_EDIT_MONTH,
    RTC_EDIT_DAY,
    RTC_EDIT_YEAR,
    RTC_EDIT_HOUR,
    RTC_EDIT_MIN,
    RTC_FIELDS,
} rtc_field_t;

static struct tm rtc_tm;
static bool has_clock;
static bool changed;
static rtc_field_t field;

/** Goes past the end of the range to its start. */
static int wrap (int value, int min, int max) {
    return value < min ? max : value > max ? min : value;
}

static int days_in_month (const struct tm *t) {
    static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int year = t->tm_year + 1900;
    bool leap = (year % 4 == 0) && (year % 100 != 0 || year % 400 == 0);
    return days[t->tm_mon] + (t->tm_mon == 1 && leap ? 1 : 0);
}

static void change_time (struct tm *t, int step) {
    switch (field) {
        case RTC_EDIT_YEAR: t->tm_year = wrap(t->tm_year + step, YEAR_MIN - 1900, YEAR_MAX - 1900); break;
        case RTC_EDIT_MONTH: t->tm_mon = wrap(t->tm_mon + step, 0, 11); break;
        case RTC_EDIT_DAY: t->tm_mday = wrap(t->tm_mday + step, 1, days_in_month(t)); break;
        case RTC_EDIT_HOUR: t->tm_hour = wrap(t->tm_hour + step, 0, 23); break;
        case RTC_EDIT_MIN: t->tm_min = wrap(t->tm_min + step, 0, 59); break;
        default: break;
    }
    if (t->tm_mday > days_in_month(t)) {
        t->tm_mday = days_in_month(t);
    }
    changed = true;
}

static bool save_time (void) {
    if (rtc_get_source() != RTC_SOURCE_JOYBUS || !rtc_is_source_available(RTC_SOURCE_JOYBUS)) {
        return false;
    }
    rtc_tm.tm_sec = 0;
    struct timeval new_time = { .tv_sec = mktime(&rtc_tm) };
    return settimeofday(&new_time, NULL) == 0;
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_SETTINGS_EDITOR;
    } else if (!has_clock) {
        return;
    } else if (menu->actions.enter) {
        if (changed && !save_time()) {
            menu_show_error(menu, "The clock can't be set.\n\nTurn the N64 off and on again.");
            return;
        }
        sound_play_effect(SFX_SETTING);
        menu->next_mode = MENU_MODE_SETTINGS_EDITOR;
    } else if (menu->actions.go_left || menu->actions.go_right) {
        field = wrap((int)field + (menu->actions.go_right ? 1 : -1), 0, RTC_FIELDS - 1);
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_up || menu->actions.go_down) {
        change_time(&rtc_tm, menu->actions.go_up ? 1 : -1);
        sound_play_effect(SFX_CURSOR);
    }
}

static void draw_editor (void) {
    char month[8], day[4], year[8], hour[8], minute[4];
    date_text(month, sizeof(month), "%b", &rtc_tm);
    snprintf(day, sizeof(day), "%d", rtc_tm.tm_mday % 100);
    snprintf(year, sizeof(year), "%d", (rtc_tm.tm_year + 1900) % 10000);
    snprintf(hour, sizeof(hour), "%d %s", ((rtc_tm.tm_hour + 11) % 12) + 1, rtc_tm.tm_hour < 12 ? "AM" : "PM");
    snprintf(minute, sizeof(minute), "%02d", rtc_tm.tm_min % 100);

    ui_component_value_editor(
        (const char *[]) { "Month", "Day", "Year", "Hour", "Minute" },
        (const char *[]) { month, day, year, hour, minute },
        RTC_FIELDS, field, 6.0f
    );
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();
    ui_components_layout_draw();
    ui_components_title_draw("Date and time");

    if (has_clock) {
        draw_editor();
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Save\nB: Cancel");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "◀ ▶: Choose\n▲ ▼: Change");
    } else {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER, "This flashcart has no clock.");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Back");
    }

    canvas_show();
}


void view_rtc_init (menu_t *menu) {
    /* Resync the time from the hardware RTC */
    rtc_set_source( rtc_get_source() );
    has_clock = menu->current_time >= 0;
    if (has_clock) {
        rtc_tm = *gmtime(&menu->current_time);
    }
    changed = false;
    field = RTC_EDIT_MONTH;
}

void view_rtc_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
