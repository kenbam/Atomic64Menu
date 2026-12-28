/**
 * @file discover_shelves.h
 * @brief Chooses the games for the Discover tab
 * @ingroup menu
 *
 * Works on the library index and what was played, without reading the card. Versions of a game count as one.
 * Games that library_check.h did not find are left out.
 */

#ifndef DISCOVER_SHELVES_H__
#define DISCOVER_SHELVES_H__

#include <time.h>

#include "bookkeeping.h"
#include "playtime.h"

#define SHELF_GAMES_MAX         (12)
#define TONIGHT_GAMES           (4)   /**< At most in discover_tonight() */
#define DISCOVER_PLAYERS_MAX    (4)
#define DISCOVER_PLAYED_SECONDS (10 * 60)   /**< Less only counts as tried */

typedef struct {
    int count;
    uint16_t games[SHELF_GAMES_MAX];
} shelf_t;

/** What is known about playing a game. Only filled in for the version that library_game_t.best names. */
typedef struct {
    int64_t last_played;    /**< 0 if never */
    uint32_t seconds;
    uint16_t last_version;  /**< The version that was played last */
    bool favorite;
} played_t;

/** One per game that the library had when it was made. The library can have more by now. */
typedef struct {
    int count;
    played_t games[];
} played_list_t;

/** @brief Nothing for a game that is not in the list. */
const played_t *discover_find_played (const played_list_t *played, int game);

/** @return A list for the caller to free, or NULL if there is no memory. */
played_list_t *discover_get_played (const playtime_db_t *playtime, const bookkeeping_t *bookkeeping);

/** @brief The games played last. */
shelf_t discover_continue (const played_list_t *played);

/** @brief Whether there is any game that can be suggested for this many players. 0 for any number. */
bool discover_has_suggestion (int players);

/**
 * @brief A few games of different kinds for this many players.
 *
 * @param seed The same seed gives the same games.
 * @param skip Shelves whose games are left out. NULL is an empty one.
 */
shelf_t discover_tonight (int players, uint32_t seed, const shelf_t *const *skip, int skip_count);

/** @brief Random games that were never really played. */
shelf_t discover_not_played (const played_list_t *played, uint32_t seed, const shelf_t *const *skip, int skip_count);

/** @brief Favorites, and games with a lot of playtime, that were not played for two months. */
shelf_t discover_forgotten (const played_list_t *played, time_t now, const shelf_t *skip);

/** @brief Random games that came out in the month of `now`, the same ones all day. Empty if there are only a few or the clock is not set. */
shelf_t discover_month (time_t now, const shelf_t *const *skip, int skip_count);

/** @brief Games like this one. */
shelf_t discover_similar (int game);

/** @brief More games of the same developer. */
shelf_t discover_same_developer (int game, const shelf_t *skip);

/** @brief Put other games in the place of those that are not on the card. The rest stays. Returns true if there were any. */
bool discover_replace_missing (shelf_t *shelf, const shelf_t *others);

/** @brief Add games from another shelf that are not in this one, up to `max`. */
void discover_add_games (shelf_t *shelf, const shelf_t *others, int max);

/** @brief Find a game from its path or its stable ID. Returns -1 if it is not in the library. */
int discover_find_game (const char *path, const char *game_id);

#endif /* DISCOVER_SHELVES_H__ */
