/**
 * @file save_retry.c
 * @brief When to try again after a file could not be saved
 * @ingroup menu
 */

#include <libdragon.h>

#include "save_retry.h"

#define ATTEMPTS        (3)
#define RETRY_DELAY_US  (3000000)

void save_retry_note (save_retry_t *retry, bool saved) {
    if (saved) {
        *retry = (save_retry_t) { 0 };
        return;
    }
    retry->failed_at_us = get_ticks_us();
    retry->pending = ++retry->failures < ATTEMPTS;
    if (!retry->pending) {
        retry->failures = 0;    // The next change gets as many tries
        retry->tell |= !retry->told;
        retry->told = true;
    }
}

bool save_retry_is_due (const save_retry_t *retry) {
    return retry->pending && get_ticks_us() - retry->failed_at_us > RETRY_DELAY_US;
}

void save_retry_tell (save_retry_t *retry) {
    retry->tell = retry->told = true;
}

bool save_retry_take_failure (save_retry_t *retry) {
    bool tell = retry->tell;
    retry->tell = false;
    return tell;
}
