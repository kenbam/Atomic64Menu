/**
 * @file attract_text.h
 * @brief The text below the box in Attract Mode
 * @ingroup menu
 */

#ifndef ATTRACT_TEXT_H__
#define ATTRACT_TEXT_H__

#include <stdint.h>

#include <libdragon.h>

#include "ui_components/constants.h"

#define ATTRACT_TEXT_WIDTH  (VISIBLE_AREA_WIDTH)

/**
 * @brief The name, one line of details, and what the game is about.
 *
 * @param hook          Can have several lines
 * @param genres        The last ones are left out if they don't fit
 * @param players_max   0 if it isn't known
 * @param played        In seconds, to say so instead of the number of players
 */
rdpq_paragraph_t *attract_text_game (const char *title, const char *hook, int year, const char *genres, int players_min, int players_max, uint32_t played);

/** @brief Asks which game it is. The clue can have several lines. */
rdpq_paragraph_t *attract_text_question (const char *clue);

#endif /* ATTRACT_TEXT_H__ */
