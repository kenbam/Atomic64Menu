/**
 * @file disk_match.h
 * @brief What a 64DD disk needs to run, worked out from its ID
 * @ingroup menu
 */

#ifndef DISK_MATCH_H__
#define DISK_MATCH_H__

#include <stdbool.h>
#include <stdint.h>

#include "disk_info.h"

/** The cartridge can hold this many disks and switches between them with its button. */
#define DISK_SET_MAX            (4)

/** The disk tables are kept behind the ROM, at 32 MB. */
#define DISK_GAME_MAX_SIZE      (32 * 1024 * 1024)

/** The game has the right region and does not look modified. */
#define DISK_GAME_SCORE_PERFECT (100)

/** @brief The startup program (IPL) of a kind of drive. */
typedef struct {
    const char *name;       /**< As shown on screen */
    const char *file_name;  /**< Name to ask for, any other works too */
    char code[4];           /**< Game code in the header of the file */
} disk_ipl_t;

/** @brief Get the IPL that a disk starts with. */
const disk_ipl_t *disk_match_ipl (disk_region_t region);

/**
 * @brief Check the header of an IPL file.
 *
 * @param header The first 64 bytes.
 * @return The version plus 1, or 0 if it is not this IPL.
 */
int disk_match_ipl_version (const disk_ipl_t *ipl, const uint8_t *header);

/**
 * @brief Get the game code of the cartridge game that an expansion disk needs.
 *
 * @param code Receives 4 characters and a terminator.
 * @return false if the disk runs by itself.
 */
bool disk_match_game_code (const disk_info_t *disk, char code[5]);

/** @brief Get the title of the game that has expansion disks, or NULL if the game code has none. */
const char *disk_match_game_title (const char *game_code);

/** @brief Check if a file name looks like one of the games with expansion disks. */
bool disk_match_name_is_likely (const char *file_name);

/** @brief Rate how likely a folder has 64DD disks or their games, from 0 to 3. */
int disk_match_folder_priority (const char *folder);

/**
 * @brief Rate how well a ROM fits an expansion disk.
 *
 * @return 0 if the disk does not work with it, more is better.
 */
int disk_match_game_score (const disk_info_t *disk, const char game_code[4], uint8_t version, int64_t size, const char *file_name);

/** @brief Check if a disk asks for other disks while it runs. */
bool disk_match_has_set (const disk_info_t *disk);

/**
 * @brief Rate how well a disk fits among the disks that are swapped with another one.
 *
 * @param position Receives the place in the set, from 1.
 * @return 0 if they do not belong together, more is better.
 */
int disk_match_set_score (const disk_info_t *disk, const char *path, const disk_info_t *other, const char *other_path, int *position);

#endif /* DISK_MATCH_H__ */
