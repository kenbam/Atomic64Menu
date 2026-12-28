/**
 * @file discover_shelves.c
 * @brief Chooses the games for the Discover tab
 * @ingroup menu
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "discover_shelves.h"
#include "library_check.h"
#include "library_index.h"

#define CONTINUE_GAMES          (8)
#define MUCH_PLAYED_SECONDS     (30 * 60)
#define MONTH_GAMES_MIN         (4)
#define CLOCK_SET_YEAR          (2020)
#define FORGOTTEN_AFTER_SECONDS (60 * 24 * 60 * 60)

static bool shelf_contains (const shelf_t *shelf, int game) {
    for (int i = 0; shelf && i < shelf->count; i++) {
        if (library_index_get(shelf->games[i])->best == library_index_get(game)->best) {
            return true;
        }
    }
    return false;
}

static bool shelves_contain (const shelf_t *const *shelves, int count, int game) {
    for (int i = 0; i < count; i++) {
        if (shelf_contains(shelves[i], game)) {
            return true;
        }
    }
    return false;
}

static void shelf_add (shelf_t *shelf, int game) {
    if (shelf->count < SHELF_GAMES_MAX) {
        shelf->games[shelf->count++] = game;
    }
}

/** The version to show of a game that was played, or -1 if it is not on the card anymore. */
static int get_played_version (const played_list_t *played, int game) {
    int version = played->games[game].last_played ? played->games[game].last_version : game;
    return !library_check_is_missing(version) ? version : !library_check_is_missing(game) ? game : -1;
}

/** The check code is the last part of the ID, like NKTE-00-3E5055B62E92DA52. */
static uint64_t get_check_code (const char *game_id) {
    const char *code = strrchr(game_id, '-');
    return code ? strtoull(code + 1, NULL, 16) : 0;
}

int discover_find_game (const char *path, const char *game_id) {
    return library_index_find(path, get_check_code(game_id));
}

const played_t *discover_find_played (const played_list_t *played, int game) {
    static const played_t nothing = { 0 };
    return game < played->count ? &played->games[game] : &nothing;
}

played_list_t *discover_get_played (const playtime_db_t *playtime, const bookkeeping_t *bookkeeping) {
    played_list_t *played = calloc(1, sizeof(*played) + (library_index_count() * sizeof(played->games[0])));
    if (!played) {
        return NULL;
    }
    played->count = library_index_count();
    for (uint32_t i = 0; i < playtime->count; i++) {
        const playtime_entry_t *entry = &playtime->entries[i];
        int game = entry->path ? discover_find_game(entry->path, entry->game_id) : -1;
        if (game < 0) {
            continue;
        }
        played_t *total = &played->games[library_index_get(game)->best];
        uint64_t seconds = total->seconds + entry->total_seconds;
        total->seconds = seconds < UINT32_MAX ? seconds : UINT32_MAX;
        if (entry->last_played > total->last_played) {
            total->last_played = entry->last_played;
            total->last_version = game;
        }
    }
    for (int i = 0; i < FAVORITES_COUNT; i++) {
        const bookkeeping_item_t *item = &bookkeeping->favorite_items[i];
        if (item->bookkeeping_type != BOOKKEEPING_TYPE_EMPTY && path_has_value(item->primary_path)) {
            int game = discover_find_game(path_get(item->primary_path), item->game_id);
            if (game >= 0) {
                played->games[library_index_get(game)->best].favorite = true;
            }
        }
    }
    return played;
}

static bool is_later (const played_t *a, const played_t *b) {
    return a->last_played > b->last_played;
}

static bool is_loved_more (const played_t *a, const played_t *b) {
    return a->favorite != b->favorite ? a->favorite : a->seconds > b->seconds;
}

