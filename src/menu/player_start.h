/**
 * @file player_start.h
 * @brief Changing who plays, and who it is when the menu starts
 * @ingroup menu
 */

#ifndef PLAYER_START_H__
#define PLAYER_START_H__

#include "menu_state.h"

/**
 * @brief Load the list of players, and the history and playtime of who played last.
 *
 * Counts the time of the last game for that player, whoever plays next. Call it after settings_load(), once.
 */
void player_start_init (menu_t *menu);

/** @brief Whether to ask who plays before the first tab. If not, the player is chosen after this. */
bool player_start_needs_question (menu_t *menu);

/** @brief Whether it is decided who plays. Until then the menu doesn't leave the question. */
bool player_is_chosen (void);

/**
 * @brief Let somebody else play, or go on with the current player.
 *
 * @return NULL, or why it isn't possible. Then nothing has changed.
 */
const char *player_choose (menu_t *menu, int player);

/** @brief Why no game can start now, or NULL. Whatever boots a game or puts something on a pak for it asks first. */
const char *player_get_problem (void);

#endif
