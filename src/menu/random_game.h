/**
 * @file random_game.h
 * @brief Choose a random game, as set with "L picks from"
 * @ingroup menu
 */

#ifndef RANDOM_GAME_H__
#define RANDOM_GAME_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "menu_state.h"

/** @brief What to choose from. The numbers are in the settings file. */
typedef enum {
    RANDOM_FROM_ANY_GAME = 0,
    RANDOM_FROM_NEVER_PLAYED = 1,
    RANDOM_FROM_HARDLY_PLAYED = 2,
    RANDOM_FROM_FAVORITES = 3,
    RANDOM_FROM_SURPRISE = 4,       /**< Rather not played, or not for a long time */
} random_from_t;

/** @brief Get the full path of a row, or return false if it is not a game. */
typedef bool random_game_path_t(menu_t *menu, int row, char *path, size_t size);

/**
 * @brief Choose one of the games in a list. If none fits the setting, it is any of them.
 *
 * @param avoid Not this row again, unless it is the only game.
 * @return The row, or -1 without games.
 */
int random_game_choose(menu_t *menu, int rows, random_game_path_t *get_path, int avoid);

#define RANDOM_GAME_BUSY    (-2)

/**
 * @brief The same for a long list, a part per call.
 *
 * @param part How many rows to look at.
 * @return RANDOM_GAME_BUSY until all of them were looked at.
 */
int random_game_choose_part(menu_t *menu, int rows, random_game_path_t *get_path, int avoid, int part);

/** @brief Forget the parts so far. */
void random_game_cancel(void);

/** @brief A random number, other ones after each start. */
uint32_t random_number(uint32_t limit);

#endif /* RANDOM_GAME_H__ */
