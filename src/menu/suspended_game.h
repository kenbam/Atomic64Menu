/**
 * @file suspended_game.h
 * @brief Which games are suspended, and where their states are
 * @ingroup menu
 *
 * Each player has one state per game, in SUSPENDED_FOLDER. Once the player went on from it, it gets another name. The menu doesn't
 * offer it first any more, because that would lose what was played since then.
 */

#ifndef SUSPENDED_GAME_H__
#define SUSPENDED_GAME_H__

#include <stdbool.h>
#include <time.h>

#include "rom_info.h"
#include "save_history.h"
#include "suspend/state_file.h"

#define SUSPENDED_FOLDER    "suspended"

typedef struct {
    bool found;
    bool used;              /**< The player already went on from here */
    bool other_version;     /**< Not found, but there is one of another version of the menu */
    bool damaged;           /**< Not found, but there is one that can't be used */
    bool save_changed;      /**< The game saved after it was suspended */
    time_t when;
} suspended_game_t;

/** @brief Set the folder with the states of the current player. */
void suspended_game_use_folder(const char *path);

/** @brief Get that folder, to be part of a new state. */
const char *suspended_game_get_folder(void);

/**
 * @brief Write the state that a game left in cartridge memory to the SD card.
 *
 * It goes to the player who played, whoever the menu thinks is playing now.
 *
 * @param apart Set to true if that player has no folder on this card. The state is in the folder of the first player then, and
 *        its name starts with the name of the missing folder, so it can't replace or be taken for a state of the first player.
 */
state_file_err_t suspended_game_keep(time_t now, state_progress_t *progress, bool *apart);

/**
 * @brief Look for the state of a game.
 *
 * @param save The save file of the game, or NULL if it has none.
 */
suspended_game_t suspended_game_find(const rom_info_t *rom_info, const game_save_t *save);

/** @brief Load it into cartridge memory and check all of it. Call it after the game was loaded there. */
state_file_err_t suspended_game_load(const rom_info_t *rom_info, state_progress_t *progress);

/** @brief The game is about to go on from its state. */
void suspended_game_set_used(const rom_info_t *rom_info);

#endif // SUSPENDED_GAME_H__
