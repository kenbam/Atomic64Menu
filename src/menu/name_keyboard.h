/**
 * @file name_keyboard.h
 * @brief A keyboard to type a short name, on a page of its own
 * @ingroup menu
 */

#ifndef NAME_KEYBOARD_H__
#define NAME_KEYBOARD_H__

#include "menu_state.h"

typedef enum {
    NAME_KEYBOARD_OPEN,
    NAME_KEYBOARD_DONE,
    NAME_KEYBOARD_CANCELED,
} name_keyboard_result_t;

/** @brief Start with a name, which can be empty. `length_max` is in letters. */
void name_keyboard_open (const char *name, int length_max);

name_keyboard_result_t name_keyboard_process (menu_t *menu);

/** @brief What was typed so far. */
const char *name_keyboard_text (void);

/**
 * @brief Draw the name, the keys and the controls, between ui_components_layout_draw() and canvas_show().
 *
 * @param color Of the player.
 * @param note A line below the name, or an empty text.
 */
void name_keyboard_draw (int color, const char *note);

#endif
