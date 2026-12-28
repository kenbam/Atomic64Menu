/**
 * @file library_index.h
 * @brief What is known about every game on the card, from one file
 * @ingroup menu
 *
 * library_maker.c makes the file and adds new games, tools/library/make_library_index.py makes it on a PC.
 */

#ifndef LIBRARY_INDEX_H__
#define LIBRARY_INDEX_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "menu_paths.h"

#define LIBRARY_SIMILAR     (8)
#define LIBRARY_NO_GAME     (0xFFFF)
#define LIBRARY_NO_TEXT     (0xFFFFFFFF)

#define LIBRARY_FILE        MENU_DIR "/library.idx"
#define LIBRARY_MAGIC       (0x4C494231)    /**< "LIB1" */
#define LIBRARY_GAMES_MAX   (8192)
#define LIBRARY_TEXTS_MAX   (1024 * 1024)   /**< Bytes */

/** The start of the file */
typedef struct {
    uint32_t magic;
    uint16_t facts_size;    /**< Of one game. 0 in the files of older tools, which have none. */
    uint16_t count;
    uint32_t text_size;
    uint32_t checksum;      /**< Of everything after the header */
} library_header_t;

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

/** Flags of library_facts_t. The other bits are free. */
#define LIBRARY_DEVELOPER_UNKNOWN   (1)         /**< library_game_t has the publisher in its place */
#define LIBRARY_KEEP_SUGGEST        (2)         /**< `suggest` comes from the playlists of the player */
#define LIBRARY_NO_FACTS            (0x8000)    /**< Only in memory, for a file from an older tool */

/** For searches. Offsets for library_index_text(). */
typedef struct {
    uint32_t genres;        /**< All of them, with commas */
    uint32_t publisher;
    uint32_t series;
    uint8_t month;          /**< When it came out, 1 to 12, or 0 if unknown */
    uint8_t day;            /**< 1 to 31, or 0 if unknown */
    uint16_t flags;
    uint32_t file_size;     /**< To notice another file with this name. 0 if unknown, like the time. */
    uint32_t file_time;     /**< As in directory_t */
    uint32_t games_stamp;   /**< Of the games.idx that the texts come from, or 0 if they come from somewhere else */
} library_facts_t;

/** @brief Read the file. Without a good one, the library is empty. After many read errors, library_check_poll() reads the rest later. */
void library_index_load (const char *storage_prefix);

/** @brief There were read errors, and the library is empty until the rest of the file is read. */
bool library_index_is_loading (void);

/** @brief The file is there, but there was no memory for it. The library is empty then, and nothing may replace the file. */
bool library_index_does_not_fit (void);

/** @brief It does not fit because it is too large for this console, so trying again does not help. */
bool library_index_is_too_large (void);

/** @brief Read a part of the rest. Returns false after a read error. */
bool library_index_continue (void);

/** @brief Number of games, 0 without the file. */
int library_index_count (void);

const library_game_t *library_index_get (int game);

/** @brief More about a game, or NULL if it comes from an older tool. */
const library_facts_t *library_index_get_facts (int game);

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

/**
 * @brief Find the version of a game to play by its code, in any region.
 *
 * @param codes One game code, or more with commas between them, such as "CLBE,NLBP". What follows a space is ignored.
 * @return Index of a game that is on the card, or -1.
 */
int library_index_find_code (const char *codes);

/**
 * @brief Find games below a folder, the best suggestions last. Each title counts once.
 *
 * @param folder Path with or without the storage prefix.
 * @return How many there are in `found`, at most `count`.
 */
int library_index_find_in_folder (const char *folder, uint16_t *found, int count);

/** @brief The folders in another folder that have games in them or further down. */
typedef struct {
    uint32_t *names;    /**< Hashes, sorted. For the caller to free. */
    int count;
} library_folders_t;

/** @brief Look through the library once for all folders in `folder`. */
library_folders_t library_index_find_folders (const char *folder);

/** @brief Whether a folder has games. `name` is its name without a path. */
bool library_folders_have (const library_folders_t *folders, const char *name);

/**
 * @brief Add the folder to the note of a game when another game has the same title and version.
 *
 * Two of them in the same folder get their file extension.
 *
 * @param game Index of the game, or -1.
 * @param one_folder All rows of the list are from the same folder.
 * @param note Text from game_name_get_version().
 */
void library_index_tell_apart (int game, bool one_folder, char *note, size_t size);

/** @brief Compare the games with the title of this one again, after it was added or turned out to be missing. */
void library_index_forget_twins (int game);

/** @brief Another number each time that there are new games, or that the versions of games changed. */
int library_index_get_revision (void);

/** @name For library_maker.c
 *
 * The rest of the menu doesn't see new games before library_index_publish(). Their numbers don't change.
 * @{
 */

/** @brief Look at the texts before anything is added, a few of them in each call. Returns true at the end. */
bool library_index_prepare_adding (bool *failed);
void library_index_end_adding (void);

/** @brief Get the offset of a text, or LIBRARY_NO_TEXT without memory. */
uint32_t library_index_add_text (const char *text);

/** @brief The number of a text, below library_index_text_slots(). Both change when texts are added. */
uint32_t library_index_find_text (uint32_t offset);
uint32_t library_index_text_slots (void);

/** @brief Add a game with a new path. Returns its number, or -1 if there is no room. */
int library_index_add (const library_game_t *game, const library_facts_t *facts);
void library_index_set_title (int game, uint32_t title);
library_game_t *library_index_change (int game);
library_facts_t *library_index_change_facts (int game);

/** @brief Show the new games to the menu. */
void library_index_publish (void);

/** @brief Whether the library came from a file. */
bool library_index_has_file (void);

/** @brief Whether the list has all the games it can have. Without an Expansion Pak those are fewer. */
bool library_index_is_full (void);

/** @brief The most games that the list can have on this console, or more. */
int library_index_max_count (void);

/** @brief Whether this console can load a list with so many games and so many bytes of texts. */
bool library_index_fits (uint32_t count, uint32_t text_size);

/** @brief Whether this much memory can be used without taking it from the covers and the game page. */
bool library_index_has_room (size_t bytes);

/** @brief The number of games with the new ones. */
int library_index_all_count (void);

/** @brief As library_index_find(), but only by path, and also for the new ones. */
int library_index_find_new (const char *path);

/** @brief The games in the order of the file. */
int library_index_get_sorted (int place);

uint32_t library_index_add_checksum (uint32_t checksum, const uint32_t *words, size_t count);

/** @} */

#endif /* LIBRARY_INDEX_H__ */
