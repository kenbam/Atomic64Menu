/**
 * @file name_match.h
 * @brief Compare names with what somebody types to find them
 * @ingroup menu
 */

#ifndef NAME_MATCH_H__
#define NAME_MATCH_H__

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    NAME_NO_MATCH,
    NAME_MATCH_WORD,    /**< From the start of a word */
    NAME_MATCH_START,   /**< From the start of the name, without "The" or "A" */
} name_match_t;

/**
 * @brief Look for a query at the start of every word of a name.
 *
 * Case, accents, spaces and punctuation don't matter: "marioka" finds "Mario Kart 64", "pokemon" finds "Pokémon Snap".
 *
 * @param query Letters and digits. An empty one matches every name.
 * @param next Gets a bit for each letter or digit that can follow, see name_match_key(). May be NULL.
 */
name_match_t name_match (const char *name, const char *query, uint64_t *next);

/** @brief The same words. A query finds both names or neither. */
bool name_is_same (const char *name, const char *other);

/** @brief Read one character, in lower case and without its accent. 0 if it is neither a letter nor a digit. */
char name_next_char (const char **text);

/** @brief The bit of a letter or digit. */
uint64_t name_match_key (char c);

/** @brief The name without "The", "A" or "An" in front, for sorting. */
const char *name_skip_article (const char *name);

#endif /* NAME_MATCH_H__ */
