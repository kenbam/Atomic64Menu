/**
 * @file remote_buttons.h
 * @brief The names of the buttons in test scripts, built only with FEATURE_PERF_TRACE
 * @ingroup menu
 */

#ifndef REMOTE_BUTTONS_H__
#define REMOTE_BUTTONS_H__

#include <libdragon.h>

/** @brief Read names like "A" or "Z+R". L, R, U and D are the D-pad, LT and RT the triggers. Returns false if one doesn't exist. */
bool remote_parse_buttons (const char *text, joypad_buttons_t *buttons);

#endif
