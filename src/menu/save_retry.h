/**
 * @file save_retry.h
 * @brief When to try again after a file could not be saved
 * @ingroup menu
 */

#ifndef SAVE_RETRY_H__
#define SAVE_RETRY_H__

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int failures;           /**< In a row */
    uint64_t failed_at_us;
    bool pending;           /**< There will be another try */
    bool told;              /**< The player knows, until a save works again */
    bool tell;
} save_retry_t;

/** @brief Note how a save went. */
void save_retry_note (save_retry_t *retry, bool saved);

/** @brief Whether it is time to save again. */
bool save_retry_is_due (const save_retry_t *retry);

/** @brief Tell the player already now. */
void save_retry_tell (save_retry_t *retry);

/** @brief Whether to tell the player that it failed for good. True once until a save works again. */
bool save_retry_take_failure (save_retry_t *retry);

#endif /* SAVE_RETRY_H__ */
