/**
 * @file random_game.c
 * @brief Choose a random game, as set with "L picks from"
 * @ingroup menu
 */

#include <libdragon.h>
#include <stdlib.h>

#include "favorites.h"
#include "playtime.h"
#include "random_game.h"

#define DAY     (24 * 60 * 60)

typedef struct {
    int row;
    uint32_t rank;      // The lowest ones are chosen from
} candidate_t;

uint32_t random_number(uint32_t limit) {
    static uint32_t state = 0x9E3779B9u;
    state = ((state ^ (uint32_t)get_ticks()) * 1664525u) + 1013904223u;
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
    const playtime_entry_t *stat = from == RANDOM_FROM_ANY_GAME ? NULL : playtime_get_if_cached(&menu->playtime, path);
    *rank = 0;
    switch (from) {
        case RANDOM_FROM_NEVER_PLAYED: return !stat || stat->play_count == 0;
        case RANDOM_FROM_HARDLY_PLAYED: *rank = stat ? limit_to(stat->total_seconds, UINT32_MAX) : 0; return true;
        case RANDOM_FROM_FAVORITES: return favorites_has(menu, path);
        case RANDOM_FROM_SURPRISE: *rank = get_surprise_rank(menu, path, stat); return true;
        default: return true;
    }
}

int random_game_choose(menu_t *menu, int rows, random_game_path_t *get_path, int avoid) {
    candidate_t *candidates = malloc((rows + 1) * sizeof(*candidates));
    if (!candidates) {
        return -1;
    }
    random_from_t from = menu->settings.browser_random_mode;
    int count = 0;
    for (;;) {
        for (int row = 0; row < rows; row++) {
            char path[512];
            uint32_t rank;
            if (get_path(menu, row, path, sizeof(path)) && get_rank(menu, from, path, &rank)) {
                candidates[count++] = (candidate_t) { row, rank };
            }
        }
        if (count > 0 || from == RANDOM_FROM_ANY_GAME) {
            break;
        }
        from = RANDOM_FROM_ANY_GAME;
    }

    int pool = count;
    if (from == RANDOM_FROM_HARDLY_PLAYED || from == RANDOM_FROM_SURPRISE) {
        qsort(candidates, count, sizeof(*candidates), compare);
        pool = (count + 3) / 4;
        while (pool < count && candidates[pool].rank == candidates[pool - 1].rank) {
            pool++;
        }
    }
    int chosen = -1;
    if (pool > 0) {
        int i = random_number(pool);
        if (candidates[i].row == avoid) {
            i = (i + 1) % (pool > 1 ? pool : count);
        }
        chosen = candidates[i].row;
    }
    free(candidates);
    return chosen;
}
