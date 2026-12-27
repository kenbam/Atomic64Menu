/**
 * @file cover_pack.h
 * @brief All covers for the grid view in one file, so that showing one takes a single read
 * @ingroup menu
 *
 * tools/covers/make_cover_pack.py makes the file on a PC.
 */

#ifndef COVER_PACK_H__
#define COVER_PACK_H__

#include <stdbool.h>
#include <stdint.h>

#include <surface.h>

/** Size of a tile in the grid. Covers fit inside without scaling. */
#define COVER_PACK_WIDTH    (138)
#define COVER_PACK_HEIGHT   (106)

/** @brief Call it before the first cover. Does nothing the next time. */
void cover_pack_open (const char *storage_prefix);

/** @brief Copy a bit more of the pack into cartridge memory, so that covers don't need the card. Call it once per frame. Returns true while it copies. */
bool cover_pack_poll (void);

/**
 * @brief Load the cover of a ROM.
 *
 * @param rom_path Path with or without the storage prefix.
 * @return A surface for the caller to free, or NULL, see cover_pack_is_missing().
 *         Its pixels may still be on their way, see cover_pack_wait().
 */
surface_t *cover_pack_load (const char *rom_path);

/** @brief The same at half the size, for a menu without an Expansion Pak. It never takes memory for the whole cover. */
surface_t *cover_pack_load_small (const char *rom_path);

/** @brief After a read error: the last cover was not loaded, but may be if you try again on a later frame. False after several tries. */
bool cover_pack_is_waiting (void);

/** @brief The pack has no cover for the last one, or it can't be read. Otherwise a load that failed may work on a later frame, like after memory was freed. */
bool cover_pack_is_missing (void);

/** @brief The last cover is only missing because of read errors. Later it may be there. */
bool cover_pack_gave_up (void);

/** @brief There is no pack, or it can't be read. False until somebody asked for a cover. */
bool cover_pack_is_gone (void);
/** @brief The pack could not be read several times in a row. A load still tries again every few seconds, as the card can come back. */
bool cover_pack_is_unreadable (void);

/** @brief Average of four pixels */
static inline uint16_t cover_pack_mix (uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
    #define SPREAD(p) (((p) | ((uint32_t)(p) << 16)) & 0x07C0F83E)
    uint32_t sum = ((SPREAD(a) + SPREAD(b) + SPREAD(c) + SPREAD(d)) >> 2) & 0x07C0F83E;
    #undef SPREAD
    return sum | (sum >> 16) | 1;
}

/** @brief Wait until the pixels of a cover are there. Call it before drawing or freeing the cover. */
void cover_pack_wait (const surface_t *cover);

/** @brief Free the index. It is read again for the next cover. */
void cover_pack_free_index (void);

/** @brief Close the file and free the index. */
void cover_pack_close (void);

#endif /* COVER_PACK_H__ */
