/**
 * @file text_scan.c
 * @brief Read numbers and words out of a line of text
 * @ingroup utils
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "text_scan.h"
#include "utils.h"

/** `set` is what stands between the brackets. */
static bool is_in_set (const char *set, size_t length, char c) {
    bool is_other = *set == '^';
    for (size_t i = is_other; i < length; i++) {
        bool is_range = i + 2 < length && set[i + 1] == '-';
        if (is_range ? c >= set[i] && c <= set[i + 2] : c == set[i]) {
            return !is_other;
        }
        i += is_range ? 2 : 0;
    }
    return is_other;
}

/** Returns the end of the number, or `text` if there is none. */
static const char *read_integer (const char *text, int width, char kind, int longs, void *out) {
    char part[40];
    size_t length = width ? strnlen(text, MIN(width, (int)sizeof(part) - 1)) : 0;
    const char *from = text;
    if (width) {
        memcpy(part, text, length);
        part[length] = '\0';
        from = part;
    }
    char *end;
    int base = kind == 'x' ? 16 : 10;
    long long value;
    if (longs == 2) {
        value = kind == 'd' ? strtoll(from, &end, base) : (long long)strtoull(from, &end, base);
    } else {
        value = kind == 'd' ? strtol(from, &end, base) : (long long)strtoul(from, &end, base);
    }
    if (end != from && out) {
        if (longs == 2) *(long long *)out = value;
        else if (longs == 1) *(long *)out = value;
        else *(int *)out = value;
    }
    return text + (end - from);
}

int text_scan (const char *text, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const char *start = text;
    int stored = 0;
    for (; *format; format++) {
        if (isspace((unsigned char)*format)) {
            while (isspace((unsigned char)*text)) text++;
            continue;
        }
        if (*format != '%') {
            if (*text != *format) break;
            text++;
            continue;
        }
        format++;
        bool is_skipped = *format == '*';
        format += is_skipped;
        int width = 0, longs = 0;
        while (isdigit((unsigned char)*format)) width = (width * 10) + (*format++ - '0');
        while (*format == 'l') {
            longs++;
            format++;
        }
        if (*format == 'n') {
            *va_arg(args, int *) = text - start;
            continue;
        }
        const char *set = NULL;
        size_t set_length = 0;
        if (*format == '[') {
            set = format + 1;
            set_length = strcspn(set, "]");
            format = set + set_length;
        } else {
            while (isspace((unsigned char)*text)) text++;
        }
        if (*format == '%') {
            if (*text != '%') break;
            text++;
            continue;
        }

        void *out = is_skipped ? NULL : va_arg(args, void *);
        const char *end = text;
        if (set || *format == 's') {
            while (*end && (!width || end - text < width) && (set ? is_in_set(set, set_length, *end) : !isspace((unsigned char)*end))) end++;
            if (end != text && out) {
                memcpy(out, text, end - text);
                ((char *)out)[end - text] = '\0';
            }
        } else {
            end = read_integer(text, width, *format, longs, out);
        }
        if (end == text) break;
        text = end;
        stored += !is_skipped;
    }
    va_end(args);
    return stored;
}
