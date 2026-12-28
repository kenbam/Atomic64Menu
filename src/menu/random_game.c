/**
 * @file random_game.c
 * @brief Choose a random game, as set with "L picks from"
 * @ingroup menu
 */

#include <libdragon.h>
#include <stdlib.h>
#include <sys/param.h>

#include "favorites.h"
#include "playtime.h"
#include "random_game.h"
#include "utils/random_seed.h"

#define DAY     (24 * 60 * 60)

typedef struct {
    int row;
    uint32_t rank;      // The lowest ones are chosen from
} candidate_t;

uint32_t random_number(uint32_t limit) {
    static uint32_t state = 0x9E3779B9u;
    state = ((state ^ random_seed()) * 1664525u) + 1013904223u;
    return (state >> 8) % limit;
}

static int compare(const void *a, const void *b) {
    uint32_t lhs = ((const candidate_t *)a)->rank, rhs = ((const candidate_t *)b)->rank;
    return lhs < rhs ? -1 : lhs > rhs;
}

static uint32_t limit_to(uint64_t value, uint32_t max) {
    return value < max ? value : max;
}

/** Games never played first, then those not played for the longest time. A favorite can wait eight months less. */
static uint32_t get_surprise_rank(menu_t *menu, const char *path, const playtime_entry_t *stat) {
    uint32_t days = 3650;
    if (stat && stat->last_played > 0 && menu->current_time > stat->last_played) {
        days = limit_to((menu->current_time - stat->last_played) / DAY, days);
    }
    uint32_t score = days * 1000;
    score += !stat || stat->play_count == 0 ? 1000000 : 0;
    score += favorites_has(menu, path) ? 250000 : 0;
    score += (500 - (stat ? limit_to(stat->total_seconds / 3600, 500) : 0)) * 100;
    score += (200 - (stat ? limit_to(stat->play_count, 200) : 0)) * 50;
    return UINT32_MAX - score;
}

static bool get_rank(menu_t *menu, random_from_t from, const char *path, uint32_t *rank) {
    bool needs_playtime = from != RANDOM_FROM_ANY_GAME && from != RANDOM_FROM_FAVORITES;
    const playtime_entry_t *stat = needs_playtime ? playtime_get_if_cached(&menu->playtime, path) : NULL;
    *rank = 0;
    switch (from) {
        case RANDOM_FROM_NEVER_PLAYED: return !stat || stat->play_count == 0;
        case RANDOM_FROM_HARDLY_PLAYED: *rank = stat ? limit_to(stat->total_seconds, UINT32_MAX) : 0; return true;
        case RANDOM_FROM_FAVORITES: return favorites_has(menu, path);
        case RANDOM_FROM_SURPRISE: *rank = get_surprise_rank(menu, path, stat); return true;
        default: return true;
    }
}

static candidate_t *candidates = NULL;
static int count;
static int next_row;
static random_from_t from;

static int choose_candidate(int avoid) {
    int pool = count;
    if (from == RANDOM_FROM_HARDLY_PLAYED || from == RANDOM_FROM_SURPRISE) {
        qsort(candidates, count, sizeof(*candidates), compare);
        pool = (count + 3) / 4;
        while (pool < count && candidates[pool].rank == candidates[pool - 1].rank) {
            pool++;
        }
    }
    if (pool == 0) {
        return -1;
    }
    int i = random_number(pool);
    if (candidates[i].row == avoid) {
        i = (i + 1) % (pool > 1 ? pool : count);
    }
    return candidates[i].row;
}

void random_game_cancel(void) {
    free(candidates);
    candidates = NULL;
}

int random_game_choose_part(menu_t *menu, int rows, random_game_path_t *get_path, int avoid, int part) {
    if (!candidates) {
        candidates = malloc((rows + 1) * sizeof(*candidates));
        if (!candidates) {
            return -1;
        }
        from = menu->settings.browser_random_mode;
        count = 0;
        next_row = 0;
    }
    if (next_row < rows) {
        for (int end = MIN(next_row + part, rows); next_row < end; next_row++) {
            char path[512];
            uint32_t rank;
            if (get_path(menu, next_row, path, sizeof(path)) && get_rank(menu, from, path, &rank)) {
                candidates[count++] = (candidate_t) { next_row, rank };
            }
        }
        return RANDOM_GAME_BUSY;
    }
    if (count == 0 && from != RANDOM_FROM_ANY_GAME) {
        from = RANDOM_FROM_ANY_GAME;
        next_row = 0;
        return RANDOM_GAME_BUSY;
    }
    int chosen = choose_candidate(avoid);
    random_game_cancel();
    return chosen;
}

int random_game_choose(menu_t *menu, int rows, random_game_path_t *get_path, int avoid) {
    random_game_cancel();
    int chosen;
    do {
        chosen = random_game_choose_part(menu, rows, get_path, avoid, rows);
    } while (chosen == RANDOM_GAME_BUSY);
    return chosen;
}
