#ifndef MENU_SCREENSAVER_PIPES_H__
#define MENU_SCREENSAVER_PIPES_H__

#include <stdbool.h>

#include <surface.h>

/** @brief Start with an empty scene. @return false without memory for the depth buffer. */
bool screensaver_pipes_start(void);

/** @brief Free the memory. */
void screensaver_pipes_stop(void);

/** @brief Move on by dt seconds and show the next picture. */
void screensaver_pipes_draw(surface_t *display, float dt);

#endif
