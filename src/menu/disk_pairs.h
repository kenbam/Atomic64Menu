/**
 * @file disk_pairs.h
 * @brief Remembers which cartridge game an expansion disk was started with
 * @ingroup menu
 */

#ifndef DISK_PAIRS_H__
#define DISK_PAIRS_H__

/** @brief Set the file. It is read when it is needed first. */
void disk_pairs_init (const char *path);

/** @brief Get the game that a disk was started with last, or NULL. */
const char *disk_pairs_get_game (const char *disk_path);

/** @brief Get the disk that a game was started with last, or NULL. */
const char *disk_pairs_get_disk (const char *game_path);

/** @brief Remember a pair. Only writes to the card if it is not the last one already. */
void disk_pairs_set (const char *disk_path, const char *game_path);

#endif /* DISK_PAIRS_H__ */
