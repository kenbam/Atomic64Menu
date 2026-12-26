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
 * @return Number of mods.
 */
int rom_mod_list (const char *storage_prefix, uint64_t check_code, rom_mod_name_t **names);

/** @return Path of the complete ROM for a mod, which the caller frees, or NULL if the mod is not one. */
char *rom_mod_get_rom_path (const char *storage_prefix, uint64_t check_code, const char *name);

/**
 * @brief Apply a mod to the ROM that was just loaded.
 *
 * After an error the ROM may be half changed and must not be started.
 */
rom_mod_err_t rom_mod_apply (const char *storage_prefix, uint64_t check_code, const char *name);

#endif /* ROM_MOD_H__ */
