/**
 * @file game_type.h
 * @brief What starts a game: the console, the disk drive or an emulator
 * @ingroup menu
 */

#ifndef GAME_TYPE_H__
#define GAME_TYPE_H__

#include <stdbool.h>
#include <stddef.h>

/** @brief The cartridges of other systems, which looks draw for a game without a cover. */
typedef enum {
    CARTRIDGE_OWN,          /**< Or one without a shape */
    CARTRIDGE_NES,
    CARTRIDGE_SNES,
    CARTRIDGE_GAME_BOY,
    CARTRIDGE_GAME_BOY_COLOR,
    CARTRIDGE_MASTER_SYSTEM,
    CARTRIDGE_GAME_GEAR,
    CARTRIDGE_GENESIS,
} cartridge_t;

/** @brief A system that runs in an emulator. */
typedef struct {
    const char *extension;      /**< Of its games */
    const char *short_name;     /**< "SNES" */
    const char *name;           /**< "Super Nintendo" */
    cartridge_t cartridge;
} game_system_t;

/** @brief The system of an emulated game, or NULL for other files. */
const game_system_t *game_type_get_system (const char *path);

/** @brief The system that a folder is named after, like "SNES" or "Sega Master System (Europe)". NULL if there is none. */
const game_system_t *game_type_get_folder_system (const char *name);

/** @brief A game for the console itself. */
bool game_type_is_rom (const char *path);

/** @brief A 64DD disk. */
bool game_type_is_disk (const char *path);

/** @brief A game of another console, like the NES. */
bool game_type_is_emulated (const char *path);

/** @brief Put the system of an emulated game before its version, like "SNES Europe". Nothing changes for other games. */
void game_type_add_system (const char *path, char *version, size_t size);

#endif
