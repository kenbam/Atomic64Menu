/**
 * @file facts.h
 * @brief Short facts about a game, one at a time
 * @ingroup menu
 *
 * They come from trivia.txt, one per line, each with a mark:
 *   -  a fact
 *   +  says too much for somebody who hasn't played the game yet, so it is only on the page with everything
 *   ?  a fact that is also a clue to which game it is, and doesn't give it away
 * Nothing is written to remember which ones were shown:
 * the turn of a game is how often it was started, which its playtime knows anyway.
 */

#ifndef FACTS_H__
#define FACTS_H__

#include <stdbool.h>
#include <stddef.h>

#define FACT_LENGTH         (256)
#define FACTS_TEXT_LENGTH   (2048)
#define FACT_SPOILER        '+'
#define FACT_CLUE           '?'

/** @brief The time to read a text from the couch. */
float facts_get_seconds (const char *text);

/**
 * @brief Find a fact to show.
 *
 * @param text All of them, up to FACTS_TEXT_LENGTH - 1 bytes. A longer file is cut there, and its last line isn't used.
 * @param turn Another one comes with each turn, until all were shown.
 * @param seconds How long it can stay on the screen. A longer one is skipped.
 * @param length How many characters there is room for.
 * @param title NULL, or the name of the game to get only clues that don't have it in them.
 * @param fact At least FACT_LENGTH bytes.
 * @return false if none fits
 */
bool facts_pick (const char *text, unsigned int turn, float seconds, size_t length, const char *title, char *fact);

/** @brief Break a fact into as few lines as possible, all about as long, with a new line in place of a space. */
void facts_break_lines (char *fact, int longest);

/** @brief Make the lines of trivia.txt look alike, for the page that has all of them. */
void facts_hide_marks (char *text);

#endif
