/**
 * @file poster_color.h
 * @brief What can be read on the ground of Poster, which can have any color
 *
 * Nothing here draws, so that tests/host/test_poster_color.c can go through all grounds.
 *
 * @ingroup menu
 */

#ifndef POSTER_COLOR_H__
#define POSTER_COLOR_H__

#include <stdbool.h>
#include <stdlib.h>

#include "../fonts.h"
#include "utils/utils.h"

enum { QUIET_ON_BRIGHT = STL_DARK + 1, QUIET_ON_COLOR, STYLES };
enum { AUTO = STYLES, AUTO_FACT, AUTO_QUIET, ON_BAR };     // See ink_on()

#define POSTER_COLORS { \
    [STL_DEFAULT] = { 255, 255, 255, 255 }, [STL_GREEN] = { 120, 232, 120, 255 }, [STL_BLUE] = { 150, 216, 255, 255 }, \
    [STL_YELLOW] = { 255, 212, 48, 255 }, [STL_ORANGE] = { 255, 160, 56, 255 }, [STL_RED] = { 255, 112, 96, 255 }, \
    [STL_GRAY] = { 208, 202, 212, 255 }, [STL_DARK] = { 16, 8, 16, 255 }, [QUIET_ON_BRIGHT] = { 64, 48, 48, 255 }, [QUIET_ON_COLOR] = { 220, 215, 223, 255 }, \
}

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(16, 8, 16, 255);

static float channel (int c) {
    float v = c / 255.0f;
    return v * v;       // Close enough to the curve of a screen
}

/** From 1, the same, to 21. */
static float contrast (color_t a, color_t b) {
    float la = (0.2126f * channel(a.r)) + (0.7152f * channel(a.g)) + (0.0722f * channel(a.b)) + 0.05f;
    float lb = (0.2126f * channel(b.r)) + (0.7152f * channel(b.g)) + (0.0722f * channel(b.b)) + 0.05f;
    return la > lb ? la / lb : lb / la;
}

/** Needs black text. One of both is always readable. */
static bool is_bright (color_t c) {
    return contrast(c, white) < 4.2f;
}

/** As strong as print. A bright color stays bright. */
static color_t print_color (color_t c) {
    if (!is_bright(c)) {
        return c;
    }
    float scale = 240.0f / MAX(c.r, MAX(c.g, c.b));
    return RGBA32(c.r * scale, c.g * scale, c.b * scale, 255);
}

/** The style of a text. The yellow and the quiet ones are only for grounds where they can be read. */
static int ink_on (color_t ground, int color) {
    static const color_t colors[] = POSTER_COLORS;
    if (color < AUTO) {
        return color;
    }
    bool bright = is_bright(ground);
    int strong = bright ? STL_DARK : STL_DEFAULT;
    if (color == AUTO_FACT) {
        return !bright && contrast(ground, colors[STL_YELLOW]) >= 4.5f ? STL_YELLOW : strong;
    }
    if (color == AUTO_QUIET) {
        bool on_black = color_to_packed32(ground) == color_to_packed32(black);
        int quiet = bright ? QUIET_ON_BRIGHT : on_black ? STL_GRAY : QUIET_ON_COLOR;
        return contrast(ground, colors[quiet]) >= 3.2f ? quiet : strong;
    }
    return color == AUTO ? strong : bright ? STL_DEFAULT : STL_DARK;
}

/** Whether the shape of a button wouldn't show on this ground */
static bool is_near (color_t key, color_t ground) {
    return abs(key.r - ground.r) + abs(key.g - ground.g) + abs(key.b - ground.b) < 120;
}

/** Yellow has dark letters, so it can't get darker. */
static bool has_dark_letters (color_t key) {
    return contrast(key, white) < 2.0f;
}

static color_t poster_key_color (color_t key, color_t ground) {
    if (!is_near(key, ground) || has_dark_letters(key)) {
        return key;
    }
    return RGBA32(key.r + ((black.r - key.r) * 0.55f), key.g + ((black.g - key.g) * 0.55f), key.b + ((black.b - key.b) * 0.55f), 255);
}

#endif /* POSTER_COLOR_H__ */
