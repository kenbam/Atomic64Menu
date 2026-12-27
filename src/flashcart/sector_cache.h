/**
 * @file sector_cache.h
 * @brief Cache between FatFs and the SD card
 * @ingroup flashcart
 */

#ifndef SECTOR_CACHE_H__
#define SECTOR_CACHE_H__

#include <stdbool.h>
#include <stdint.h>

/** Bytes of cartridge memory that sector_cache_use_cart_memory() needs. */
#define SECTOR_CACHE_CART_MEMORY_SIZE   ((2 * 1024 + 64) * 1024)

/**
 * @brief Read large blocks through cartridge memory, and keep directories and small files there.
 *
 * Turn it off before anything is loaded into the cartridge for a game.
 *
 * @param memory PI address of memory nobody else uses, or NULL to turn it off.
 */
void sector_cache_use_cart_memory (void *memory);

/**
 * @brief Get cartridge memory for a read of up to 64 KB, to copy from there with DMA while the menu goes on.
 *
 * @return PI address, or NULL if there is none. The next access to the card waits for the DMA, then it may overwrite this.
 */
void *sector_cache_get_transfer_memory (void);

#ifdef FEATURE_PERF_TRACE
/** @brief What reading the card took, for remote.c, which starts again at 0 in every frame. */
typedef struct {
    int commands;
    uint32_t us;
    uint32_t longest_us;
} sector_cache_times_t;

extern sector_cache_times_t sector_cache_times;
#endif

/**
 * @brief Set what is called after each access to the card, so that a screen can move during a long operation. NULL for nothing.
 *
 * FatFs is busy at that time, so it must not use the card.
 */
void sector_cache_on_access (void (*step) (void));

/**
 * @brief f_mkdir() with fewer commands.
 *
 * FatFs clears the first cluster of a new directory one sector at a time. With a slow card that takes 0.7 s for a cluster of
 * 32 KB, and longer for a larger one. This writes the empty sectors 8 KB at a time, in the same order and before anything else.
 *
 * @param path Path without the prefix of the file system.
 * @return true if the directory was made or is already there.
 */
bool sector_cache_make_directory (const char *path);

/** @brief How many reads and writes have failed for good. */
uint32_t sector_cache_get_failures (void);

/** @brief Read the first sector from the card itself. Returns whether that worked. */
bool sector_cache_card_answers (void);

/** @brief Whether the card stopped working. Only reads from it if something has failed since the last call. */
bool sector_cache_card_is_dead (void);

/** @brief While this is on, reads are not part of a song. Otherwise the song would lose what was read ahead for it. */
void sector_cache_leave_stream (bool leave);

/** @brief Don't call the step of sector_cache_on_access() while this is on. */
void sector_cache_hold_step (bool hold);

#ifdef FEATURE_PERF_TRACE
/** @brief Whether tools/console marked the menu, so that it drops all writes and a test can't change the owner's card. */
bool sector_cache_is_read_only (void);
#endif

#endif /* SECTOR_CACHE_H__ */
