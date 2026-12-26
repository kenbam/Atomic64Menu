/**
 * @file name_match.c
 * @brief Compare names with what somebody types to find them
 * @ingroup menu
 */

#include <ctype.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

#include "name_match.h"

/** Get one character, in lower case and without its accent. 0 if it is neither a letter nor a digit. */
static char next_char (const char **text) {
    // U+00C0 to U+00FF, two bytes in UTF-8
    static const char bases[] = "aaaaaaaceeeeiiiidnooooo\0ouuuuy\0saaaaaaaceeeeiiiidnooooo\0ouuuuy\0y";
    unsigned char c = *(*text)++;
    if (c == 0xC3 && ((unsigned char)**text & 0xC0) == 0x80) {
        return bases[(unsigned char)*(*text)++ & 0x3F];
    }
    return c < 0x80 && isalnum(c) ? tolower(c) : 0;
}

static int starts_with (const char *text, const char *query) {
    while (*query) {
        if (!*text) {
            return 0;
        }
        char c = next_char(&text);
        if (c == 0) {
            continue;
        }
        if (c != tolower((unsigned char)*query)) {
            return 0;
        }
        query++;
    }
    return 1;
}

const char *name_skip_article (const char *name) {
    static const char *articles[] = { "The ", "A ", "An " };
    for (size_t i = 0; i < sizeof(articles) / sizeof(articles[0]); i++) {
        if (strncasecmp(name, articles[i], strlen(articles[i])) == 0) {
            return name + strlen(articles[i]);
        }
    }
    return name;
}

name_match_t name_match (const char *name, const char *query) {
    if (starts_with(name, query) || starts_with(name_skip_article(name), query)) {
        return NAME_MATCH_START;
    }
    name_match_t found = NAME_NO_MATCH;
    char previous = 0;
    while (*name) {
        const char *start = name;
        char c = next_char(&name);
        if (c != 0 && c == tolower((unsigned char)*query) && starts_with(start, query)) {
            if (previous == 0) {
                return NAME_MATCH_WORD;
            }
            found = NAME_MATCH_INSIDE;
        }
        // An apostrophe is part of the word.
        previous = c == 0 && *start == '\'' ? previous : c;
    }
    return found;
}
