/**
 * @file rom_metadata.h
 * @brief ROM metadata loading from curated metadata directories
 * @ingroup menu
 */

#ifndef ROM_METADATA_H__
#define ROM_METADATA_H__

#include <stdbool.h>

#include "path.h"
#include "rom_info.h"

/**
 * @brief Find the directory for one exact ROM, for hacks and conversions that share the game code of another game.
 *
 * @param storage_prefix The storage prefix (e.g., SD card root).
 * @param check_code The check code in the ROM header.
 * @return Path of menu/metadata/rom/<16 hex digits> for the caller to free, or NULL if there is none.
 */
path_t *rom_metadata_own_directory(const char *storage_prefix, uint64_t check_code);

/**
 * @brief Load ROM metadata from the curated metadata directory tree.
 *
 * Resolves the metadata directory for the ROM's game code and loads
 * metadata.ini fields and associated text files.  Tries the directory of this exact
 * ROM first, then the region-specific one, then the region-agnostic parent.
 *
 * @param rom_path          Path to the ROM file (used to derive storage prefix)
 * @param rom_info          ROM info structure whose metadata fields are populated
 * @param include_long_description  Whether to load long description / curated text files
 */
void rom_metadata_load(path_t *rom_path, rom_info_t *rom_info, bool include_long_description);

/**
 * @brief Read one text about a game, "trivia.txt". The next directory is only tried if the file is not there.
 *
 * @return false if there is none. Then the text is empty.
 */
bool rom_metadata_read_text(const char *storage_prefix, uint64_t check_code, const char game_code[4], const char *file, char *text, size_t size);

/** Loads the same texts as rom_metadata_load(), one file per step. */
typedef struct rom_metadata_loader_s rom_metadata_loader_t;

/**
 * @brief Find the directory with the texts. metadata.ini and the texts follow in the steps.
 *
 * @param rom_path  Path to the ROM file
 * @param rom_info  Receives the texts, has to outlive the loader
 * @return NULL if there is nothing to load
 */
rom_metadata_loader_t *rom_metadata_loader_start(path_t *rom_path, rom_info_t *rom_info);

/** @return false when everything has been read */
bool rom_metadata_loader_step(rom_metadata_loader_t *loader);
void rom_metadata_loader_free(rom_metadata_loader_t *loader);

#endif // ROM_METADATA_H__
