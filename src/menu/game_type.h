/**
 * @file game_type.h
 * @brief What starts a game: the console, the disk drive or an emulator
 * @ingroup menu
 */

#ifndef GAME_TYPE_H__
#define GAME_TYPE_H__

#include <stdbool.h>

/** @brief A game for the console itself. */
bool game_type_is_rom (const char *path);

/** @brief A 64DD disk. */
bool game_type_is_disk (const char *path);

/** @brief A game of another console, like the NES. */
bool game_type_is_emulated (const char *path);

#endif
