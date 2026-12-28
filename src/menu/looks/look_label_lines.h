/**
 * @file look_label_lines.h
 * @brief Splits a name into the lines of a small label
 * @ingroup menu
 */

#ifndef LOOK_LABEL_LINES_H__
#define LOOK_LABEL_LINES_H__

#include "look_draw.h"

#define LABEL_LINES     (4)
#define LABEL_LINE_SIZE (42)

/** @brief Long words are broken. Without room for all words the first ones stay, with the number of the game. Returns the number of lines. */
int look_label_lines (const type_t *type, int width, int most, const char *text, char lines[LABEL_LINES][LABEL_LINE_SIZE]);

#endif
