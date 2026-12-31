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

#include "menu_paths.h"
#include "rom_info.h"
#include "save_history.h"
#include "suspend/state_file.h"

#define SUSPENDED_FOLDER    "suspended"
#define SUSPENDED_APART     MENU_DIR "/places without player"

typedef struct {
    bool found;
    bool used;              /**< The player already went on from here */
    bool other_version;     /**< Not found, but there is one of another version of the menu */
    bool damaged;           /**< Not found, but there is one that can't be used */
    bool other_file;        /**< Not found, but there is one of another version of the ROM file */
    bool exists;            /**< There is a file, whatever is in it. Suspending the game again replaces it. */
    bool save_changed;      /**< The game saved after it was suspended */
    time_t when;
} suspended_game_t;

/** @brief Set the folder with the states of the current player. */
void suspended_game_use_folder(const char *path);

/** @brief Get that folder. The files of emulator_place.h are there too. */
const char *suspended_game_get_folder(void);

/** @brief Get what becomes part of a new state. Call it after the game was loaded into cartridge memory. */
state_origin_t suspended_game_get_origin(size_t rom_size);

/**
 * @brief Write the state that a game left in cartridge memory to the SD card.
 *
 * It goes to the player who played, whoever the menu thinks is playing now.
 *
 * @param apart Set to true if that player has no folder on this card. The state is in SUSPENDED_APART then, in a folder with the name of
 *        the missing one, so it can't replace or be taken for a state of somebody else.
 */
state_file_err_t suspended_game_keep(time_t now, state_progress_t *progress, bool *apart);

/**
 * @brief Look for the state of a game.
 *
 * @param save The save file of the game, or NULL if it has none.
 */
suspended_game_t suspended_game_find(const rom_info_t *rom_info, const game_save_t *save);

/**
 * @brief Get a question for the player before the game goes on, or NULL.
 *
 * @param uses_pak The game can save to a Controller Pak, and there is one. Nobody knows what it saved there since then.
 */
const char *suspended_game_get_warning(const suspended_game_t *place, bool uses_pak);

/**
 * @brief Load it into cartridge memory, check all of it, and remember that the player went on from it.
 *
 * Call it after the game was loaded there.
 *
 * @param rom_file The ROM file has to be the one that the game was started from.
 */
state_file_err_t suspended_game_load(const rom_info_t *rom_info, const state_rom_file_t *rom_file, state_progress_t *progress);

#endif // SUSPENDED_GAME_H__
