/**
 * @file time_text.h
 * @brief How dates and times look on the screen
 * @ingroup menu
 */

#ifndef TIME_TEXT_H__
#define TIME_TEXT_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/** @brief "Dec 5, 2026, 4:03 AM", or "Dec 5, 4:03 AM" without the year. "No date" if `when` is NULL. */
void time_text_date (const struct tm *when, bool with_year, char *out, size_t size);

/** @brief "1 h 40 min", "25 min" or "40 sec". */
void time_text_duration (uint64_t seconds, char *out, size_t size);

/** @brief "Today", "Yesterday", "3 days ago", "2 weeks ago". Empty if `date` is 0. */
void time_text_days_ago (int64_t date, int64_t now, char *out, size_t size);

/** @brief "Played today", "Played 3 days ago", "Played Dec 5", or "Not played yet". */
void time_text_last_played (int64_t date, int64_t now, char *out, size_t size);

#endif
