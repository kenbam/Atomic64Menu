/**
 * @file playtime_months.h
 * @brief Seconds and starts of each game in each month
 * @ingroup menu
 *
 * A line of the file: "2026-12 3 5400 NSME-0-0123456789ABCDEF", the month, starts, seconds and the game.
 */

#ifndef PLAYTIME_MONTHS_H__
#define PLAYTIME_MONTHS_H__

#include <stdbool.h>
#include <stdint.h>

#include "playtime.h"

/** @brief Whether a clock can be right with this time. Without one, the menu starts in 1996. */
bool playtime_months_is_date (int64_t time);

typedef enum {
    MONTHS_DONE,
    MONTHS_GO_ON,       /**< Call it again in the next frame */
    MONTHS_FAILED,      /**< It has to be tried again. Nothing is lost. */
} months_step_t;

/**
 * @brief Add the sessions of the list that are over, a few milliseconds per call, and mark them as counted at the end.
 *
 * The list has to be saved before. The file names all of its sessions that playtime.ini may still list, so they are not
 * added again after a start. A new file starts with the recent sessions of every game.
 *
 * @param now Recent sessions that ended later are from a clock that was wrong, and don't count.
 * @param recent_max Recent sessions that are longer count as a start only.
 */
months_step_t playtime_months_step (const char *path, playtime_db_t *db, int64_t now, uint64_t recent_max);

/** @brief Drop what is written so far, before the list changes. Returns true if there was something. */
bool playtime_months_stop (void);

#endif /* PLAYTIME_MONTHS_H__ */
