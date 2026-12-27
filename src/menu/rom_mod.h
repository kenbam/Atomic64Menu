/**
 * @file rom_mod.h
 * @brief Mods and translations, applied to a ROM in cartridge memory
 * @ingroup menu
 *
 * They are in menu/mods/<check code of the ROM>, named after the mod: IPS or IPS32 files, or complete ROMs (.z64).
 * A complete ROM is faster for a mod that changes many megabytes.
 */

#ifndef ROM_MOD_H__
#define ROM_MOD_H__

#include <stdbool.h>
#include <stdint.h>

/** Length of a name with its zero. Files with longer names are not listed. */
#define ROM_MOD_NAME_LENGTH (96)

typedef char rom_mod_name_t[ROM_MOD_NAME_LENGTH];

/** @brief Gets how much is done, from 0 to 1. */
typedef void rom_mod_progress_t (float progress);

typedef enum {
    ROM_MOD_OK,
    ROM_MOD_ERR_MISSING,
    ROM_MOD_ERR_READ,
    ROM_MOD_ERR_FORMAT,
} rom_mod_err_t;

/**
 * @brief List the mods for a ROM in alphabetical order.
 *
 * @param names Receives the list, or NULL if there are none. The caller frees it.
 * @param complete Tells if all of the folder could be read. A folder that is missing has no mods.
 * @return Number of mods.
 */
int rom_mod_list (const char *storage_prefix, uint64_t check_code, rom_mod_name_t **names, bool *complete);

/** @return Path of the complete ROM for a mod, which the caller frees, or NULL if the mod is not one. */
char *rom_mod_get_rom_path (const char *storage_prefix, uint64_t check_code, const char *name);

/**
 * @brief Check if a mod is a program of its own. Cheats for the game then change the wrong memory, and can crash it.
 *
 * @param rom_path The game that the mod is for.
 */
bool rom_mod_is_rebuilt (const char *storage_prefix, uint64_t check_code, const char *name, const char *rom_path);

/** @return Size of the patch in bytes, or -1 if there is none. */
int64_t rom_mod_get_patch_size (const char *storage_prefix, uint64_t check_code, const char *name);

/**
 * @brief Apply a mod to the ROM that was just loaded.
 *
 * After an error the ROM may be half changed and must not be started.
 */
rom_mod_err_t rom_mod_apply (const char *storage_prefix, uint64_t check_code, const char *name, rom_mod_progress_t *progress);

/**
 * @brief Move a patch from anywhere on the card to the mods of a ROM.
 *
 * @param name Receives the name of the mod.
 * @return false if there already is a mod with this name, the name is too long, or the card can't be written.
 */
bool rom_mod_add (const char *storage_prefix, uint64_t check_code, const char *patch_path, rom_mod_name_t name);

#endif /* ROM_MOD_H__ */
