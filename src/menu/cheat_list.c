/**
 * @file cheat_list.c
 * @brief The cheats of a game, and which of them are on
 * @ingroup menu
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <mini.c/src/mini.h>

#include "boot/cheats.h"
#include "cheat_list.h"
#include "utils/fs.h"
#include "utils/ini_file.h"
#include "utils/safe_file.h"

#define MAX_FILE_SIZE   (1024 * 1024)
#define GROUP           "cheats"
#define KEY_LENGTH      (sizeof("codes_") + 8)
#define HASH_START      (2166136261u)

/** Reads exactly `digits` hex digits. Codes with placeholders such as "XX" are not usable. */
static bool parse_hex (const char **p, int digits, uint32_t *out) {
    uint32_t value = 0;
    for (int i = 0; i < digits; i++) {
        char c = *(*p)++;
        if (!isxdigit((unsigned char)c)) {
            return false;
        }
        value = (value << 4) | (uint32_t)(isdigit((unsigned char)c) ? c - '0' : (c | 0x20) - 'a' + 10);
    }
    *out = value;
    return !isxdigit((unsigned char)**p);
}

static char *skip_spaces (char *p) {
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

/** The length of a word made of hex digits and placeholders such as "XX" and "??", or 0 for another word. */
static int code_word_length (const char *p) {
    int length = strcspn(p, " \t\r");
    return (int)strspn(p, "0123456789ABCDEFabcdef?xX*") == length ? length : 0;
}

static bool has_any (const char *text, int length, const char *characters) {
    return (int)strcspn(text, characters) < length;
}

typedef enum {
    LINE_TEXT,
    LINE_CODE,
    LINE_BROKEN_CODE,   /**< Meant as a code, but not usable */
} line_type_t;

/** Splits a line. `name` is empty for further codes of a cheat, `shown` is the whole code. */
static line_type_t parse_line (char *line, cheat_code_t *code, char **name, char **shown, bool *on) {
    line = skip_spaces(line);
    *code = (cheat_code_t){0};
    *on = *line != ':';
    if (*line == ':') {
        line = skip_spaces(line + 1);
    }

    line_type_t type = LINE_CODE;
    const char *p = line;
    uint32_t value;
    bool usable = parse_hex(&p, 8, &code->address);
    if (usable) {
        p = skip_spaces((char *)p);
        usable = parse_hex(&p, 4, &value);
    }
    if (usable && code->address == 0 && value == 0) {
        return LINE_TEXT;       // The end of a list for the cheat engine
    }
    if (usable) {
        code->value = value;
    } else {
        int length = code_word_length(line);
        p = skip_spaces(line + length);
        int value_length = code_word_length(p);
        // Words such as "Decade", and lines of stars
        if (length < 6 || !has_any(line, length, "0123456789ABCDEFabcdef") || !has_any(line, length, "0123456789?xX*")) {
            return LINE_TEXT;
        }
        // "8033B21D0064" has no space in it. "1000000 Points" is a name
        bool joined = length == 12;
        if (length != 8 && !joined && (value_length == 0 || value_length > 6)) {
            return LINE_TEXT;
        }
        type = LINE_BROKEN_CODE;
        p += !joined && value_length <= 6 ? value_length : 0;
    }

    // A cheat without a name shows its code.
    *name = skip_spaces((char *)p);
    *shown = line;
    char *end = *name + strlen(*name);
    while (end > *name && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    return type;
}

static bool contains (const char *text, const char *word) {
    size_t length = strlen(word);
    for (; *text; text++) {
        if (strncasecmp(text, word, length) == 0) {
            return true;
        }
    }
    return false;
}

/** Codes that only prepare a GameShark, or the game for one. The cheat engine does that itself, and one for another revision can crash the game. */
static bool is_enabler_code (const cheat_code_t *code) {
    switch (code->address >> 24) {
        case 0xCC: case 0xDE: case 0xEE: case 0xFF: return true;
        case 0xF0: case 0xF1: return code->value == 0x2400;
        default: return false;
    }
}

static bool is_enabler_name (const char *name) {
    return contains(name, "must be on") || contains(name, "enable code") || contains(name, "master code") || contains(name, "(M)")
        || (contains(name, "enabler") && !contains(name, "use "));
}

/** Some lists give every line of a cheat a name of its own. */
static bool is_repeater (const cheat_code_t *code) {
    return code->address >> 24 == 0x50;
}

/** Conditions and repeaters apply to the code after them. At the end of a cheat, that would be the first code of another cheat. */
static bool needs_next_code (const cheat_code_t *code) {
    return ((code->address >> 24) & 0xFC) == 0xD0 || is_repeater(code);
}

/** Codes for the button on a GameShark. */
static bool is_button_code (const cheat_code_t *code) {
    uint8_t type = code->address >> 24;
    return type == 0x88 || type == 0x89 || type == 0xA8 || type == 0xA9;
}

static uint32_t hash (uint32_t value, const void *data, size_t size) {
    const uint8_t *bytes = data;
    for (size_t i = 0; i < size; i++) {
        value = (value ^ bytes[i]) * 16777619u;
    }
    return value;
}

/** Cut stars at the end. They point to a note on the website that the file came from. */
static void cut_stars (char *name) {
    size_t length = strlen(name);
    while (length > 1 && (name[length - 1] == '*' || name[length - 1] == ' ')) {
        name[--length] = '\0';
    }
}

/** Returns false for a cheat that is not worth showing. */
static bool finish_cheat (cheat_t *cheat, const cheat_code_t *codes) {
    bool enabler = true;
    bool button = false;
    cheat->id = hash(HASH_START, cheat->name, strlen(cheat->name));
    cheat->codes_id = HASH_START;
    for (int i = 0; i < cheat->code_count; i++) {
        const cheat_code_t *code = &codes[cheat->first_code + i];
        cheat->id = hash(cheat->id, &code->address, sizeof(code->address));
        cheat->id = hash(cheat->id, &code->value, sizeof(code->value));
        cheat->codes_id = hash(cheat->codes_id, &code->address, sizeof(code->address));
        cheat->codes_id = hash(cheat->codes_id, &code->value, sizeof(code->value));
        enabler = enabler && is_enabler_code(code);
        button = button || is_button_code(code);
    }
    cut_stars((char *)cheat->name);     // After the ID, which finds the user's choice again
    bool complete = true;
    for (int i = 0; i < cheat->code_count; i++) {
        const cheat_code_t *code = &codes[cheat->first_code + i];
        // cheat_list_build() leaves out the enabler codes
        complete = complete && !(needs_next_code(code) && (i + 1 == cheat->code_count || is_enabler_code(code + 1)));
    }
    return !cheat->broken && !enabler && !button && complete && !is_enabler_name(cheat->name);
}

static char *read_text (const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    setbuf(f, NULL);

    char *text = NULL;
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (size > 0 && size <= MAX_FILE_SIZE && fseek(f, 0, SEEK_SET) == 0) {
        text = malloc(size + 1);
        if (text && fread(text, 1, size, f) != (size_t)size) {
            free(text);
            text = NULL;
        }
        if (text) {
            text[size] = '\0';
        }
    }
    fclose(f);
    return text;
}

cheat_list_t *cheat_list_load (const char *path) {
    cheat_list_t *list = calloc(1, sizeof(*list));
    if (!list) {
        return NULL;
    }

    safe_file_recover(path);
    list->text = read_text(path);
    int lines = 1;
    for (const char *p = list->text; p && *p; p++) {
        lines += *p == '\n';
    }
    if (list->text) {
        list->cheats = malloc(lines * sizeof(*list->cheats));
        list->codes = malloc(lines * sizeof(*list->codes));
    }
    if (!list->cheats || !list->codes) {
        cheat_list_free(list);
        return NULL;
    }

    int total = 0;
    int codes = 0;
    cheat_t *cheat = NULL;
    // Some editors put a mark at the start of the file
    char *first_line = strncmp(list->text, "\xEF\xBB\xBF", 3) == 0 ? list->text + 3 : list->text;
    for (char *line = first_line, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) {
            *next++ = '\0';
        }

        char *name, *shown;
        bool on;
        line_type_t type = parse_line(line, &list->codes[codes], &name, &shown, &on);
        if (type == LINE_TEXT) {
            // A line that is not a code ends a cheat, only a comment may stand in between.
            char *text = skip_spaces(line);
            if (*text != '#' && *text != ';' && *text != '/') {
                cheat = NULL;
            }
            continue;
        }

        // Some files repeat the name for each code.
        bool more = cheat && (*name == '\0' || strcmp(name, cheat->name) == 0 || is_repeater(&list->codes[codes - 1]));
        if (!more) {
            cheat = &list->cheats[total++];
            *cheat = (cheat_t){ .name = *name ? name : shown, .first_code = codes, .on = on, .unnamed = !*name };
        }
        // Without one of its codes a cheat does something else
        cheat->broken = cheat->broken || type == LINE_BROKEN_CODE;
        cheat->code_count++;
        codes++;
    }

    int codes_on = 0;
    for (int i = 0; i < total; i++) {
        if (finish_cheat(&list->cheats[i], list->codes)) {
            cheat = &list->cheats[list->count++];
            *cheat = list->cheats[i];
            codes_on += cheat->on ? cheat->code_count : 0;
            cheat->on = cheat->on && codes_on <= CHEAT_LIST_MAX_CODES;
        }
    }
    if (list->count == 0) {
        cheat_list_free(list);
        return NULL;
    }
    return list;
}

static void make_key (char key[KEY_LENGTH], const char *prefix, uint32_t id) {
    snprintf(key, KEY_LENGTH, "%s%08lx", prefix, (unsigned long)id);
}

static bool has_codes_alone (const cheat_list_t *list, const cheat_t *cheat) {
    for (int i = 0; i < list->count; i++) {
        if (&list->cheats[i] != cheat && list->cheats[i].codes_id == cheat->codes_id) {
            return false;
        }
    }
    return true;
}

void cheat_list_load_choice (cheat_list_t *list, const char *ini_path) {
    mini_t *ini = ini_load(ini_path);
    if (!ini) {
        return;
    }
    // Without a choice, the marks in the cheat file count.
    if (mini_get_string(ini, GROUP, "chosen", NULL)) {
        for (int i = 0; i < list->count; i++) {
            cheat_t *cheat = &list->cheats[i];
            char key[KEY_LENGTH];
            make_key(key, "", cheat->id);
            cheat->on = mini_get_bool(ini, GROUP, key, false);
            if (cheat->on) {
                // The same cheat can be in the file twice, once is enough.
                mini_delete_value(ini, GROUP, key);
            } else {
                make_key(key, "codes_", cheat->codes_id);
                cheat->on = mini_get_bool(ini, GROUP, key, false) && has_codes_alone(list, cheat);
            }
        }
    }
    mini_free(ini);
}

/** mini_delete_group() leaves a dangling pointer when it deletes the last group. */
static void clear_group (mini_t *ini, const char *name) {
    for (mini_group_t *group = ini->head; group; group = group->next) {
        if (group->id && strcmp(group->id, name) == 0) {
            while (group->head) {
                mini_delete_value(ini, name, group->head->id);
            }
        }
    }
}

bool cheat_list_save_choice (const cheat_list_t *list, const char *ini_path) {
    mini_t *ini = ini_load(ini_path);
    if (!ini && file_is_missing(ini_path)) {
        ini = mini_create(ini_path);
    }
    if (!ini) {
        return false;
    }

    int on = 0;
    clear_group(ini, GROUP);
    for (int i = 0; i < list->count; i++) {
        if (list->cheats[i].on) {
            char key[KEY_LENGTH];
            make_key(key, "", list->cheats[i].id);
            mini_set_bool(ini, GROUP, key, true);
            make_key(key, "codes_", list->cheats[i].codes_id);
            mini_set_bool(ini, GROUP, key, true);
            on++;
        }
    }
    mini_set_int(ini, GROUP, "chosen", on);
    mini_set_bool(ini, NULL, "cheats_enabled", on > 0);

    bool saved = ini_save(ini);
    mini_free(ini);
    return saved;
}

int cheat_list_codes_on (const cheat_list_t *list) {
    int codes = 0;
    for (int i = 0; i < list->count; i++) {
        codes += list->cheats[i].on ? list->cheats[i].code_count : 0;
    }
    return codes;
}

uint32_t *cheat_list_build (const cheat_list_t *list) {
    int codes = cheat_list_codes_on(list);
    if (codes == 0) {
        return NULL;
    }

    uint32_t *out = malloc((codes + 1) * 2 * sizeof(*out));
    if (!out) {
        return NULL;
    }
    uint32_t *p = out;
    for (int i = 0; i < list->count; i++) {
        const cheat_t *cheat = &list->cheats[i];
        if (cheat->on) {
            uint32_t *start = p;
            for (int j = 0; j < cheat->code_count; j++) {
                const cheat_code_t *code = &list->codes[cheat->first_code + j];
                if (!is_enabler_code(code)) {
                    *p++ = code->address;
                    *p++ = code->value;
                }
            }
            if (!cheats_can_run(start, (p - start) / 2)) {
                p = start;
            }
        }
    }
    *p++ = 0;
    *p++ = 0;
    return out;
}

void cheat_list_free (cheat_list_t *list) {
    if (list) {
        free(list->text);
        free(list->cheats);
        free(list->codes);
        free(list);
    }
}
