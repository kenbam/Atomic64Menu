/**
 * @file game_type.h
 * @brief What starts a game: the console, the disk drive or an emulator
 * @ingroup menu
 */

#ifndef GAME_TYPE_H__
#define GAME_TYPE_H__

#include <stdbool.h>
#include <stddef.h>

/** @brief A game for the console itself. */
bool game_type_is_rom (const char *path);

/** @brief A 64DD disk. */
bool game_type_is_disk (const char *path);

/** @brief A game of another console, like the NES. */
bool game_type_is_emulated (const char *path);

/** @brief Put the system of an emulated game before its version, like "SNES Europe". Nothing changes for other games. */
void game_type_add_system (const char *path, char *version, size_t size);

#endif
