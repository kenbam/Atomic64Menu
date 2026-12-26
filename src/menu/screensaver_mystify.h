#ifndef MENU_SCREENSAVER_MYSTIFY_H__
#define MENU_SCREENSAVER_MYSTIFY_H__

#include <surface.h>

void screensaver_mystify_start(void);

/** @brief Move on by dt seconds and show the next picture. */
void screensaver_mystify_draw(surface_t *display, float dt);

#endif
