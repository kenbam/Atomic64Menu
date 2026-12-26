/**
 * @file name_match.c
 * @brief Compare names with what somebody types to find them
 * @ingroup menu
 */

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

#include "name_match.h"

/** Get one character, in lower case and without its accent. 0 if it is neither a letter nor a digit. */
static inline char next_char (const char **text) {
    // U+00C0 to U+00FF, two bytes in UTF-8
    static const char bases[] = "aaaaaaaceeeeiiiidnooooo\0ouuuuy\0saaaaaaaceeeeiiiidnooooo\0ouuuuy\0y";
    unsigned char c = *(*text)++;
    if (c == 0xC3 && ((unsigned char)**text & 0xC0) == 0x80) {
        return bases[(unsigned char)*(*text)++ & 0x3F];
    }
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        return c;
    }
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : 0;
}

/** Returns what follows the query in the text, NULL if the text does not start with it. */
static const char *skip_query (const char *text, const char *query) {
    while (*query) {
        if (!*text) {
            return NULL;
        }
        char c = next_char(&text);
        if (c == 0) {
            continue;
        }
        if (c != tolower((unsigned char)*query)) {
            return NULL;
        }
        query++;
    }
    return text;
}

char name_next_char (const char **text) {
    return next_char(text);
}

uint64_t name_match_key (char c) {
    return c >= '0' && c <= '9' ? 1ull << (26 + c - '0') : 1ull << (tolower((unsigned char)c) - 'a');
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

static bool is_capital (char c) {
    return c >= 'A' && c <= 'Z';
}

name_match_t name_match (const char *name, const char *query, uint64_t *next) {
    const char *first_word = name_skip_article(name);
    name_match_t found = *query ? NAME_NO_MATCH : NAME_MATCH_START;
    char previous = 0;
    for (const char *end = name; *end;) {
        const char *start = end;
        char c = next_char(&end);
        // "GoldenEye" and "Mario64" are two words. An apostrophe is part of the word.
        bool new_word = previous == 0 || (previous >= 'a' && (is_capital(*start) || (c >= '0' && c <= '9')));
        if (c == 0) {
            previous = *start == '\'' ? previous : 0;
            continue;
        }
        previous = is_capital(*start) ? *start : c;
        const char *rest = new_word ? skip_query(start, query) : NULL;
        if (!rest) {
            continue;
        }
        found = found == NAME_MATCH_START || start <= first_word ? NAME_MATCH_START : NAME_MATCH_WORD;
        char following = 0;
        while (*rest && following == 0) {
            following = next_char(&rest);
        }
        if (following && next) {
            *next |= name_match_key(following);
        }
    }
    return found;
}

/** Get the next letter or digit, and whether anything else comes before it. 0 at the end. */
static char next_letter (const char **text, bool *gap) {
    *gap = false;
    while (**text) {
        char c = next_char(text);
        if (c) {
            return c;
        }
        *gap = true;
    }
    return 0;
}

bool name_is_same (const char *name, const char *other) {
    for (;;) {
        bool gap, other_gap;
        char c = next_letter(&name, &gap);
        if (c != next_letter(&other, &other_gap)) {
            return false;
        }
        if (c == 0) {
            return true;
        }
        if (gap != other_gap) {
            return false;
        }
    }
}
