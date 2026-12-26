/**
 * @file name_match.h
 * @brief Compare names with what somebody types to find them
 * @ingroup menu
 */

#ifndef NAME_MATCH_H__
#define NAME_MATCH_H__

typedef enum {
    NAME_NO_MATCH,
    NAME_MATCH_INSIDE,  /**< In the middle of a word */
    NAME_MATCH_WORD,    /**< From the start of a word */
    NAME_MATCH_START,   /**< From the start of the name, without "The" or "A" */
} name_match_t;

/**
 * @brief Look for a query in a name.
 *
 * Case, accents, spaces and punctuation don't matter: "marioka" finds "Mario Kart 64", "pokemon" finds "Pokémon Snap".
 *
 * @param query Letters and digits. An empty one matches every name.
 */
name_match_t name_match (const char *name, const char *query);

/** @brief The name without "The", "A" or "An" in front, for sorting. */
const char *name_skip_article (const char *name);

#endif /* NAME_MATCH_H__ */
