/**
 * @file look.h
 * @brief Test build: three looks for the file list, Discover and the game page (make FLAGS=-DFEATURE_LOOK=1, 2 or 3)
 * @ingroup menu
 */

#ifndef LOOK_H__
#define LOOK_H__

#include "menu_state.h"

typedef struct {
    char title[64];
    const uint16_t *games;
    int count;
    int selected;
} look_row_t;

void look_draw_list (menu_t *menu, surface_t *display);
void look_draw_discover (menu_t *menu, surface_t *display, const look_row_t *rows, int count, int selected);
void look_draw_game (menu_t *menu, surface_t *display);

#endif /* LOOK_H__ */
