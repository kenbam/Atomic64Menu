/**
 * @file look_label_lines.c
 * @brief Splits a name into the lines of a small label
 * @ingroup menu
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "look_label_lines.h"
#include "utils/utils.h"

#define LINE_CHARS  (LABEL_LINE_SIZE - 2)
#define MARGIN      (3)     // A word alone in its line may be this much wider before it is broken

static int count_letters (const char *text, int length) {
    int count = 0;
    for (int i = 0; i < length; i++) {
        count += (uint8_t)text[i] > ' ' && (text[i] & 0xC0) != 0x80;
    }
    return count;
}

static bool is_vowel (char c) {
    return c && strchr("aeiouyAEIOUY", c);
}

/** Where to break a word that is wider than a line: behind a hyphen, before a capital, or between two syllables with `least` letters each. */
static int break_word (const type_t *type, int width, const char *word, int least, bool *adds_hyphen) {
    int length = strlen(word), syllable = 0, any = 0;
    char part[LABEL_LINE_SIZE];
    for (int i = MIN(length - 2, LINE_CHARS - 1); i > 1; i--) {
        if ((word[i] & 0xC0) == 0x80) {
            continue;
        }
        char before = word[i - 1];
        bool is_clean = before == '-' || (islower((uint8_t)before) && isupper((uint8_t)word[i]));
        bool is_syllable = !is_vowel(word[i]) && is_vowel(word[i + (word[i + 1] == 'h' ? 2 : 1)]) && !(word[i] == 'h' && strchr("cpst", before));
        if (!is_clean && (syllable || (any && !is_syllable) || i < least || (int)strcspn(word + i, "-") < least)) {
            continue;
        }
        snprintf(part, sizeof(part), "%.*s%s", i, word, is_clean ? "" : "-");
        if (look_text_width(type, part) > width + MARGIN) {
            continue;
        }
        if (is_clean) {
            *adds_hyphen = false;
            return i;
        }
        any = any ? any : i;
        syllable = is_syllable ? i : 0;
    }
    *adds_hyphen = true;
    return syllable ? syllable : any;
}

/** The number at the end of the title, before a dash or at the end of the name, or "". */
static void get_number (const char *text, const char *rest, char *number, size_t size) {
    const char *end = strstr(rest, " - ");
    end = end ? end : text + strlen(text);
    int digits = 0;
    while (end - digits > text && digits < (int)size - 1 && end[-digits - 1] != ' ') {
        digits++;
    }
    snprintf(number, size, "%.*s", digits, end - digits);
    if (strspn(number, "0123456789") + strspn(number, "IVX") != strlen(number)) {
        number[0] = '\0';
    }
}

int look_label_lines (const type_t *type, int width, int most, const char *text, char lines[LABEL_LINES][LABEL_LINE_SIZE]) {
    memset(lines, 0, LABEL_LINES * LABEL_LINE_SIZE);
    int space = look_text_width(type, "- -") - (2 * look_text_width(type, "-"));
    int line = 0, x = 0, letters = 0;
    struct { int line, at, letters; } half = { 0 };     // Where the word began that isn't there completely yet
    bool is_half = false;
    const char *rest = text + strspn(text, " ");
    while (*rest && line < most) {
        char word[LINE_CHARS + 1];
        int length = MIN(strcspn(rest, " "), sizeof(word) - 1), used = length;
        snprintf(word, sizeof(word), "%.*s", length, rest);
        int word_width = look_text_width(type, word);
        bool is_dash = strcmp(word, "-") == 0, adds_hyphen = false;
        if (x > 0 && (is_dash || x + space + word_width > width || strlen(lines[line]) + 1 + length > LINE_CHARS)) {
            line++;             // The second part of a name begins in a new line, without its dash.
            x = 0;
            rest += is_dash ? length + strspn(rest + length, " ") : 0;
            continue;
        }
        if (word_width > width + MARGIN) {
            used = break_word(type, width, word, 3, &adds_hyphen);
            used = used ? used : break_word(type, width, word, 2, &adds_hyphen);
            if (used == 0) {
                used = length;          // look_text() cuts it
                adds_hyphen = false;
            }
        }
        size_t at = strlen(lines[line]);
        if (!is_half) {
            half.line = line;
            half.at = at;
            half.letters = letters;
        }
        is_half = adds_hyphen;
        snprintf(lines[line] + at, LABEL_LINE_SIZE - at, "%s%.*s%s", x > 0 ? " " : "", used, word, adds_hyphen ? "-" : "");
        x += (x > 0 ? space : 0) + (used < length ? width : word_width);
        letters += count_letters(word, used);
        rest += used + strspn(rest + used, " ");
    }
    if (*rest && letters < 4) {
        return 0;       // "The" says nothing.
    }
    if (*rest && is_half && half.letters >= 4) {
        lines[half.line][half.at] = '\0';
        for (int i = half.line + 1; i < LABEL_LINES; i++) {
            lines[i][0] = '\0';
        }
    }
    int count = 0;
    while (count < most && lines[count][0]) {
        count++;
    }
    // Without its number it would be the name of the first game.
    char number[8] = "";
    if (*rest && count > 0) {
        get_number(text, rest, number, sizeof(number));
    }
    if (number[0]) {
        char *last = lines[count - 1], *end = last + strlen(last);
        while (end > last && look_text_width(type, last) + look_text_width(type, number) + space > width) {
            while (end > last && *--end != ' ');
            *end = '\0';
        }
        snprintf(end, LABEL_LINE_SIZE - (end - last), "%s%s", end > last ? " " : "", number);
    }
    return count;
}
