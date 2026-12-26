/**
 * @file facts.c
 * @brief Short facts about a game, one at a time
 * @ingroup menu
 */

#include <ctype.h>
#include <string.h>

#include "facts.h"
#include "name_match.h"

#define SECONDS_PER_WORD    (0.35f)
#define SECONDS_TO_NOTICE   (0.6f)
#define FACTS_MAX           (16)
#define WORD_LENGTH         (24)
#define PAIR_LENGTH_MIN     (6)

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

/** The words of a text, one at a time. */
typedef struct {
    const char *rest;
    char word[WORD_LENGTH];         // In lower case, without accents
    char pair[2 * WORD_LENGTH];     // With the word before it, as one
} words_t;

static bool next_word (words_t *words) {
    char last[WORD_LENGTH];
    strcpy(last, words->word);
    size_t length = 0;
    while (*words->rest) {
        char c = name_next_char(&words->rest);
        if (c && length < WORD_LENGTH - 1) {
            words->word[length++] = c;
        } else if (!c && length > 0) {
            break;
        }
    }
    words->word[length] = '\0';
    strcpy(words->pair, last);
    strcat(words->pair, words->word);
    return length > 0;
}

/** A word that says nothing about the game. "Yoshi's" has an "s" of its own. */
static bool is_common (const char *word) {
    static const char *const common[] = {
        "the", "of", "and", "in", "to", "for", "is", "not", "on", "at", "with", "from", "new", "all", "64", "super", "world",
    };
    for (size_t i = 0; i < sizeof(common) / sizeof(common[0]); i++) {
        if (strcmp(word, common[i]) == 0) {
            return true;
        }
    }
    return strlen(word) == 1;
}

/** One may have an "s" at the end. */
static bool is_same_word (const char *a, const char *b) {
    size_t length = strlen(a), other = strlen(b);
    length -= length > 1 && a[length - 1] == 's';
    other -= other > 1 && b[other - 1] == 's';
    return length == other && strncmp(a, b, length) == 0;
}

/** "Golden Eye" is "GoldenEye". Short ones can be the same by chance. */
static bool is_same_pair (const char *pair, const char *word) {
    return strlen(word) >= PAIR_LENGTH_MIN && is_same_word(pair, word);
}

static bool names_game (const char *fact, const char *title) {
    for (words_t name = { .rest = title }; next_word(&name);) {
        bool common = is_common(name.word);
        for (words_t words = { .rest = fact }; next_word(&words);) {
            if ((!common && is_same_word(name.word, words.word))
                || is_same_pair(name.pair, words.word) || is_same_pair(words.pair, name.word)) {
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

/** Returns how many lines it takes, and breaks them if wanted. */
static int wrap (char *fact, int longest, bool breaks) {
    int lines = 1, length = 0;
    char *space = NULL;
    for (char *c = fact; *c; c++) {
        length += (*c & 0xC0) != 0x80;      // Not for the rest of a character in UTF-8
        if (*c == ' ') {
            // Its own width doesn't matter at the end of a line.
            bool fits = length - 1 <= longest;
            space = fits || !space ? c : space;
            if (fits) {
                continue;
            }
        } else if (length <= longest) {
            continue;
        }
        if (!space) {
            continue;       // A word that is too long
        }
        if (breaks) {
            *space = '\n';
        }
        lines++;
        c = space;
        space = NULL;
        length = 0;
    }
    return lines;
}

void facts_break_lines (char *fact, int longest) {
    int lines = wrap(fact, longest, false);
    int width = strlen(fact) / lines / 2;
    while (width < longest && wrap(fact, width, false) > lines) {
        width++;
    }
    wrap(fact, width, true);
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
