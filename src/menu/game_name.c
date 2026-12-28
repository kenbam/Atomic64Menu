/**
 * @file game_name.c
 * @brief What to call a game on the screen
 * @ingroup menu
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "game_name.h"

/** Length without the extension. A version like "v0.15" stays. */
static size_t stem_length (const char *file_name) {
    const char *dot = strrchr(file_name, '.');
    return dot && dot != file_name ? (size_t)(dot - file_name) : strlen(file_name);
}

/** UTF-8 that was cut somewhere */
static void drop_half_character (char *text) {
    size_t length = strlen(text), start = length;
    while (start > 0 && ((uint8_t)text[start - 1] & 0xC0) == 0x80) {
        start--;
    }
    if (start > 0 && (uint8_t)text[start - 1] >= 0xC0) {
        uint8_t first = text[start - 1];
        size_t needed = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
        if (length - (start - 1) < needed) {
            text[start - 1] = '\0';
        }
    }
}

/** "Name, The - More" to "The Name - More". */
static void move_article (char *name, size_t size) {
    static const char *articles[] = { "The", "A", "An" };
    char *comma = strstr(name, ", ");
    for (size_t i = 0; comma && i < sizeof(articles) / sizeof(articles[0]); i++) {
        size_t length = strlen(articles[i]);
        const char *after = comma + 2 + length;
        if (strncmp(comma + 2, articles[i], length) != 0 || (*after != '\0' && strncmp(after, " - ", 3) != 0)) {
            continue;
        }
        char moved[GAME_NAME_LENGTH];
        snprintf(moved, sizeof(moved), "%s %.*s%s", articles[i], (int)(comma - name), name, after);
        snprintf(name, size, "%s", moved);
        drop_half_character(name);
        return;
    }
}

void game_name_from_file (const char *file_name, char *out, size_t size) {
    size_t length = stem_length(file_name);
    size_t used = 0;
    int depth = 0;
    for (size_t i = 0; i < length && used + 1 < size; i++) {
        char c = file_name[i] == '_' ? ' ' : file_name[i];
        if (c == '(' || c == '[') {
            depth++;
        } else if ((c == ')' || c == ']') && depth > 0) {
            depth--;
        } else if (depth == 0 && !(c == ' ' && (used == 0 || out[used - 1] == ' '))) {
            out[used++] = c;
        }
    }
    out[used] = '\0';
    drop_half_character(out);
    used = strlen(out);
    while (used > 0 && out[used - 1] == ' ') {
        used--;
    }
    out[used] = '\0';
    if (used == 0) {
        snprintf(out, size, "%.*s", (int)length, file_name);
        drop_half_character(out);
        return;
    }
    move_article(out, size);
}

/** Like "En,Fr,De". */
static bool is_languages (const char *tag, size_t length) {
    if (length % 3 != 2) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        char c = tag[i];
        if (i % 3 == 0 ? !isupper((unsigned char)c) : i % 3 == 1 ? !islower((unsigned char)c) : c != ',') {
            return false;
        }
    }
    return true;
}

static bool tag_is (const char *tag, size_t length, const char *text) {
    return length == strlen(text) && strncmp(tag, text, length) == 0;
}

static bool tag_starts (const char *tag, size_t length, const char *text) {
    return length >= strlen(text) && strncmp(tag, text, strlen(text)) == 0;
}

static bool is_translation (const char *tag, size_t length) {
    return tag_starts(tag, length, "T-En") || tag_starts(tag, length, "T+Eng");
}

/** Text to show for a tag, "" for none. */
static void describe_tag (const char *tag, size_t length, bool square, char *out, size_t size) {
    out[0] = '\0';
    if (is_translation(tag, length)) {
        // The version of the translation is at the end: "T-En by Somebody v1.2".
        size_t start = length;
        while (start > 0 && tag[start - 1] != ' ') {
            start--;
        }
        bool version = start > 0 && start + 1 < length && tag[start] == 'v' && isdigit((unsigned char)tag[start + 1]);
        snprintf(out, size, version ? "English %.*s" : "English", (int)(length - start), &tag[start]);
    } else if (square) {
        // Single letters mark what was done to the dump. Only a bad one matters.
        if (tag_is(tag, length, "b")) {
            snprintf(out, size, "bad dump");
        } else if (length > 1 && !tag_starts(tag, length, "Hack by")) {
            snprintf(out, size, "%.*s", (int)length, tag);
        }
    } else if (tag_is(tag, length, "E")) {
        snprintf(out, size, "Europe");
    } else if (tag_is(tag, length, "J")) {
        snprintf(out, size, "Japan");
    } else if (length > 1 && !is_languages(tag, length) && !tag_is(tag, length, "World") && !tag_is(tag, length, "JU")
        && !tag_is(tag, length, "USA") && !tag_starts(tag, length, "USA,") && !tag_is(tag, length, "Japan, USA")) {
        snprintf(out, size, "%.*s", (int)length, tag);
    }
}

void game_name_get_version (const char *file_name, char *out, size_t size) {
    size_t length = stem_length(file_name);
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < length; i++) {
        if (file_name[i] != '(' && file_name[i] != '[') {
            continue;
        }
        bool square = file_name[i] == '[';
        const char *tag = &file_name[i + 1];
        const char *end = memchr(tag, square ? ']' : ')', length - i - 1);
        if (!end) {
            return;
        }
        char text[GAME_VERSION_LENGTH];
        describe_tag(tag, end - tag, square, text, sizeof(text));
        if (is_translation(tag, end - tag) && strncmp(out, "Japan", 5) == 0) {
            // Where it comes from says nothing about the language anymore.
            size_t region = out[5] == ',' ? 7 : 5;
            used -= region;
            memmove(out, &out[region], used + 1);
        }
        if (text[0]) {
            used += snprintf(&out[used], size - used, "%s%s", used ? ", " : "", text);
            if (used >= size) {
                return;
            }
        }
        i = end - file_name;
    }
}
