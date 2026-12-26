#ifndef MENU_SCREENSAVER_GRADIENT_H__
#define MENU_SCREENSAVER_GRADIENT_H__

#include <stdbool.h>

#include <surface.h>

/** @brief Start with new lights and colors. Returns false if there is not enough memory. */
bool screensaver_gradient_start(void);

/** @brief Free the memory. */
void screensaver_gradient_stop(void);

/** @brief Move on by dt seconds and show the next picture. */
void screensaver_gradient_draw(surface_t *display, float dt);

#endif
