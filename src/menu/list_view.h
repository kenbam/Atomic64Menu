/**
 * @file list_view.h
 * @brief The player's choice between a list and a grid of covers, one for all lists of games
 * @ingroup menu
 */

#ifndef LIST_VIEW_H__
#define LIST_VIEW_H__

#include "menu_state.h"

/** The numbers are saved in the settings. */
typedef enum {
    LIST_VIEW_NOT_CHOSEN,       /**< A list, unless the open playlist asks for a grid */
    LIST_VIEW_LIST,
    LIST_VIEW_GRID,
} list_view_t;

bool list_view_is_grid (const menu_t *menu);

/** @brief Switch, and save it. From then on, the wishes of playlists don't count. */
void list_view_toggle (menu_t *menu);

/** @brief What Z does, for the bar at the bottom: "Z: Grid | " */
const char *list_view_hint (const menu_t *menu);

/** @brief What the open playlist asks for, until the player chooses. */
void list_view_set_wish (list_view_t view);

#endif /* LIST_VIEW_H__ */
