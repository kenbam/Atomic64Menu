/**
 * @file emulator_save.c
 * @brief Grow emulator saves made for a smaller save type
 * @ingroup menu
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "emulator_save.h"
#include "utils/blank_save.h"
#include "utils/fs.h"
#include "utils/safe_file.h"

#define BACKUPS_MAX     (99)

static bool read_exact (const char *path, uint8_t *data, size_t length) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    bool ok = fread(data, 1, length, f) == length && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    return ok;
}

static bool file_matches (const char *path, const uint8_t *data, size_t length) {
    uint8_t *actual = malloc(length + 1);
    bool matches = actual && read_exact(path, actual, length) && memcmp(actual, data, length) == 0;
    free(actual);
    return matches;
}

static bool create_backup (const char *path, const uint8_t *data, size_t length) {
    size_t name_size = strlen(path) + sizeof(".bak99");
    char *name = malloc(name_size);
    if (!name) {
        return false;
    }

    bool ok = false;
    for (int i = 1; i <= BACKUPS_MAX && !ok; i++) {
        snprintf(name, name_size, (i == 1) ? "%s.bak" : "%s.bak%d", path, i);
        file_state_t state = file_get_state(name, NULL);
        if (state == FILE_ERROR) {
            break;
        }
        FILE *f = state == FILE_MISSING && file_create(name) ? fopen(name, "wb") : NULL;
        if (f) {
            ok = fwrite(data, 1, length, f) == length;
            ok = (fclose(f) == 0) && ok;
            ok = ok && file_matches(name, data, length);
            if (!ok) {
                file_delete(name);
                break;
            }
        } else if (state == FILE_MISSING) {
            break;
        } else {
            ok = file_matches(name, data, length);
        }
    }
    free(name);
    return ok;
}

static bool replace_save (const char *path, const uint8_t *data, size_t length) {
    size_t name_size = strlen(path) + sizeof(".tmp");
    char *name = malloc(name_size);
    if (!name) {
        return false;
    }
    snprintf(name, name_size, "%s.tmp", path);

    // The old save is only touched after the new one has been read back.
    file_delete(name);
    FILE *f = file_create(name) ? fopen(name, "wb") : NULL;
    bool ok = f && fwrite(data, 1, length, f) == length;
    if (f) {
        ok = (fclose(f) == 0) && ok;
    }
    if (ok && file_matches(name, data, length)) {
        ok = file_rename(name, path);
    } else {
        file_delete(name);
        ok = false;
    }
    free(name);
    return ok;
}

bool emulator_save_grow (const char *path, size_t size) {
    int64_t old_size;
    file_state_t state = safe_file_check_in_place(path, &old_size, size);
    if (state != FILE_FOUND) {
        return state == FILE_MISSING;
    }
    // blank_save_make_if_missing() makes one that is too short again.
    if (old_size >= (int64_t)size || blank_save_is(path)) {
        return true;
    }

    uint8_t *data = malloc(size);
    if (!data) {
        return false;
    }
    memset(data, 0xFF, size);
    bool ok = read_exact(path, data, old_size)
        && create_backup(path, data, old_size)
        && replace_save(path, data, size);
    free(data);
    return ok;
}
