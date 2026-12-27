/**
 * @file game_texts.h
 * @brief The texts about all games, from one file
 * @ingroup menu
 *
 * menu/texts.pack holds what would otherwise be thousands of small files in menu/metadata. tools/library/text_pack.py makes it.
 * The first of these places that has a text wins. An empty file there means that the game has no such text.
 *  1. menu/my-texts/1122334455667788, with the check code of one exact ROM. Only the player writes to my-texts.
 *  2. menu/metadata/rom/1122334455667788, or the pack with this check code
 *  3. menu/my-texts/NKTE
 *  4. menu/metadata/N/K/T/E, or the pack with this game code
 *  5. menu/metadata/N/K/T, or the pack without a region
 *  6. The pack with another region
 * A hack has the game code of its original, so what is for its check code comes first. In 2, 4 and 5, the pack only has what is missing in the directory. If it is marked to come first and has the game,
 * the directory is not looked at.
 */

#ifndef GAME_TEXTS_H__
#define GAME_TEXTS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GAME_TEXTS_PATH_SIZE    (128)

/** The places, in their order. */
typedef enum {
    GAME_TEXTS_MY_ROM,
    GAME_TEXTS_ROM,
    GAME_TEXTS_MY_GAME,
    GAME_TEXTS_GAME,
    GAME_TEXTS_ALL_REGIONS,
    GAME_TEXTS_OTHER_REGION,
    GAME_TEXTS_PLACES,
} game_texts_place_t;

/** All texts of one game in the pack. Free it with game_texts_free(). */
typedef struct game_texts_s game_texts_t;

/** @brief Read the list of games in the pack, so that no page has to wait for it. */
void game_texts_init (const char *storage_prefix);

/**
 * @brief Find out where to look for the texts of a game.
 *
 * @param directory GAME_TEXTS_PATH_SIZE bytes. Empty if there is none to look at.
 * @param texts What the pack has, or NULL
 * @return false after a read error. Later places can have the texts of another game then, because hacks have the code of their original.
 */
bool game_texts_open (const char *storage_prefix, const char game_code[4], uint64_t check_code, game_texts_place_t place,
    char *directory, game_texts_t **texts);

/** @brief The same without reading the texts. Unless they are NULL, call game_texts_continue() until it returns false. */
bool game_texts_start (const char *storage_prefix, const char game_code[4], uint64_t check_code, game_texts_place_t place,
    char *directory, game_texts_t **texts);

/** @brief Read a part, about as much as fits in a frame. Returns true if there is more to do. Sets `texts` to NULL after an error. */
bool game_texts_continue (game_texts_t **texts);

void game_texts_free (game_texts_t *texts);

/** @brief Get one text, such as "metadata.ini". NULL if there is none, also when `texts` is NULL. */
const char *game_texts_get (const game_texts_t *texts, const char *name);

/**
 * @brief Read one text of a game, such as "trivia.txt", from wherever it is.
 *
 * It opens its files itself, so other reads can be in progress. The place with the metadata.ini of a game is the last one,
 * so a hack with texts of its own gets none of its original.
 *
 * @param text Cut after a whole line if it doesn't fit. Empty if there is none.
 * @return false if there is none, or after a read error
 */
bool game_text_read (const char *storage_prefix, const char game_code[4], uint64_t check_code, const char *name, char *text, size_t size);

#endif
