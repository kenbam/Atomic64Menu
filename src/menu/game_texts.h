/**
 * @file game_texts.h
 * @brief The texts about all games, from one file
 * @ingroup menu
 *
 * menu/texts.pack holds what would otherwise be thousands of small files in menu/metadata. tools/library/text_pack.py makes it.
 * A file that is in menu/metadata wins over the one in the pack.
 */

#ifndef GAME_TEXTS_H__
#define GAME_TEXTS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** All texts of one game. Free it with free(). */
typedef struct game_texts_s game_texts_t;

/** @brief Read the texts for a game code, or those of another region. A last letter of 0 means the texts for all regions. NULL if there are none. */
game_texts_t *game_texts_load (const char *storage_prefix, const char game_code[4]);

/** @brief Read the texts for one exact ROM. Hacks share the game code of another game. */
game_texts_t *game_texts_load_own (const char *storage_prefix, uint64_t check_code);

/** @brief Get one text, such as "metadata.ini". NULL if there is none, also when `texts` is NULL. */
const char *game_texts_get (const game_texts_t *texts, const char *name);

/**
 * @brief Read one text of a game, such as "trivia.txt", from menu/metadata or the pack.
 *
 * It opens its files itself, so other reads can be in progress.
 *
 * @param text Cut after a whole line if it doesn't fit. Empty if there is none.
 * @return false if there is none, or after a read error
 */
bool game_text_read (const char *storage_prefix, const char game_code[4], uint64_t check_code, const char *name, char *text, size_t size);

#endif
