/**
 * @file start_menu.h
 * @brief The menu of the Start button, over any tab
 * @ingroup menu
 */

#ifndef START_MENU_H__
#define START_MENU_H__

#include <stdbool.h>

#include "menu_state.h"

/** @param has_view The tab can be shown as a list or as covers. */
void start_menu_open(menu_t *menu, bool has_view);

/** @brief Handle the buttons. Returns false if the menu is closed. */
bool start_menu_process(menu_t *menu);

/** @brief Draw it over the tab, or nothing if it is closed. */
void start_menu_draw(void);

#endif /* START_MENU_H__ */
