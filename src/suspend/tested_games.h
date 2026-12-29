/**
 * @file tested_games.h
 * @brief Games known to work with the panel, and those that can't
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

/**
 * @brief Check if Suspend is not experimental in a game. Only for those that went on after a power off on a console, see .claude/skills/in-game-panel.
 *
 * @param game_code The four letters in the header of the ROM, not terminated.
 * @param version The version in the header.
 */
bool suspend_is_suspendable_game(const char game_code[4], uint8_t version);

/**
 * @brief Check if a game writes over the code that the panel needs in its memory.
 *
 * @param game_code The four letters in the header of the ROM, not terminated.
 */
bool suspend_is_impossible_game(const char game_code[4]);

#endif // SUSPEND_TESTED_GAMES_H__
