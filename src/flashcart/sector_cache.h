/**
 * @file sector_cache.h
 * @brief Cache between FatFs and the SD card
 * @ingroup flashcart
 */

#ifndef SECTOR_CACHE_H__
#define SECTOR_CACHE_H__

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

#endif /* SECTOR_CACHE_H__ */
