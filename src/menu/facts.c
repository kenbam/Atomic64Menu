/**
 * @file facts.c
 * @brief Short facts about a game, one at a time
 * @ingroup menu
 */

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include "facts.h"

#define SECONDS_PER_WORD    (0.35f)
#define SECONDS_TO_NOTICE   (0.6f)
#define FACTS_MAX           (16)
#define WORD_LENGTH         (24)

float facts_get_seconds (const char *text) {
    int words = 0;
    for (const char *c = text; *c; c++) {
        words += !isspace((unsigned char)*c) && (c == text || isspace((unsigned char)c[-1]));
    }
    return SECONDS_TO_NOTICE + (words * SECONDS_PER_WORD);
}

/** A damaged file can have anything in it. */
static bool is_text (const char *line, size_t length) {
    for (size_t i = 0; i < length;) {
        unsigned char c = line[i++];
        int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : -1;
        if ((c < ' ' && c != '\t') || c == 0x7F || more < 0) {
            return false;
        }
        for (; more > 0; more--) {
            if (i >= length || (line[i++] & 0xC0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

/** Copy the next letters and digits. Returns where they end, or NULL without any. */
static const char *next_word (const char *text, char *word) {
    while (*text && !isalnum((unsigned char)*text)) {
        text++;
    }
    size_t length = 0;
    for (; isalnum((unsigned char)*text); text++) {
        if (length < WORD_LENGTH - 1) {
            word[length++] = *text;
        }
    }
    word[length] = '\0';
    return length > 0 ? text : NULL;
}

static bool is_common (const char *word) {
    static const char *const common[] = { "the", "of", "and", "a", "in", "to", "for", "64", "super", "world" };
    for (size_t i = 0; i < sizeof(common) / sizeof(common[0]); i++) {
        if (strcasecmp(word, common[i]) == 0) {
            return true;
        }
    }
    return false;
}

/** One may have an "s" at the end. */
static bool is_same_word (const char *a, const char *b) {
    size_t length = strlen(a), other = strlen(b);
    length -= length > 1 && tolower((unsigned char)a[length - 1]) == 's';
    other -= other > 1 && tolower((unsigned char)b[other - 1]) == 's';
    return length == other && strncasecmp(a, b, length) == 0;
}

static bool names_game (const char *fact, const char *title) {
    char word[WORD_LENGTH], other[WORD_LENGTH];
    for (const char *t = title; (t = next_word(t, word)) != NULL;) {
        for (const char *f = is_common(word) ? "" : fact; (f = next_word(f, other)) != NULL;) {
            if (is_same_word(word, other)) {
                return true;
            }
        }
    }
    return false;
}

/** Copy a line without its mark. Returns false if it isn't one to show. */
static bool read_line (const char *line, const char *end, const char *title, char *fact) {
    while (line < end && (isspace((unsigned char)*line) || *line == '-' || *line == '*')) {
        line++;
    }
    char mark = line < end && (*line == FACT_SPOILER || *line == FACT_CLUE) ? *line++ : '\0';
    while (line < end && isspace((unsigned char)*line)) {
        line++;
    }
    while (end > line && isspace((unsigned char)end[-1])) {
        end--;
    }
    size_t length = end - line;
    if (length == 0 || length >= FACT_LENGTH || mark == FACT_SPOILER || (title && mark != FACT_CLUE) || !is_text(line, length)) {
        return false;
    }
    memcpy(fact, line, length);
    fact[length] = '\0';
    return !(title && names_game(fact, title));
}

void facts_hide_marks (char *text) {
    for (char *line = text; line; line = strchr(line, '\n')) {
        line += *line == '\n';
        if ((line[0] == FACT_SPOILER || line[0] == FACT_CLUE) && line[1] == ' ') {
            line[0] = '-';
        }
    }
}

bool facts_pick (const char *text, unsigned int turn, float seconds, size_t length, const char *title, char *fact) {
    struct { const char *start, *end; } fitting[FACTS_MAX];
    int count = 0;
    bool is_cut = strlen(text) >= FACTS_TEXT_LENGTH - 1;
    while (*text && count < FACTS_MAX) {
        const char *end = text + strcspn(text, "\r\n");
        const char *next = end + strspn(end, "\r\n");
        if (!(is_cut && !*next) && read_line(text, end, title, fact) && strlen(fact) <= length && facts_get_seconds(fact) <= seconds) {
            fitting[count].start = text;
            fitting[count++].end = end;
        }
        text = next;
    }
    fact[0] = '\0';
    return count > 0 && read_line(fitting[turn % count].start, fitting[turn % count].end, title, fact);
}
