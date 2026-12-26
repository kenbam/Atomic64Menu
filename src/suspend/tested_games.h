/**
 * @file tested_games.h
 * @brief Games known to work with the panel
 * @ingroup suspend
 */

#ifndef SUSPEND_TESTED_GAMES_H__
#define SUSPEND_TESTED_GAMES_H__

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Check if a game may have the panel without the player asking for it.
 *
 * @param game_code The four letters in the header of the ROM, not terminated.
 * @param version The version in the header.
 */
bool suspend_is_tested_game(const char game_code[4], uint8_t version);

#endif // SUSPEND_TESTED_GAMES_H__
