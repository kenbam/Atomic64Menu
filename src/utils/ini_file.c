/**
 * @file ini_file.c
 * @brief Load and save ini files
 * @ingroup utils
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ini_file.h"
#include "config_names.h"
#include "fs.h"
#include "safe_file.h"

#define INI_MAX_SIZE    (256 * 1024)

static uint32_t hash (uint32_t value, const char *text) {
    for (; *text; text++) {
        value = (value ^ (uint8_t)*text) * 16777619u;
    }
    return value;
}

static mini_group_t *find_group (mini_t *ini, const char *name) {
    mini_group_t *group = ini->head;
    while (group && name && !(group->id && strcmp(group->id, name) == 0)) {
        group = group->next;
    }
    return group;
}

/** Like mini_set_string() for a new value. That one compares it with all others of the group, 80 ms for 200 cheats on the console. */
static bool link_value (mini_t *ini, const char *group_name, const char *id, const char *text) {
    mini_group_t *group = find_group(ini, group_name);
    if (!group || !group->head) {
        return mini_set_string(ini, group_name, id, text) == MINI_OK;
    }
    mini_value_t *value = calloc(1, sizeof(*value));
    if (!value || !(value->id = strdup(id)) || !(value->val = strdup(text))) {
        if (value) {
            free(value->id);
            free(value);
        }
        return false;
    }
    value->next = group->head;
    group->head->prev = value;
    group->head = value;
    return true;
}

/** Of two values with the same name, the first one counts. Returns false if there is no memory. */
static bool parse (mini_t *ini, char *text) {
    char *group = NULL;
    int lines = 1, count = 0;
    for (const char *p = text; (p = strchr(p, '\n')); p++) {
        lines++;
    }
    uint32_t *hashes = malloc(lines * sizeof(*hashes));     // Of the names so far
    if (!hashes) {
        return false;
    }

    for (char *line = text, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) {
            *next++ = '\0';
        }
        line[strcspn(line, "\r")] = '\0';

        if (line[0] == '[') {
            group = line + 1;
            group[strcspn(group, "]")] = '\0';
            continue;
        }

        char *value = strchr(line, '=');
        if (!value || value == line) {
            continue;
        }
        *value++ = '\0';
        uint32_t id = hash(hash(2166136261u, group ? group : ""), line);
        int same = 0;
        while (same < count && hashes[same] != id) {
            same++;
        }
        if (same < count && mini_value_exists(ini, group, line) == MINI_OK) {
            continue;
        }
        hashes[count++] = id;
        if (!link_value(ini, group, line, value)) {
            free(hashes);
            return false;
        }
    }
    free(hashes);
    return true;
}

mini_t *ini_load (const char *path) {
    char *text;
    size_t size;
    file_state_t state = file_load(path, INI_MAX_SIZE, &text, &size);
    if ((state == FILE_MISSING || (state == FILE_FOUND && size == 0)) && safe_file_recover(path)) {
        free(text);
        file_load(path, INI_MAX_SIZE, &text, &size);
    }
    if (!text) {
        return NULL;
    }
    mini_t *ini = mini_create(path);
    if (!parse(ini, text)) {
        mini_free(ini);
        ini = NULL;
    }
    free(text);
    return ini;
}

bool ini_save (const mini_t *ini) {
    // Before writing, because a failure can leave a part of it.
    config_names_written(ini->path);
    FILE *f = safe_file_open(ini->path);
    if (!f) {
        return false;
    }
    mini_savef(ini, f, MINI_FLAGS_SKIP_EMPTY_GROUPS);
    return safe_file_commit(f, ini->path);
}
