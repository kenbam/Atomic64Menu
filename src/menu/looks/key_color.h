/**
 * @file key_color.h
 * @brief The buttons have their colors from the controller in all looks
 * @ingroup menu
 */

#ifndef KEY_COLOR_H__
#define KEY_COLOR_H__

#include <stdbool.h>

#include "../fonts.h"

/** @brief `key` is "A", "START", "C▲" and so on. One that is off does nothing right now. */
static color_t key_color (const char *key, bool is_off) {
    return is_off ? RGBA32(70, 70, 76, 255) :
        key[0] == 'A' ? RGBA32(44, 84, 224, 255) :
        key[0] == 'B' ? RGBA32(16, 140, 56, 255) :
        key[0] == 'S' && key[1] == 'T' ? RGBA32(204, 28, 36, 255) :
        key[0] == 'C' ? RGBA32(250, 196, 40, 255) : RGBA32(96, 96, 106, 255);
}

static int key_letter_style (const char *key, bool is_off) {
    return is_off ? STL_GRAY : key[0] == 'C' ? STL_DARK : STL_DEFAULT;
}

#endif /* KEY_COLOR_H__ */
