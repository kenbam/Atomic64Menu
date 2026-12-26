/**
 * @file start_tab.h
 * @brief Which tab the menu starts on, and the game that is selected after playing
 * @ingroup menu
 */

#ifndef START_TAB_H__
#define START_TAB_H__

#include "menu_state.h"

/** @brief Go to the first tab. After a game, that game is selected on every tab that has it. */
void start_tab_open (menu_t *menu);

/** @brief Keep the tab for the next start. Call it in each frame: it saves while nobody presses anything, or before a game. */
void start_tab_remember (menu_t *menu);

#endif /* START_TAB_H__ */
