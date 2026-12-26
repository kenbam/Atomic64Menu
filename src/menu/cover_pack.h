/**
 * @file cover_pack.h
 * @brief All covers for the grid view in one file, so that showing one takes a single read
 * @ingroup menu
 *
 * tools/covers/make_cover_pack.py makes the file on a PC.
 */

#ifndef COVER_PACK_H__
#define COVER_PACK_H__

#include <surface.h>

/** Size of a tile in the grid. Covers fit inside without scaling. */
#define COVER_PACK_WIDTH    (138)
#define COVER_PACK_HEIGHT   (108)

/** @brief Open the pack, if it isn't open. Does nothing on a card without one. */
void cover_pack_open (const char *storage_prefix);

/**
 * @brief Load the cover of a ROM.
 *
 * @param rom_path Path with or without the storage prefix.
 * @return A surface for the caller to free, or NULL if the pack has no cover for it.
 */
surface_t *cover_pack_load (const char *rom_path);

/** @brief Close the file and free the index. */
void cover_pack_close (void);

#endif /* COVER_PACK_H__ */
