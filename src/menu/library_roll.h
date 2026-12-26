/**
 * @file library_roll.h
 * @brief A random game of the whole library, over the file list
 * @ingroup menu
 */

#ifndef LIBRARY_ROLL_H__
#define LIBRARY_ROLL_H__

#include <stdbool.h>

#include "menu_state.h"

/** @brief Choose a game and roll the titles on to it. */
void library_roll_open(menu_t *menu);

/** @brief Handle the buttons. Returns false if it is closed. */
bool library_roll_process(menu_t *menu);

/** @brief Draw it over the list, or nothing if it is closed. */
void library_roll_draw(void);

void library_roll_close(void);

#endif /* LIBRARY_ROLL_H__ */
