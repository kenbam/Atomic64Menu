#ifndef DATE_TEXT_H__
#define DATE_TEXT_H__

/**
 * @file date_text.h
 * @brief Write a date in a given form
 * @ingroup utils
 */

#include <stddef.h>
#include <time.h>

/**
 * @brief The part of strftime that the menu uses: %Y, %m, %d, %H, %M, %b and %B. The one in the C library takes 8 KB.
 *
 * @return The length, or 0 and an empty text if it doesn't fit.
 */
size_t date_text (char *out, size_t size, const char *format, const struct tm *when);

#endif
