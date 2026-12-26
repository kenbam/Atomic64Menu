/**
 * @file manuals.h
 * @brief Which games have a manual
 * @ingroup menu
 *
 * The names of the files in menu/manuals say it: "Super Mario 64 (NSME).manual" is for the game code NSME, and for other regions
 * of the game that have none. Any other name is the name of the game's file. The menu reads the folder once, when it starts.
 */

#ifndef MANUALS_H__
#define MANUALS_H__

#include "path.h"

/** @brief Read the names of all manuals. */
void manuals_init (const char *storage_prefix);

/** @brief A file was added or removed: read the names again when they are needed. */
void manuals_forget (void);

/** @brief Get the manual of a game. Doesn't read the card. The caller frees the path. NULL if there is none. */
path_t *manuals_find (const char *rom_path, const char game_code[4]);

#endif /* MANUALS_H__ */
