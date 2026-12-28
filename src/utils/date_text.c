/**
 * @file date_text.c
 * @brief Write a date in a given form
 * @ingroup utils
 */

#include <stdio.h>

#include "date_text.h"

static const char *const MONTHS[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December",
};

/** localtime and mktime call this to read a time zone, which the menu never sets. Without it they don't link sscanf. */
void _tzset_unlocked_r (void *reent) {
}

size_t date_text (char *out, size_t size, const char *format, const struct tm *when) {
    size_t length = 0;
    for (; *format; format++) {
        char part[16] = { *format };
        if (*format == '%') {
            const char *month = when->tm_mon >= 0 && when->tm_mon < 12 ? MONTHS[when->tm_mon] : "?";
            switch (*++format) {
                case 'Y': snprintf(part, sizeof(part), "%d", when->tm_year + 1900); break;
                case 'm': snprintf(part, sizeof(part), "%02d", when->tm_mon + 1); break;
                case 'd': snprintf(part, sizeof(part), "%02d", when->tm_mday); break;
                case 'H': snprintf(part, sizeof(part), "%02d", when->tm_hour); break;
                case 'M': snprintf(part, sizeof(part), "%02d", when->tm_min); break;
                case 'b': snprintf(part, sizeof(part), "%.3s", month); break;
                case 'B': snprintf(part, sizeof(part), "%s", month); break;
            }
        }
        size_t added = snprintf(out + length, size - length, "%s", part);
        if (added >= size - length) {
            out[0] = '\0';
            return 0;
        }
        length += added;
    }
    return length;
}
