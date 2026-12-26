/**
 * @file library_index.h
 * @brief What is known about every game on the card, from one file
 * @ingroup menu
 *
 * tools/library/make_library_index.py makes the file on a PC.
 */

#ifndef LIBRARY_INDEX_H__
#define LIBRARY_INDEX_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LIBRARY_SIMILAR     (8)
#define LIBRARY_NO_GAME     (0xFFFF)

/** A game as it is in the file. Texts are offsets for library_index_text(), equal texts have equal offsets. */
typedef struct {
    uint64_t key;           /**< FNV-1a of the lower case path from the root of the card */
    uint64_t check_code;
    uint32_t path;          /**< Without the storage prefix and the first slash */
    uint32_t title;
    uint32_t hook;          /**< One line about the game */
    uint32_t genres;
    uint32_t developer;
    uint16_t year;          /**< 0 if unknown, like the player counts */
    uint16_t best;          /**< The version of this game to suggest, often the game itself */
    char game_code[4];
    uint8_t players_min;
    uint8_t players_max;
    uint8_t suggest;        /**< How likely to suggest it, 0 is never */
    uint8_t is_disk;
    uint16_t similar[LIBRARY_SIMILAR];  /**< Most similar first, LIBRARY_NO_GAME after the last */
} library_game_t;

/** @brief Read the file. Without a good one, the library is empty. */
void library_index_load (const char *storage_prefix);

/** @brief Number of games, 0 without the file. */
int library_index_count (void);

const library_game_t *library_index_get (int game);

const char *library_index_text (uint32_t offset);

/** @brief Full path of a game, written as in the playtime and the favorites. The storage prefix ends in a slash. */
void library_index_get_path (int game, const char *storage_prefix, char *path, size_t size);

/**
 * @brief Find a game.
 *
 * @param path Path with or without the storage prefix.
 * @param check_code Finds a file that was moved, 0 if unknown.
 * @return Index of the game, or -1.
 */
int library_index_find (const char *path, uint64_t check_code);

/** @brief Title of the game at a path, NULL if it is not known. Stays valid. */
const char *library_index_find_title (const char *path);

#endif /* LIBRARY_INDEX_H__ */
