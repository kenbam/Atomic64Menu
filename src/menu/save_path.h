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
 * @param extension Such as "sav", or "Name of a mod.sav".
 * @param use_saves_folder The setting of the same name.
 * @return The caller frees it.
 */
path_t *save_path_create (path_t *game, const char *extension, bool use_saves_folder);

/** @brief Create the folder of a save file, unless it is the one of the game. Returns false if that fails. */
bool save_path_create_folder (path_t *save, path_t *game);

#endif