/** Keeps the first `max` games in this order that are still on the card. Needs room for one more. Returns their new number. */
static int insert_played (const played_list_t *played, int game, int *games, int count, int max, bool (*is_before) (const played_t *, const played_t *)) {
    int at = count;
    while (at > 0 && is_before(&played->games[game], &played->games[games[at - 1]])) {
        at--;
    }
    if (at >= max || get_played_version(played, game) < 0) {
        return count;
    }
    memmove(&games[at + 1], &games[at], (count - at) * sizeof(games[0]));
    games[at] = game;
    return count < max ? count + 1 : max;
}

shelf_t discover_continue (const played_list_t *played) {
    int last[2], games[CONTINUE_GAMES + 1];
    int last_count = 0, count = 0;
    for (int i = 0; i < played->count; i++) {
        if (played->games[i].last_played > 0) {
            last_count = insert_played(played, i, last, last_count, 1, is_later);
            if (played->games[i].seconds >= DISCOVER_PLAYED_SECONDS) {
                count = insert_played(played, i, games, count, CONTINUE_GAMES, is_later);
            }
        }
    }
    // The last game always counts, the others only if they were more than a try.
    shelf_t shelf = {0};
    if (last_count > 0) {
        shelf_add(&shelf, get_played_version(played, last[0]));
    }
    for (int i = 0; i < count && shelf.count < CONTINUE_GAMES; i++) {
        if (games[i] != last[0]) {
            shelf_add(&shelf, get_played_version(played, games[i]));
        }
    }
    return shelf;
}

