#ifndef MENU_SCREENSAVER_DVD_H__
#define MENU_SCREENSAVER_DVD_H__

#include "menu_state.h"

/** @brief Load the logo if there is none yet. Call it between frames, it may have to wait for the PNG decoder. */
void screensaver_dvd_logo_try_load(menu_t *menu);

/** @brief Load the logo again, after another one was chosen. */
void screensaver_dvd_logo_reload(menu_t *menu);

void screensaver_dvd_start(const menu_t *menu);

/** @brief Move on by dt seconds and show the next picture. */
void screensaver_dvd_draw(surface_t *display, float dt);

/** @brief Free the logo. */
void screensaver_dvd_deinit(void);

/** @brief Whether there is a logo, or one may still come. */
bool screensaver_dvd_has_logo(void);

#endif
