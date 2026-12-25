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

#include "cheat_list.h"
#include "utils/fs.h"
#include "utils/ini_file.h"
#include "utils/safe_file.h"

#define MAX_FILE_SIZE   (1024 * 1024)
#define GROUP           "cheats"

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

/** Splits a line. Returns false if it holds no code. `name` is empty for further codes of a cheat, `shown` is the whole code. */
static bool parse_line (char *line, cheat_code_t *code, char **name, char **shown, bool *on) {
    line = skip_spaces(line);
    *on = *line != ':';
    if (*line == ':') {
        line = skip_spaces(line + 1);
    }

    const char *p = line;
    uint32_t value;
    if (!parse_hex(&p, 8, &code->address)) {
        return false;
    }
    p = skip_spaces((char *)p);
    if (!parse_hex(&p, 4, &value) || (code->address == 0 && value == 0)) {
        return false;
    }
    code->value = value;

    // A cheat without a name shows its code.
    *name = skip_spaces((char *)p);
    *shown = line;
    char *end = *name + strlen(*name);
    while (end > *name && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    return true;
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

/** Codes that only prepare the game or the cheat engine. */
static bool is_setup_code (const cheat_code_t *code) {
    switch (code->address >> 24) {
        case 0x20: case 0xCC: case 0xDE: case 0xEE: case 0xF0: case 0xF1: case 0xFF: return true;
        default: return false;
    }
}

static uint32_t hash (uint32_t value, const void *data, size_t size) {
    const uint8_t *bytes = data;
    for (size_t i = 0; i < size; i++) {
        value = (value ^ bytes[i]) * 16777619u;
    }
    return value;
}

static void finish_cheat (cheat_t *cheat, const cheat_code_t *codes) {
    bool setup = true;
    cheat->id = hash(2166136261u, cheat->name, strlen(cheat->name));
    for (int i = 0; i < cheat->code_count; i++) {
        const cheat_code_t *code = &codes[cheat->first_code + i];
        cheat->id = hash(cheat->id, &code->address, sizeof(code->address));
        cheat->id = hash(cheat->id, &code->value, sizeof(code->value));
        setup = setup && is_setup_code(code);
    }
    cheat->required = setup || contains(cheat->name, "must be on") || contains(cheat->name, "enable code")
        || contains(cheat->name, "enabler") || contains(cheat->name, "(M)");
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
    for (char *line = list->text, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) {
            *next++ = '\0';
        }

        char *name, *shown;
        bool on;
        if (!parse_line(line, &list->codes[codes], &name, &shown, &on)) {
            // A line that is not a code ends a cheat, only a comment may stand in between.
            char *text = skip_spaces(line);
            if (*text != '#' && *text != ';' && *text != '/') {
                cheat = NULL;
            }
            continue;
        }

        // Some files repeat the name for each code.
        bool more = cheat && (*name == '\0' || strcmp(name, cheat->name) == 0);
        if (!more) {
            cheat = &list->cheats[total++];
            *cheat = (cheat_t){ .name = *name ? name : shown, .first_code = codes, .on = on };
        }
        cheat->code_count++;
        codes++;
    }

    // The required ones go last, the others keep their order.
    cheat_t *required = malloc((total + 1) * sizeof(*required));
    if (total == 0 || !required) {
        free(required);
        cheat_list_free(list);
        return NULL;
    }
    for (int i = 0; i < total; i++) {
        finish_cheat(&list->cheats[i], list->codes);
        if (list->cheats[i].required) {
            required[list->required_count++] = list->cheats[i];
        } else {
            list->cheats[list->count++] = list->cheats[i];
        }
    }
    memcpy(&list->cheats[list->count], required, list->required_count * sizeof(*required));
    free(required);
    return list;
}

void cheat_list_load_choice (cheat_list_t *list, const char *ini_path) {
    mini_t *ini = ini_load(ini_path);
    if (!ini) {
        return;
    }
    // Without a choice, the marks in the cheat file count.
    if (mini_get_string(ini, GROUP, "chosen", NULL)) {
        for (int i = 0; i < list->count; i++) {
            char key[12];
            snprintf(key, sizeof(key), "%08lx", (unsigned long)list->cheats[i].id);
            list->cheats[i].on = mini_get_bool(ini, GROUP, key, false);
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
            char key[12];
            snprintf(key, sizeof(key), "%08lx", (unsigned long)list->cheats[i].id);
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
    for (int i = 0; i < list->required_count; i++) {
        codes += list->cheats[list->count + i].code_count;
    }

    uint32_t *out = malloc((codes + 1) * 2 * sizeof(*out));
    if (!out) {
        return NULL;
    }
    uint32_t *p = out;
    for (int i = 0; i < list->required_count + list->count; i++) {
        const cheat_t *cheat = &list->cheats[(i + list->count) % (list->count + list->required_count)];
        if (cheat->on || cheat->required) {
            for (int j = 0; j < cheat->code_count; j++) {
                *p++ = list->codes[cheat->first_code + j].address;
                *p++ = list->codes[cheat->first_code + j].value;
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
