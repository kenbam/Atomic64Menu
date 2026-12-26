/**
 * @file load_failure.h
 * @brief What to do when a game or disk could not be loaded: try again or go back
 * @ingroup views
 */

#ifndef LOAD_FAILURE_H__
#define LOAD_FAILURE_H__

#include "../cart_load.h"

typedef enum {
    LOAD_FAILURE_WAITING,
    LOAD_FAILURE_RETRY,
    LOAD_FAILURE_BACK,
} load_failure_answer_t;

/**
 * @brief Show the message over the page that loads.
 *
 * A bad contact is more likely than a damaged file, so the advice to copy it again only comes from the second time on.
 */
void load_failure_show (const char *message, bool can_retry);

/** @brief The same for an error of cart_load, which knows if another try can help. */
void load_failure_show_cart_error (cart_load_err_t err);

bool load_failure_is_shown (void);

/** @brief The message is gone after any other answer than LOAD_FAILURE_WAITING. */
load_failure_answer_t load_failure_process (menu_t *menu);

void load_failure_draw (void);

/** @brief Call it when a page opens. */
void load_failure_reset (void);

#endif
