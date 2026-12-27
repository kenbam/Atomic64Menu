#ifndef MENU_SCREENSAVER_ATTRACT_H__
#define MENU_SCREENSAVER_ATTRACT_H__

#include "menu_state.h"

/** @brief Show the first game. Returns false if there is none to show. */
bool screensaver_attract_start(menu_t *menu);

/** @brief Free all memory. */
void screensaver_attract_stop(void);

/** @brief Move on by dt seconds and show the next picture. With `can_open`, it says that A opens the game. */
void screensaver_attract_draw(menu_t *menu, surface_t *display, float dt, bool can_open);

/** @brief Go on to another game. */
void screensaver_attract_next(void);

/** @brief Go to the page of the game on the screen. Returns false if it only gave the answer, and the screensaver goes on. */
bool screensaver_attract_open(menu_t *menu);

#endif
