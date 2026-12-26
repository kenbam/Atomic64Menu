#ifndef MENU_SCREENSAVER_H__
#define MENU_SCREENSAVER_H__

#include <stdbool.h>

#include "menu_state.h"

void screensaver_logo_try_load(menu_t *menu);
void screensaver_logo_reload(menu_t *menu);
void screensaver_update_state(menu_t *menu);
bool screensaver_is_active(void);

/** @brief Call it in each frame in which no screensaver may start: while the menu reads, or asks before it deletes something. */
void screensaver_keep_awake(void);

/** @brief False for the ones that need an Expansion Pak on a console without it. */
bool screensaver_is_available(screensaver_style_t style);
void screensaver_draw(menu_t *menu, surface_t *display);
void screensaver_deinit(void);

#endif
