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
#define LOADER_LINES    (10)    // In one step
#define LOADER_CHEATS   (5)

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

/** Closes the file. */
static char *read_text (FILE *f) {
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

/** Copies the codes of a cheat for the cheat engine, with two zeros at the end. Returns the position of those. */
static uint32_t *copy_codes (const cheat_list_t *list, const cheat_t *cheat, uint32_t *out) {
    for (int i = 0; i < cheat->code_count; i++) {
        const cheat_code_t *code = &list->codes[cheat->first_code + i];
        if (!is_enabler_code(code)) {
            *out++ = code->address;
            *out++ = code->value;
        }
    }
    out[0] = 0;
    out[1] = 0;
    return out;
}

bool cheat_list_fits (const cheat_list_t *list, const cheat_t *cheat) {
    int codes = cheat->code_count;
    int size = cheat->size;
    for (int i = 0; i < list->count; i++) {
        const cheat_t *other = &list->cheats[i];
        if (other->on && other != cheat) {
            codes += other->code_count;
            size += other->size;
        }
    }
    return cheat->size >= 0 && codes <= CHEAT_LIST_MAX_CODES && size <= list->space;
}

/** Turns cheats off that can't be on together. The first ones in the file stay on. */
static void turn_off_what_does_not_fit (cheat_list_t *list) {
    int codes = 0;
    int size = 0;
    list->left_out = NULL;
    list->left_out_count = 0;
    for (int i = 0; i < list->count; i++) {
        cheat_t *cheat = &list->cheats[i];
        cheat->on = cheat->on && cheat->size >= 0;
        if (cheat->on && (codes + cheat->code_count > CHEAT_LIST_MAX_CODES || size + cheat->size > list->space)) {
            cheat->on = false;
            list->left_out = list->left_out ? list->left_out : cheat->name;
            list->left_out_count++;
        }
        codes += cheat->on ? cheat->code_count : 0;
        size += cheat->on ? cheat->size : 0;
    }
}

struct cheat_loader_s {
    cheat_list_t *list;
    char game_code[4];
    const char *path;
    FILE *file;
    bool is_open;           // The file was looked for
    char *line;             // The next one, NULL after the last one
    cheat_t *cheat;         // The one that the next line may belong to
    uint32_t *copy;         // For the longest cheat
    int total, codes;       // Read so far, also of cheats that are left out
    int finished, sized;    // How many of them
    int most_codes;
};

cheat_loader_t *cheat_loader_start (const char *path, const char game_code[4]) {
    cheat_loader_t *loader = calloc(1, sizeof(*loader) + strlen(path) + 1);
    if (!loader || !(loader->list = calloc(1, sizeof(*loader->list)))) {
        free(loader);
        return NULL;
    }
    memcpy(loader->game_code, game_code, sizeof(loader->game_code));
    loader->path = strcpy((char *)(loader + 1), path);
    return loader;
}

/** Returns false if there is none. */
static bool open_file (cheat_loader_t *loader) {
    loader->is_open = true;
    loader->file = fopen(loader->path, "rb");
    // An empty file can have its contents in a leftover too
    if (loader->file && (fseek(loader->file, 0, SEEK_END) != 0 || ftell(loader->file) == 0)) {
        fclose(loader->file);
        loader->file = NULL;
    }
    if (!loader->file && safe_file_recover(loader->path)) {
        loader->file = fopen(loader->path, "rb");
    }
    if (loader->file) {
        setbuf(loader->file, NULL);
    }
    return loader->file;
}

/** Returns false if that is not possible. */
static bool read_file (cheat_loader_t *loader) {
    cheat_list_t *list = loader->list;
    list->text = read_text(loader->file);
    loader->file = NULL;
    int lines = 1;
    for (const char *p = list->text; p && *p; p++) {
        lines += *p == '\n';
    }
    if (list->text) {
        list->cheats = malloc(lines * sizeof(*list->cheats));
        list->codes = malloc(lines * sizeof(*list->codes));
    }
    if (!list->cheats || !list->codes) {
        return false;
    }
    // Some editors put a mark at the start of the file
    loader->line = strncmp(list->text, "\xEF\xBB\xBF", 3) == 0 ? list->text + 3 : list->text;
    return true;
}

static void load_line (cheat_loader_t *loader) {
    cheat_list_t *list = loader->list;
    char *line = loader->line;
    loader->line = strchr(line, '\n');
    if (loader->line) {
        *loader->line++ = '\0';
    }

    char *name, *shown;
    bool on;
    line_type_t type = parse_line(line, &list->codes[loader->codes], &name, &shown, &on);
    if (type == LINE_TEXT) {
        // A line that is not a code ends a cheat, only a comment may stand in between.
        char *text = skip_spaces(line);
        if (*text != '#' && *text != ';' && *text != '/') {
            loader->cheat = NULL;
        }
        return;
    }

    // Some files repeat the name for each code.
    cheat_t *cheat = loader->cheat;
    bool more = cheat && (*name == '\0' || strcmp(name, cheat->name) == 0 || is_repeater(&list->codes[loader->codes - 1]));
    if (!more) {
        cheat = loader->cheat = &list->cheats[loader->total++];
        *cheat = (cheat_t){ .name = *name ? name : shown, .first_code = loader->codes, .on = on, .unnamed = !*name };
    }
    // Without one of its codes a cheat does something else
    cheat->broken = cheat->broken || type == LINE_BROKEN_CODE;
    cheat->code_count++;
    loader->codes++;
}

bool cheat_loader_continue (cheat_loader_t *loader) {
    cheat_list_t *list = loader->list;
    if (!loader->is_open) {
        return open_file(loader);
    }
    if (loader->file) {
        return read_file(loader);
    }
    for (int i = 0; i < LOADER_LINES && loader->line; i++) {
        load_line(loader);
    }
    if (loader->line) {
        return true;
    }

    for (int i = 0; i < LOADER_CHEATS && loader->finished < loader->total; i++) {
        cheat_t *cheat = &list->cheats[loader->finished++];
        if (finish_cheat(cheat, list->codes)) {
            loader->most_codes = cheat->code_count > loader->most_codes ? cheat->code_count : loader->most_codes;
            list->cheats[list->count++] = *cheat;
        }
    }
    if (loader->finished < loader->total) {
        return true;
    }

    if (!loader->copy) {
        loader->copy = malloc((loader->most_codes + 1) * 2 * sizeof(*loader->copy));
        return loader->copy && list->count > 0;
    }
    for (int i = 0; i < LOADER_CHEATS && loader->sized < list->count; i++) {
        cheat_t *cheat = &list->cheats[loader->sized++];
        copy_codes(list, cheat, loader->copy);
        cheat->size = cheats_get_size(loader->copy, loader->game_code);
    }
    return loader->sized < list->count;
}

cheat_list_t *cheat_loader_finish (cheat_loader_t *loader) {
    cheat_list_t *list = NULL;
    if (loader && loader->copy && loader->sized > 0 && loader->sized == loader->list->count) {
        list = loader->list;
        loader->list = NULL;
        list->space = cheats_get_space(loader->game_code);
        turn_off_what_does_not_fit(list);
    }
    cheat_loader_free(loader);
    return list;
}

void cheat_loader_free (cheat_loader_t *loader) {
    if (loader) {
        if (loader->file) {
            fclose(loader->file);
        }
        cheat_list_free(loader->list);
        free(loader->copy);
        free(loader);
    }
}

cheat_list_t *cheat_list_load (const char *path, const char game_code[4]) {
    cheat_loader_t *loader = cheat_loader_start(path, game_code);
    while (loader && cheat_loader_continue(loader)) {
    }
    return cheat_loader_finish(loader);
}

static void make_key (char key[KEY_LENGTH], const char *prefix, uint32_t id) {
    snprintf(key, KEY_LENGTH, "%s%08lx", prefix, (unsigned long)id);
}

/** The same cheat can be in the file twice, once is enough. */
static bool is_first (const cheat_list_t *list, int index) {
    for (int i = 0; i < index; i++) {
        if (list->cheats[i].id == list->cheats[index].id) {
            return false;
        }
    }
    return true;
}

static bool has_codes_alone (const cheat_list_t *list, const cheat_t *cheat) {
    for (int i = 0; i < list->count; i++) {
        if (list->cheats[i].codes_id == cheat->codes_id && list->cheats[i].id != cheat->id) {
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
        static bool save_failed;    // Then don't try again on every load
        bool new_keys = false;
        for (int i = 0; i < list->count; i++) {
            cheat_t *cheat = &list->cheats[i];
            char key[KEY_LENGTH], codes_key[KEY_LENGTH];
            make_key(key, "", cheat->id);
            make_key(codes_key, "codes_", cheat->codes_id);
            bool by_name = mini_get_bool(ini, GROUP, key, false);
            bool by_codes = mini_get_bool(ini, GROUP, codes_key, false);
            cheat->on = (by_name || (by_codes && has_codes_alone(list, cheat))) && is_first(list, i);
            // Older menus only wrote the first key
            if (by_name && !by_codes) {
                new_keys = mini_set_bool(ini, GROUP, codes_key, true) == MINI_OK || new_keys;
            }
        }
        if (new_keys && !save_failed) {
            save_failed = !ini_save(ini);
        }
        turn_off_what_does_not_fit(list);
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
    p[0] = 0;
    p[1] = 0;
    for (int i = 0; i < list->count; i++) {
        const cheat_t *cheat = &list->cheats[i];
        if (cheat->on && cheat_list_fits(list, cheat)) {
            p = copy_codes(list, cheat, p);
        }
    }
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
