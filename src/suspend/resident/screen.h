/**
 * @file screen.h
 * @brief Draws the panel over the picture of the game
 * @ingroup suspend
 */

#ifndef SUSPEND_SCREEN_H__
#define SUSPEND_SCREEN_H__

#include <stdbool.h>

/** @brief Large, up to 20 letters. */
#define SCREEN_ROWS             (3)
/** @brief Small, up to 26 letters. */
#define SCREEN_LINE_1           (SCREEN_ROWS)
#define SCREEN_LINE_2           (SCREEN_ROWS + 1)
#define SCREEN_LINE_3           (SCREEN_ROWS + 2)
/** @brief Small, up to 12 letters behind the second row. */
#define SCREEN_NOTE             (SCREEN_ROWS + 3)
#define SCREEN_TEXTS            (SCREEN_ROWS + 4)

/** @brief What the panel says, first the rows. NULL is nothing. */
extern const char *screen_text[SCREEN_TEXTS];

/**
 * @brief Find the picture on the screen and keep what is under the panel. Draws nothing yet.
 *
 * @param in_state Keep it in its place in a state, see state_format.h. Otherwise it goes to SCREEN_CART_ADDRESS.
 * @param first_row The rows above don't exist, and the panel is smaller. With only the last one, there is no light.
 * @return false if there is no picture, or it can't be restored afterwards.
 */
bool screen_open(bool in_state, int first_row);

/** @brief Get the memory that is kept, for a state. */
void screen_get_kept(uint32_t *start, uint32_t *end);

/** @brief Draw the panel with all of screen_text. */
void screen_draw(void);

/** @brief Draw only the small lines again. */
void screen_draw_lines(void);

/** @brief Bring the light a bit closer to a row. Says if it is there. */
bool screen_move_light(int row);

/** @brief Called again and again while it draws, which takes a third of a second in a large picture. Whoever uses the screen has it. */
void screen_is_drawing(void);

/** @brief Put the picture of the game back. */
void screen_close(void);

#endif // SUSPEND_SCREEN_H__
