/**
 * @file screen.h
 * @brief Draws the panel over the picture of the game
 * @ingroup suspend
 */

#ifndef SUSPEND_SCREEN_H__
#define SUSPEND_SCREEN_H__

#include <stdbool.h>

/** @brief The panel has this many lines of text, with this many letters. */
#define SCREEN_ROWS             (6)
#define SCREEN_COLUMNS          (26)

/**
 * @brief Find the picture on the screen and keep what is under the panel.
 *
 * @return false if there is no picture, or it can't be restored afterwards. Nothing is drawn then.
 */
bool screen_open(void);

/** @brief Replace a line of text. Only knows capital letters, space and period. */
void screen_draw_text(int row, const char *text, bool selected);

/** @brief Put the picture of the game back. */
void screen_close(void);

#endif // SUSPEND_SCREEN_H__
