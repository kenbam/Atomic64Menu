/**
 * @file poster_type.h
 * @brief Type of any size for Poster, from one picture of the letters
 * @ingroup menu
 */

#ifndef POSTER_TYPE_H__
#define POSTER_TYPE_H__

#include "look_table.h"

#define POSTER_CHARS    (32)
#define POSTER_LINES    (4)

typedef struct {
    int count;
    float width, height;    // Of all lines
    struct {
        char text[POSTER_CHARS];
        float y, size;      // Height of a capital
    } lines[POSTER_LINES];
} poster_block_t;

/**
 * @brief Break a name into lines that are all equally wide, each as large as that makes it.
 *
 * @return NULL if letters are missing or the name is too long: use a font then.
 */
const poster_block_t *poster_lay_out (const char *name, float width, float height, float size_max);

/**
 * @brief Draw it from the upper left corner. It is turned around another point.
 *
 * @param rough_from This line and those below it have jagged edges, which takes the RDP less than half the time. POSTER_LINES for none.
 */
void poster_block (const poster_block_t *block, float x, float y, float around_x, float around_y, float scale, float angle, color_t color, int rough_from);

/** @brief One line in capitals of letters that there are, the others are left out. */
void poster_line (const char *text, float x, float y, float around_x, float around_y, float size, float angle, color_t color);

/** @brief Width of a line whose capitals are 1 high. */
float poster_width (const char *text);

/** @brief The corners of a turned rectangle, clockwise from the upper left one. x and y are the middle. */
void poster_turn (float corners[8], float x, float y, float w, float h, float angle);
area_t poster_bounds (const float corners[8]);

#endif /* POSTER_TYPE_H__ */
