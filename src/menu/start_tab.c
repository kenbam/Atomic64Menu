/**
 * @file start_tab.c
 * @brief Which tab the menu starts on, and the game that is selected after playing
 * @ingroup menu
 */

#include "actions.h"
#include "library_index.h"
#include "start_tab.h"
#include "time_text.h"
#include "ui_clock.h"
#include "utils/fs.h"
#include "views/views.h"

#define SAVE_TICKS  (2 * UI_CLOCK_RATE)

/** The numbers in the settings file. */
static const menu_mode_t tabs[] = {
    MENU_MODE_BROWSER, MENU_MODE_HISTORY, MENU_MODE_FAVORITE, MENU_MODE_PLAYTIME, MENU_MODE_DISCOVER,
};
#define TAB_COUNT   ((int)(sizeof(tabs) / sizeof(tabs[0])))

static menu_mode_t get_tab (const settings_t *settings) {
    menu_mode_t tab = MENU_MODE_BROWSER;
    if (settings->start_on == START_ON_DISCOVER) {
        tab = MENU_MODE_DISCOVER;
    } else if (settings->start_on == START_ON_LAST_TAB && settings->last_tab >= 0 && settings->last_tab < TAB_COUNT) {
        tab = tabs[settings->last_tab];
    }
    return tab == MENU_MODE_DISCOVER && library_index_count() == 0 && !library_index_is_loading() ? MENU_MODE_BROWSER : tab;
}

static void select_game (menu_t *menu, const char *path) {
    if (file_exists((char *)path)) {
        view_history_select(path);
        path_free(menu->browser.select_file);
        menu->browser.select_file = path_create(path);
    }
}

/** Discover needs nothing, the last game is always its first one. */
static void select_last_game (menu_t *menu) {
    const bookkeeping_item_t *last = &menu->bookkeeping.history_items[0];
    if (menu->after_game && last->bookkeeping_type != BOOKKEEPING_TYPE_EMPTY && path_has_value(last->primary_path)) {
        select_game(menu, path_get(last->primary_path));
    }
}

/** The time that was just added to the playtime. A game that was only tried is not worth it. */
static void show_time_played (menu_t *menu) {
    if (menu->after_game_seconds >= 60) {
        char duration[24], note[32];
        time_text_duration(menu->after_game_seconds, duration, sizeof(duration));
        snprintf(note, sizeof(note), "Played %s", duration);
        ui_components_actions_bar_set_welcome(note);
    }
}

void start_tab_open (menu_t *menu) {
    if (menu->safe_start) {
        menu->tab = menu->next_mode = MENU_MODE_BROWSER;
        return;
    }
    select_last_game(menu);
    show_time_played(menu);
    menu->tab = get_tab(&menu->settings);
    menu->next_mode = menu->tab;
}

void start_tab_remember (menu_t *menu) {
    static uint32_t idle_since = 0;
    bool starts_game = menu->next_mode == MENU_MODE_BOOT;
    if (menu->mode != menu->tab || actions_any(menu)) {
        idle_since = ui_clock_ticks();
    }
    int last = menu->settings.last_tab;
    bool known = last >= 0 && last < TAB_COUNT && tabs[last] == menu->tab;
    if (menu->settings.start_on != START_ON_LAST_TAB || known || menu->safe_start
        || (!starts_game && ui_clock_ticks() - idle_since < SAVE_TICKS)) {
        return;
    }
    for (int i = 0; i < TAB_COUNT; i++) {
        if (tabs[i] == menu->tab) {
            menu->settings.last_tab = i;
        }
    }
    settings_save(&menu->settings);
}
