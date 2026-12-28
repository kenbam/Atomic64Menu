/**
 * @file random_seed.h
 * @brief Where all random numbers of the menu begin
 * @ingroup utils
 */

#ifndef RANDOM_SEED_H__
#define RANDOM_SEED_H__

#include <stdint.h>

/**
 * @brief A seed for random numbers, another one each time.
 *
 * In a test build, all of them come from the first one, which is the `seed` in the HEAP lines of the log.
 * FLAGS="-DFEATURE_PERF_TRACE -DTEST_SEED=N" makes the same choices as a run with that number.
 */
uint32_t random_seed (void);

/** @brief The first one of this start, only for test builds. */
uint32_t random_seed_get_first (void);

#endif /* RANDOM_SEED_H__ */
