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
 * @brief Load ROM metadata from the curated metadata directory tree.
 *
 * Resolves the metadata directory for the ROM's game code and loads
 * metadata.ini fields and associated text files.  Tries the region-specific
 * subdirectory first, then falls back to the region-agnostic parent.
 *
 * @param rom_path          Path to the ROM file (used to derive storage prefix)
 * @param rom_info          ROM info structure whose metadata fields are populated
 * @param include_long_description  Whether to load long description / curated text files
 */
void rom_metadata_load(path_t *rom_path, rom_info_t *rom_info, bool include_long_description);

/** Loads the same texts as rom_metadata_load(), one file per step. */
typedef struct rom_metadata_loader_s rom_metadata_loader_t;

/**
 * @brief Load metadata.ini and prepare to read the texts.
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
