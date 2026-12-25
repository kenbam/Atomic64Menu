/**
 * @file ini_file.c
 * @brief Load and save ini files
 * @ingroup utils
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ini_file.h"
#include "safe_file.h"

#define INI_MAX_SIZE    (256 * 1024)

static void parse (mini_t *ini, char *text) {
    char *group = NULL;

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
        if (mini_value_exists(ini, group, line) != MINI_OK) {
            mini_set_string(ini, group, line, value);
        }
    }
}

mini_t *ini_load (const char *path) {
    safe_file_recover(path);

    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }

    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
    }
    char *text = (size >= 0 && size <= INI_MAX_SIZE) ? malloc(size + 1) : NULL;
    bool ok = text && fseek(f, 0, SEEK_SET) == 0 && fread(text, 1, size, f) == (size_t)size;
    fclose(f);

    mini_t *ini = NULL;
    if (ok) {
        text[size] = '\0';
        ini = mini_create(path);
        parse(ini, text);
    }
    free(text);
    return ini;
}

mini_t *ini_load_or_create (const char *path) {
    mini_t *ini = ini_load(path);
    return ini ? ini : mini_create(path);
}

bool ini_save (const mini_t *ini) {
    FILE *f = safe_file_open(ini->path);
    if (!f) {
        return false;
    }
    mini_savef(ini, f, MINI_FLAGS_SKIP_EMPTY_GROUPS);
    return safe_file_commit(f, ini->path);
}
