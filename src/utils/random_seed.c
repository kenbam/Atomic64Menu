#include <time.h>

#include <libdragon.h>

#include "random_seed.h"

static uint32_t get_new (void) {
    return (uint32_t)get_ticks() ^ (uint32_t)time(NULL);
}

#ifdef FEATURE_PERF_TRACE
uint32_t random_seed_get_first (void) {
#ifdef TEST_SEED
    return TEST_SEED;
#else
    static uint32_t first = 0;
    while (first == 0) {
        first = get_new();
    }
    return first;
#endif
}

uint32_t random_seed (void) {
    static uint32_t count = 0;
    return (random_seed_get_first() ^ (++count * 2654435761u)) * 1664525u;
}
#else
uint32_t random_seed (void) {
    return get_new();
}
#endif
