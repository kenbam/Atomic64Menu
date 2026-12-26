/**
 * @file launch_fact.h
 * @brief A fact about the game below its title while it loads, if there is enough time to read it
 * @ingroup menu
 */

#ifndef LAUNCH_FACT_H__
#define LAUNCH_FACT_H__

/**
 * @brief Before the game loads. Nothing is read from the card after this.
 *
 * @param text As for facts_pick(). It has to stay until launch_fact_end().
 * @param turn As for facts_pick().
 */
void launch_fact_begin (const char *text, unsigned int turn);

/**
 * @brief Call it before each frame of the loading screen. Once it knows how fast the progress is, it picks a fact.
 *
 * @param progress From 0 to 1
 * @param message What happens now, NULL for loading the game. Each message has its own progress.
 */
void launch_fact_update (float progress, const char *message);

/** @brief Draw it below the title. `title_y` is the line of the title, `has_note` if there is a line below it. */
void launch_fact_draw (int title_y, bool has_note);

void launch_fact_end (void);

#endif
