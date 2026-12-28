#ifndef TEXT_SCAN_H__
#define TEXT_SCAN_H__

/**
 * @file text_scan.h
 * @brief Read numbers and words out of a line of text
 * @ingroup utils
 */

/**
 * @brief The part of sscanf that the menu uses. The one in the C library takes 12 KB.
 *
 * It knows %d, %u, %x, %s, %n, %[A-Z], %[^...] and %%, with *, a width, l and ll.
 *
 * @return How many values were stored, 0 and not EOF for an empty text.
 */
__attribute__((format(scanf, 2, 3))) int text_scan (const char *text, const char *format, ...);

#endif
