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
#define NAME_MAX_LENGTH (200)
// The loader reads parts of this size, with room for the start of a line before them
#define PART_SIZE       (16 * 1024)
#define LINE_SIZE       (1024)
#define STEP_LINES      (20)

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
    int first = tolower((unsigned char)word[0]);
    for (; *text; text++) {
        // Calling strncasecmp for every letter is slow, and in some builds the two push each other out of the cache.
        if (tolower((unsigned char)*text) == first && strncasecmp(text, word, length) == 0) {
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

/** Cut what is too long, and stars at the end. They point to a note on the website that the file came from. */
static void cut_name (char *name) {
    size_t length = strlen(name);
    if (length > NAME_MAX_LENGTH) {
        for (length = NAME_MAX_LENGTH; length > 0 && (name[length] & 0xC0) == 0x80; length--);     // Not inside a letter
        name[length] = '\0';
    }
    while (length > 1 && (name[length - 1] == '*' || name[length - 1] == ' ')) {
        name[--length] = '\0';
    }
}

/** The start of the ID of a cheat. */
static uint32_t hash_name (const char *name) {
    return hash(HASH_START, name, strnlen(name, NAME_MAX_LENGTH));
}

static void finish_ids (cheat_t *cheat, const cheat_code_t *codes) {
    cheat->codes_id = HASH_START;
    for (int i = 0; i < cheat->code_count; i++) {
        const cheat_code_t *code = &codes[cheat->first_code + i];
        cheat->id = hash(cheat->id, &code->address, sizeof(code->address));
        cheat->id = hash(cheat->id, &code->value, sizeof(code->value));
        cheat->codes_id = hash(cheat->codes_id, &code->address, sizeof(code->address));
        cheat->codes_id = hash(cheat->codes_id, &code->value, sizeof(code->value));
    }
}

/** Returns false for a cheat that is not worth showing. */
static bool is_usable (const cheat_t *cheat, const cheat_code_t *codes) {
    bool enabler = true;
    bool button = false;
    bool complete = true;
    for (int i = 0; i < cheat->code_count; i++) {
        const cheat_code_t *code = &codes[cheat->first_code + i];
        enabler = enabler && is_enabler_code(code);
        button = button || is_button_code(code);
        // cheat_list_build() leaves out the enabler codes
        complete = complete && !(needs_next_code(code) && (i + 1 == cheat->code_count || is_enabler_code(code + 1)));
    }
    return !cheat->broken && !enabler && !button && complete && !is_enabler_name(cheat->name);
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

/** The space in the cheat engine. `copy` has room for the longest cheat. */
static int get_size (const cheat_list_t *list, const cheat_t *cheat, uint32_t *copy, const char game_code[4]) {
    if (cheat->code_count > CHEAT_LIST_MAX_CODES) {
        return -1;
    }
    copy_codes(list, cheat, copy);
    return cheats_get_size(copy, game_code);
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
    list->count_on = 0;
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
        list->count_on += cheat->on;
    }
}

static void make_key (char key[KEY_LENGTH], const char *prefix, uint32_t id) {
    snprintf(key, KEY_LENGTH, "%s%08lx", prefix, (unsigned long)id);
}

/** An ID in the settings file of the game that is on. */
typedef struct {
    uint32_t id;
    uint32_t cheat;         // For the ID of codes: the first cheat with them
    int kept;               // Its number in the list, from 1
    bool is_found;
    bool is_shared;         // Different cheats have these codes
    bool is_used;           // The same cheat can be in the file twice, once is enough
} chosen_t;

/** What was on when the game was started last. */
typedef struct {
    mini_t *ini;            // NULL if there is no choice
    chosen_t *cheats, *codes;   // Sorted
    int cheat_count, code_count;
} choice_t;

static int compare_chosen (const void *a, const void *b) {
    uint32_t left = ((const chosen_t *)a)->id, right = ((const chosen_t *)b)->id;
    return (left > right) - (left < right);
}

static chosen_t *find_chosen (chosen_t *chosen, int count, uint32_t id) {
    return count > 0 ? bsearch(&(chosen_t){ .id = id }, chosen, count, sizeof(*chosen), compare_chosen) : NULL;
}

static void choice_free (choice_t *choice) {
    if (choice->ini) {
        mini_free(choice->ini);
    }
    free(choice->cheats);
    free(choice->codes);
    *choice = (choice_t) { 0 };
}

/** Returns false if it can't be read. Without a choice, the marks in the cheat file count. */
static bool choice_open (choice_t *choice, const char *ini_path) {
    *choice = (choice_t) { .ini = ini_load(ini_path) };
    if (!choice->ini) {
        return file_is_missing(ini_path);
    }
    if (!mini_get_string(choice->ini, GROUP, "chosen", NULL)) {
        choice_free(choice);
        return true;
    }
    mini_group_t *group = choice->ini->head;
    while (group && !(group->id && strcmp(group->id, GROUP) == 0)) {
        group = group->next;
    }
    int count = 0;
    for (mini_value_t *value = group ? group->head : NULL; value; value = value->next) {
        count++;
    }
    choice->cheats = calloc(count + 1, sizeof(chosen_t));
    choice->codes = calloc(count + 1, sizeof(chosen_t));
    if (!choice->cheats || !choice->codes) {
        choice_free(choice);
        return false;
    }
    for (mini_value_t *value = group ? group->head : NULL; value; value = value->next) {
        bool is_codes = strncmp(value->id, "codes_", 6) == 0;
        const char *digits = value->id + (is_codes ? 6 : 0);
        uint32_t id;
        if (strlen(digits) == 8 && parse_hex(&digits, 8, &id) && value->val && atoi(value->val) != 0) {
            *(is_codes ? &choice->codes[choice->code_count++] : &choice->cheats[choice->cheat_count++]) = (chosen_t) { .id = id };
        }
    }
    qsort(choice->cheats, choice->cheat_count, sizeof(chosen_t), compare_chosen);
    qsort(choice->codes, choice->code_count, sizeof(chosen_t), compare_chosen);
    return true;
}

/** Remember which cheats have the same codes. */
static void compare_codes (chosen_t *codes, const cheat_t *cheat) {
    codes->is_shared = codes->is_shared || (codes->is_found && codes->cheat != cheat->id);
    codes->is_found = true;
    codes->cheat = cheat->id;
}

/** A code in a cheat file. */
typedef struct {
    cheat_code_t code;
    const char *name;
    uint32_t name_id;
    bool on, unnamed, broken;
    bool is_new;            // The first one of a cheat
} code_line_t;

/** Puts lines together to cheats. */
typedef struct {
    bool is_open;           // The next line may belong to the same cheat
    bool needs_next;        // It does, whatever its name is
    uint32_t name_id;
} line_reader_t;

/** Returns false if there is no code in the line. */
static bool read_line (line_reader_t *reader, char *line, code_line_t *out) {
    char *name, *shown;
    line_type_t type = parse_line(line, &out->code, &name, &shown, &out->on);
    if (type == LINE_TEXT) {
        // A line that is not a code ends a cheat, only a comment may stand in between.
        char *text = skip_spaces(line);
        reader->is_open = reader->is_open && (*text == '#' || *text == ';' || *text == '/');
        return false;
    }
    out->unnamed = *name == '\0';
    out->name = out->unnamed ? shown : name;
    out->name_id = hash_name(out->name);
    out->broken = type == LINE_BROKEN_CODE;
    // Some files repeat the name for each code.
    out->is_new = !(reader->is_open && (out->unnamed || out->name_id == reader->name_id || reader->needs_next));
    if (out->is_new) {
        reader->name_id = out->name_id;
    }
    reader->is_open = true;
    reader->needs_next = is_repeater(&out->code);
    return true;
}

static void add_code (cheat_t *cheat, const code_line_t *line) {
    // Without one of its codes a cheat does something else
    cheat->broken = cheat->broken || line->broken;
    cheat->code_count++;
}

/** Without contents, they can be in a leftover. */
static FILE *open_file (const char *path, long *size) {
    for (int i = 0; i < 2; i++) {
        FILE *file = i == 0 || safe_file_recover(path) ? fopen(path, "rb") : NULL;
        if (file) {
            setbuf(file, NULL);
            *size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : 0;
            if (*size > 0 && fseek(file, 0, SEEK_SET) == 0) {
                return file;
            }
            fclose(file);
        }
    }
    return NULL;
}

/** After open_file(). Returns false if there is no file, or an empty one. */
static bool is_unreadable (const char *path) {
    int64_t size;
    file_state_t state = file_get_state(path, &size);
    return state == FILE_ERROR || (state == FILE_FOUND && size > 0);
}

static char *skip_mark (char *text) {
    return strncmp(text, "\xEF\xBB\xBF", 3) == 0 ? text + 3 : text;     // Some editors put one at the start of the file
}

struct cheat_loader_s {
    cheat_list_t *list;     // Only the cheats to turn on. The one that is read now has its codes after theirs
    int cheats_size, codes_size, kept_codes;
    char game_code[4];
    const char *path, *ini_path;
    enum { LOAD_CHOICE, LOAD_OPEN, LOAD_PART, LOAD_LINES, LOAD_DONE } stage;
    bool has_failed;
    choice_t choice;
    FILE *file;
    long left;              // Not read yet
    char *text;             // LINE_SIZE, then a part of the file
    char *line, *end;
    bool skips_line;        // The rest of a line that is too long
    line_reader_t reader;
    cheat_t cheat;          // The one that is read now, if it has codes
    char name[NAME_MAX_LENGTH + 1];
    int used_codes, used_size;
    uint32_t copy[(CHEAT_LIST_MAX_CODES + 1) * 2];
};

cheat_loader_t *cheat_loader_start (const char *path, const char *ini_path, const char game_code[4]) {
    size_t length = strlen(path) + 1, ini_length = strlen(ini_path) + 1;
    cheat_loader_t *loader = calloc(1, sizeof(*loader) + length + ini_length);
    if (!loader || !(loader->list = calloc(1, sizeof(*loader->list)))) {
        free(loader);
        return NULL;
    }
    memcpy(loader->game_code, game_code, sizeof(loader->game_code));
    char *paths = (char *)(loader + 1);
    loader->path = memcpy(paths, path, length);
    loader->ini_path = memcpy(paths + length, ini_path, ini_length);
    loader->list->space = cheats_get_space(game_code);
    return loader;
}

/** The last step. Always returns false. */
static bool stop (cheat_loader_t *loader, bool has_failed) {
    loader->has_failed = has_failed;
    loader->stage = LOAD_DONE;
    return false;
}

/** Room for one more cheat, and for the codes of the next one. */
static bool make_room (cheat_loader_t *loader) {
    cheat_list_t *list = loader->list;
    if (list->count == loader->cheats_size) {
        int size = loader->cheats_size + 32;
        cheat_t *cheats = realloc(list->cheats, size * sizeof(*cheats));
        if (!cheats) {
            return false;
        }
        list->cheats = cheats;
        loader->cheats_size = size;
    }
    if (loader->kept_codes + CHEAT_LIST_MAX_CODES > loader->codes_size) {
        int size = loader->kept_codes + CHEAT_LIST_MAX_CODES * 2;
        cheat_code_t *codes = realloc(list->codes, size * sizeof(*codes));
        if (!codes) {
            return false;
        }
        list->codes = codes;
        loader->codes_size = size;
    }
    return true;
}

static bool open_cheats (cheat_loader_t *loader) {
    loader->file = open_file(loader->path, &loader->left);
    if (!loader->file) {
        return stop(loader, is_unreadable(loader->path));
    }
    loader->text = malloc(LINE_SIZE + PART_SIZE + 1);
    if (loader->left > MAX_FILE_SIZE || !loader->text || !make_room(loader)) {
        return stop(loader, true);
    }
    loader->line = loader->end = loader->text + LINE_SIZE;
    loader->stage = LOAD_PART;
    return true;
}

static bool read_part (cheat_loader_t *loader) {
    // The start of a line goes right before the rest of it.
    char *part = loader->text + LINE_SIZE;
    size_t start = loader->end - loader->line;
    loader->line = memmove(part - start, loader->line, start);
    size_t length = loader->left < PART_SIZE ? loader->left : PART_SIZE;
    if (fread(part, 1, length, loader->file) != length) {
        return stop(loader, true);
    }
    bool is_first = ftell(loader->file) == (long)length;
    loader->left -= length;
    loader->end = part + length;
    *loader->end = '\0';
    loader->line = is_first ? skip_mark(loader->line) : loader->line;
    loader->stage = LOAD_LINES;
    return true;
}

/** Keeps the cheat that was read if it is to be on. Returns false if there is no memory. */
static bool take_cheat (cheat_loader_t *loader) {
    cheat_list_t *list = loader->list;
    cheat_t cheat = loader->cheat;
    choice_t *choice = &loader->choice;
    loader->cheat.code_count = 0;
    if (cheat.code_count == 0 || cheat.code_count > CHEAT_LIST_MAX_CODES || (!choice->ini && !cheat.on)) {
        return true;
    }
    finish_ids(&cheat, list->codes);
    chosen_t *by_name = find_chosen(choice->cheats, choice->cheat_count, cheat.id);
    chosen_t *by_codes = find_chosen(choice->codes, choice->code_count, cheat.codes_id);
    if ((choice->ini && !by_name && !by_codes) || !is_usable(&cheat, list->codes)) {
        return true;
    }
    if (by_codes) {
        compare_codes(by_codes, &cheat);
    }
    if (by_name ? by_name->is_used : by_codes && (by_codes->is_shared || by_codes->kept)) {
        return true;
    }
    cheat.size = get_size(list, &cheat, loader->copy, loader->game_code);
    if (!choice->ini) {
        // In a file where all are on, most don't fit.
        if (cheat.size < 0 || loader->used_codes + cheat.code_count > CHEAT_LIST_MAX_CODES || loader->used_size + cheat.size > list->space) {
            return true;
        }
        loader->used_codes += cheat.code_count;
        loader->used_size += cheat.size;
    }
    cheat.on = true;
    cheat.name = "";
    list->cheats[list->count++] = cheat;
    loader->kept_codes += cheat.code_count;
    if (by_name) {
        by_name->is_used = true;
    } else if (by_codes) {
        by_codes->kept = list->count;
    }
    return make_room(loader);
}

static bool load_line (cheat_loader_t *loader, char *text) {
    code_line_t line;
    if (!read_line(&loader->reader, text, &line)) {
        return true;
    }
    if (line.is_new) {
        if (!take_cheat(loader)) {
            return false;
        }
        snprintf(loader->name, sizeof(loader->name), "%s", line.name);
        cut_name(loader->name);
        loader->cheat = (cheat_t) { .name = loader->name, .id = line.name_id, .first_code = loader->kept_codes, .on = line.on };
    }
    if (loader->cheat.code_count < CHEAT_LIST_MAX_CODES) {
        loader->list->codes[loader->kept_codes + loader->cheat.code_count] = line.code;
    }
    add_code(&loader->cheat, &line);
    return true;
}

static bool load_lines (cheat_loader_t *loader) {
    for (int i = 0; i < STEP_LINES; i++) {
        char *line = loader->line;
        char *end = memchr(line, '\n', loader->end - line);
        bool is_cut = !end && loader->end - line > LINE_SIZE;
        if (!end && !is_cut && loader->left > 0) {
            loader->stage = LOAD_PART;
            return true;
        }
        bool is_last = !end && loader->left == 0;
        loader->line = end ? end + 1 : loader->end;
        *(end ? end : loader->end) = '\0';
        bool skips = loader->skips_line;
        loader->skips_line = is_cut;
        if ((!skips && !load_line(loader, line)) || (is_last && !take_cheat(loader))) {
            return stop(loader, true);
        }
        if (is_last) {
            return stop(loader, false);
        }
    }
    return true;
}

bool cheat_loader_continue (cheat_loader_t *loader) {
    switch (loader->stage) {
        case LOAD_CHOICE:
            if (!choice_open(&loader->choice, loader->ini_path)) {
                return stop(loader, true);
            }
            loader->stage = LOAD_OPEN;
            return true;
        case LOAD_OPEN:
            return open_cheats(loader);
        case LOAD_PART:
            return read_part(loader);
        case LOAD_LINES:
            return load_lines(loader);
        default:
            return false;
    }
}

cheat_list_t *cheat_loader_finish (cheat_loader_t *loader, bool *has_failed) {
    cheat_list_t *list = NULL;
    *has_failed = !loader || loader->has_failed || loader->stage != LOAD_DONE;
    if (!*has_failed && loader->list->count > 0) {
        list = loader->list;
        loader->list = NULL;
        for (int i = 0; i < loader->choice.code_count; i++) {
            chosen_t *codes = &loader->choice.codes[i];
            if (codes->kept && codes->is_shared) {
                list->cheats[codes->kept - 1].on = false;
            }
        }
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
        choice_free(&loader->choice);
        cheat_list_free(loader->list);
        free(loader->text);
        free(loader);
    }
}

/** How many bytes a letter has in UTF-8, or 0 if it is broken. */
static int letter_length (const char *p) {
    unsigned char first = *p;
    int length = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : first >= 0xF0 && first < 0xF5 ? 4 : 0;
    for (int i = 1; i < length; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            return 0;
        }
    }
    return length;
}

/** The text of a comment "# note: TEXT", without anything that can't be shown. NULL for another line, and without a text. */
static const char *read_note (char *line) {
    line = skip_spaces(line);
    if (*line != '#') {
        return NULL;
    }
    line = skip_spaces(line + 1);
    if (strncasecmp(line, "note:", 5) != 0) {
        return NULL;
    }
    char *note = skip_spaces(line + 5);
    for (char *p = note; *p;) {
        int length = letter_length(p);
        if (length == 0 || iscntrl((unsigned char)*p)) {
            *p = ' ';
            length = 1;
        }
        p += length;
    }
    note = skip_spaces(note);
    cut_name(note);
    return *note && *note != ' ' ? note : NULL;
}

/** Reads all lines of list->text. Returns false if there is no memory. */
static bool parse_text (cheat_list_t *list, const char game_code[4]) {
    int lines = 1, total = 0, codes = 0, most_codes = 0;
    for (const char *p = list->text; (p = strchr(p, '\n')); p++) {
        lines++;
    }
    list->cheats = malloc(lines * sizeof(*list->cheats));
    list->codes = malloc(lines * sizeof(*list->codes));
    if (!list->cheats || !list->codes) {
        return false;
    }
    line_reader_t reader = { 0 };
    for (char *text = skip_mark(list->text), *next; text; text = next) {
        next = strchr(text, '\n');
        if (next) {
            *next++ = '\0';
        }
        code_line_t line;
        if (read_line(&reader, text, &line)) {
            if (line.is_new) {
                list->cheats[total++] = (cheat_t) { .name = line.name, .id = line.name_id, .first_code = codes, .on = line.on, .unnamed = line.unnamed };
            }
            list->codes[codes++] = line.code;
            add_code(&list->cheats[total - 1], &line);
        } else if (codes == 0 && !list->note) {
            list->note = read_note(text);
        }
    }
    for (int i = 0; i < total; i++) {
        cheat_t *cheat = &list->cheats[i];
        finish_ids(cheat, list->codes);
        cut_name((char *)cheat->name);
        if (is_usable(cheat, list->codes)) {
            most_codes = cheat->code_count > most_codes ? cheat->code_count : most_codes;
            list->cheats[list->count++] = *cheat;
        }
    }
    uint32_t *copy = malloc((most_codes + 1) * 2 * sizeof(*copy));
    for (int i = 0; copy && i < list->count; i++) {
        list->cheats[i].size = get_size(list, &list->cheats[i], copy, game_code);
    }
    free(copy);
    return copy;
}

cheat_list_t *cheat_list_load (const char *path, const char game_code[4], bool *has_failed) {
    long size;
    FILE *file = open_file(path, &size);
    if (!file) {
        *has_failed = is_unreadable(path);
        return NULL;
    }
    cheat_list_t *list = calloc(1, sizeof(*list));
    *has_failed = true;
    if (list && size <= MAX_FILE_SIZE && (list->text = malloc(size + 1)) && fread(list->text, 1, size, file) == (size_t)size) {
        list->text[size] = '\0';
        *has_failed = !parse_text(list, game_code);
    }
    fclose(file);
    if (*has_failed || list->count == 0) {
        cheat_list_free(list);
        return NULL;
    }
    list->space = cheats_get_space(game_code);
    turn_off_what_does_not_fit(list);
    return list;
}

bool cheat_list_load_choice (cheat_list_t *list, const char *ini_path) {
    static bool save_failed;    // Then don't try again on every load
    choice_t choice;
    if (!choice_open(&choice, ini_path)) {
        return false;
    }
    if (!choice.ini) {
        return true;
    }
    for (int i = 0; i < list->count; i++) {
        chosen_t *codes = find_chosen(choice.codes, choice.code_count, list->cheats[i].codes_id);
        if (codes) {
            compare_codes(codes, &list->cheats[i]);
        }
    }
    bool is_changed = false;
    for (int i = 0; i < list->count; i++) {
        cheat_t *cheat = &list->cheats[i];
        chosen_t *by_name = find_chosen(choice.cheats, choice.cheat_count, cheat->id);
        chosen_t *by_codes = find_chosen(choice.codes, choice.code_count, cheat->codes_id);
        // Older menus only wrote the first key
        if (by_name && !by_codes) {
            char key[KEY_LENGTH];
            make_key(key, "codes_", cheat->codes_id);
            is_changed = mini_set_bool(choice.ini, GROUP, key, true) == MINI_OK || is_changed;
        }
        chosen_t *chosen = by_name ? by_name : by_codes && !by_codes->is_shared ? by_codes : NULL;
        cheat->on = chosen && !chosen->is_used;
        if (chosen) {
            chosen->is_used = true;
        }
    }
    if (is_changed && !save_failed) {
        save_failed = !ini_save(choice.ini);
    }
    turn_off_what_does_not_fit(list);
    choice_free(&choice);
    return true;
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
    int used = 0, size = 0;
    for (int i = 0; i < list->count; i++) {
        const cheat_t *cheat = &list->cheats[i];
        if (cheat->on && cheat->size >= 0 && used + cheat->code_count <= CHEAT_LIST_MAX_CODES && size + cheat->size <= list->space) {
            p = copy_codes(list, cheat, p);
            used += cheat->code_count;
            size += cheat->size;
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
