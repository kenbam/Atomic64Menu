/**
 * @file save_path.h
 * @brief Where the save file of a game is
 * @ingroup menu
 */

#ifndef SAVE_PATH_H__
#define SAVE_PATH_H__

#include <stdbool.h>

#include "path.h"

#define SAVE_DIRECTORY_NAME "saves"

/**
 * @brief Path of the save file of a game. This is the only place that knows it.
 *
 * @param game Path of the game.
 * @param extension Such as "sav", or "Name of a mod.sav", or "gb.atomic".
 * @param use_saves_folder The setting of the same name. It only counts for the first player, or changing it would hide the saves of the others.
 * @param player Folder of the player, empty for the first one.
 * @return The caller frees it.
 */
path_t *save_path_create (path_t *game, const char *extension, bool use_saves_folder, const char *player);

/** @brief Whether the name of a save is too long for a card, with room for the ".bak99" of a copy next to it. */
bool save_path_is_too_long (path_t *save);

/** @brief Create the folder of a save file, unless it is the one of the game. Returns false if that fails. */
bool save_path_create_folder (path_t *save, path_t *game);

#endif
