/**
 * @file disk_library.h
 * @brief The 64DD disks on the card, and the cartridge games that work with them
 * @ingroup menu
 *
 * The card is searched once, a bit per frame, when something is needed from it. What was found so far
 * can be used before the search has finished.
 */

#ifndef DISK_LIBRARY_H__
#define DISK_LIBRARY_H__

#include <stdbool.h>
#include <stdint.h>

#include "disk_info.h"

#define DISK_LIBRARY_WAITING_US     (4000)  /**< Time per frame while the user waits for the result */
#define DISK_LIBRARY_HURRY_US       (12000) /**< Time per frame when nothing else goes on */
#define DISK_LIBRARY_BACKGROUND_US  (1500)  /**< Time per frame while a page is in use */

/**
 * @brief Search a bit further. Call it between frames.
 *
 * @param budget_us Time to use. A single file can take longer on a slow card.
 * @return true when the search is finished, also if the card could not be read.
 */
bool disk_library_poll (const char *storage_prefix, int budget_us);

/** @brief Check if all folders were searched that sound like they are for the N64. The others rarely have disks. */
bool disk_library_likely_folders_done (void);

/**
 * @brief Search for a game by opening every ROM, a bit per call.
 *
 * For games that disk_library_find_game() does not find, because their file name is unusual.
 *
 * @return true when the search is finished.
 */
bool disk_library_poll_all_roms (const char *storage_prefix, const disk_info_t *disk, int budget_us);

/** @brief Find the best game for an expansion disk. NULL if there is none. */
const char *disk_library_find_game (const disk_info_t *disk);

/** @brief Check if a game was found that the rest of the search can't improve on. */
bool disk_library_has_perfect_game (const disk_info_t *disk);

/** @brief Find the next game after `path` that works with the disk. NULL if there is no other one. */
const char *disk_library_next_game (const disk_info_t *disk, const char *path);

/** @brief Get the number of disks opened so far. */
int disk_library_disk_count (void);

/**
 * @brief Find the best expansion disk for a game.
 *
 * @param perfect Receives true if the rest of the search can't find a better one.
 * @return The path, or NULL if there is none.
 */
const char *disk_library_find_disk (const char game_code[4], uint8_t version, int64_t size, bool *perfect);

/** @brief Find a disk that was moved to another folder. NULL if there is none with this name. */
const char *disk_library_find_moved_disk (const char *path);

/**
 * @brief Find the disks that are swapped with this one.
 *
 * @param paths Receives the paths in the order of the set.
 * @return Number of disks, without the given one.
 */
int disk_library_find_set (const char *path, const disk_info_t *disk, const char *paths[], int max);

/** @brief Check if a ROM works with an expansion disk. Reads the header of the ROM. */
bool disk_library_game_fits (const char *rom_path, const disk_info_t *disk);

/** @brief Search again when it is needed next, for example after a file was added. */
void disk_library_forget (void);

/** @brief Search again if a part of the card could not be read. Call it when a view opens. */
void disk_library_retry_after_error (void);

#endif /* DISK_LIBRARY_H__ */