static uint32_t next_random (uint32_t *state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

/** Fill the shelf with random games out of those with a weight. Clears the weights of the games it took. */
static void shelf_add_random (shelf_t *shelf, uint8_t *weights, int games, uint32_t seed, bool different) {
    uint32_t state = (seed * 2654435761u) | 1;
    while (shelf->count < games) {
        uint32_t total = 0;
        for (int i = 0; i < library_index_count(); i++) {
            total += weights[i];
        }
        if (total == 0) {
            break;
        }
        uint32_t position = next_random(&state) % total;
        int game = 0;
        while (position >= weights[game]) {
            position -= weights[game++];
        }
        weights[game] = 0;
        shelf_add(shelf, game);
        for (int i = 0; different && i < library_index_count(); i++) {
            if (library_index_get(i)->genres == library_index_get(game)->genres) {
                weights[i] = 0;
            }
        }
    }
}

static bool is_for_players (const library_game_t *game, int players) {
    return game->players_min <= players && game->players_max >= players;
}

bool discover_has_suggestion (int players) {
    for (int i = 0; i < library_index_count(); i++) {
        const library_game_t *game = library_index_get(i);
        if (game->suggest > 0 && game->best == i && !library_check_is_missing(i) && (players == 0 || is_for_players(game, players))) {
            return true;
        }
    }
    return false;
}

shelf_t discover_tonight (int players, uint32_t seed, const shelf_t *const *skip, int skip_count) {
    shelf_t shelf = {0};
    uint8_t *weights = calloc(library_index_count(), 1);
    if (!weights) {
        return shelf;
    }
    for (int i = 0; i < library_index_count(); i++) {
        const library_game_t *game = library_index_get(i);
        if (game->best == i && !library_check_is_missing(i) && is_for_players(game, players)
            && !shelves_contain(skip, skip_count, i)) {
            weights[i] = game->suggest;
        }
    }
    shelf_add_random(&shelf, weights, TONIGHT_GAMES, seed, true);
    free(weights);
    return shelf;
}

shelf_t discover_not_played (const played_list_t *played, uint32_t seed, const shelf_t *const *skip, int skip_count) {
    shelf_t shelf = {0};
    uint8_t *weights = calloc(library_index_count(), 1);
    if (!weights) {
        return shelf;
    }
    for (int i = 0; i < library_index_count(); i++) {
        const library_game_t *game = library_index_get(i);
        if (game->best == i && !library_check_is_missing(i) && discover_find_played(played, i)->seconds < DISCOVER_PLAYED_SECONDS
            && !shelves_contain(skip, skip_count, i)) {
            weights[i] = game->suggest;
        }
    }
    shelf_add_random(&shelf, weights, SHELF_GAMES_MAX, seed, false);
    free(weights);
    return shelf;
}

shelf_t discover_month (time_t now, const shelf_t *const *skip, int skip_count) {
    shelf_t shelf = {0};
    struct tm *today = localtime(&now);
    uint8_t *weights = calloc(library_index_count(), 1);
    if (!weights || !today || today->tm_year < CLOCK_SET_YEAR - 1900) {
        free(weights);
        return shelf;
    }
    for (int i = 0; i < library_index_count(); i++) {
        const library_game_t *game = library_index_get(i);
        const library_facts_t *facts = library_index_get_facts(i);
        if (facts && facts->month == today->tm_mon + 1 && game->best == i && !library_check_is_missing(i)
            && !shelves_contain(skip, skip_count, i)) {
            weights[i] = game->suggest;
        }
    }
    shelf_add_random(&shelf, weights, SHELF_GAMES_MAX, (today->tm_year * 366) + today->tm_yday, false);
    free(weights);
    if (shelf.count < MONTH_GAMES_MIN) {
        shelf.count = 0;
    }
    return shelf;
}

shelf_t discover_forgotten (const played_list_t *played, time_t now, const shelf_t *skip) {
    int games[SHELF_GAMES_MAX + 1];
    int count = 0;
    for (int i = 0; i < played->count; i++) {
        const played_t *game = &played->games[i];
        // The clock may not be set, then nothing is long ago.
        if ((game->favorite || game->seconds >= MUCH_PLAYED_SECONDS) && now > game->last_played + FORGOTTEN_AFTER_SECONDS
            && !shelf_contains(skip, i)) {
            count = insert_played(played, i, games, count, SHELF_GAMES_MAX, is_loved_more);
        }
    }
    shelf_t shelf = {0};
    for (int i = 0; i < count; i++) {
        shelf_add(&shelf, get_played_version(played, games[i]));
    }
    return shelf;
}

shelf_t discover_similar (int game) {
    shelf_t shelf = {0};
    const library_game_t *info = library_index_get(game);
    for (int i = 0; i < LIBRARY_SIMILAR && info->similar[i] != LIBRARY_NO_GAME; i++) {
        if (!library_check_is_missing(info->similar[i])) {
            shelf_add(&shelf, info->similar[i]);
        }
    }
    return shelf;
}

shelf_t discover_same_developer (int game, const shelf_t *skip) {
    shelf_t shelf = {0};
    const library_game_t *info = library_index_get(game);
    while (library_index_text(info->developer)[0] && shelf.count < SHELF_GAMES_MAX) {
        int next = -1;
        for (int i = 0; i < library_index_count(); i++) {
            const library_game_t *other = library_index_get(i);
            // The well-known ones first.
            if (other->developer == info->developer && other->best == i && i != info->best && !library_check_is_missing(i)
                && (next < 0 || other->suggest > library_index_get(next)->suggest)
                && !shelf_contains(&shelf, i) && !shelf_contains(skip, i)) {
                next = i;
            }
        }
        if (next < 0) {
            break;
        }
        shelf_add(&shelf, next);
    }
    return shelf;
}

void discover_add_games (shelf_t *shelf, const shelf_t *others, int max) {
    for (int i = 0; i < others->count && shelf->count < max; i++) {
        if (!shelf_contains(shelf, others->games[i])) {
            shelf_add(shelf, others->games[i]);
        }
    }
}

bool discover_replace_missing (shelf_t *shelf, const shelf_t *others) {
    bool changed = false;
    int next = 0;
    for (int i = 0; i < shelf->count; i++) {
        if (!library_check_is_missing(shelf->games[i])) {
            continue;
        }
        changed = true;
        while (next < others->count && shelf_contains(shelf, others->games[next])) {
            next++;
        }
        if (next < others->count) {
            shelf->games[i] = others->games[next++];
        } else {
            shelf->count--;
            memmove(&shelf->games[i], &shelf->games[i + 1], (shelf->count - i) * sizeof(shelf->games[0]));
            i--;
        }
    }
    return changed;
}
