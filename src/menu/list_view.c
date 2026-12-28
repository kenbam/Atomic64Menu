/**
 * @file list_view.c
 * @brief The player's choice between a list and a grid of covers, one for all lists of games
 * @ingroup menu
 */

#include "browser_grid.h"
#include "list_view.h"
#include "settings.h"

static list_view_t wish = LIST_VIEW_NOT_CHOSEN;
static bool safe_start_grid = false;    // After a safe start, Z only counts until the power is off

bool list_view_is_grid (const menu_t *menu) {
    if (menu->safe_start) {
        return safe_start_grid;
    }
    list_view_t view = menu->settings.list_view;
    return (view == LIST_VIEW_NOT_CHOSEN ? wish : view) == LIST_VIEW_GRID;
}

void list_view_toggle (menu_t *menu) {
    if (menu->safe_start) {
        safe_start_grid = !safe_start_grid;
    } else {
        menu->settings.list_view = list_view_is_grid(menu) ? LIST_VIEW_LIST : LIST_VIEW_GRID;
        settings_save_soon();
    }
    if (!list_view_is_grid(menu)) {
        browser_grid_leave(NULL, false);
    }
}

const char *list_view_hint (const menu_t *menu) {
    return list_view_is_grid(menu) ? "Z: List | " : "Z: Grid | ";
}

void list_view_set_wish (list_view_t view) {
    wish = view;
}
