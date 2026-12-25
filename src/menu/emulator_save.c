/**
 * @file emulator_save.c
 * @brief Grow emulator saves made for a smaller save type
 * @ingroup menu
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "emulator_save.h"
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
        // "x" refuses to open a file that is already there.
        FILE *f = fopen(name, "wbx");
        if (f) {
            ok = fwrite(data, 1, length, f) == length;
            ok = (fclose(f) == 0) && ok;
            ok = ok && file_matches(name, data, length);
            if (!ok) {
                remove(name);
                break;
            }
        } else if (errno != EEXIST) {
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
    FILE *f = fopen(name, "wb");
    bool ok = f && fwrite(data, 1, length, f) == length;
    if (f) {
        ok = (fclose(f) == 0) && ok;
    }
    if (ok && file_matches(name, data, length)) {
        ok = file_rename(name, path);
    } else {
        remove(name);
        ok = false;
    }
    free(name);
    return ok;
}

bool emulator_save_grow (const char *path, size_t size) {
    safe_file_recover(path);

    struct stat st;
    if (stat(path, &st)) {
        return errno == ENOENT;
    }
    size_t old_size = st.st_size;
    if (old_size >= size) {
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
