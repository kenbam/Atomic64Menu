/**
 * @file safe_file.c
 * @brief Replace a file without losing the old one if power fails or the card is full
 * @ingroup utils
 */

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "fs.h"
#include "safe_file.h"

/** The default of 1 KB takes one SD command per KB. */
#define WRITE_BUFFER_SIZE   (32 * 1024)

static char *get_tmp_path (const char *path) {
    size_t length = strlen(path) + sizeof(".tmp");
    char *tmp_path = malloc(length);
    if (tmp_path) {
        snprintf(tmp_path, length, "%s.tmp", path);
    }
    return tmp_path;
}

static bool has_contents (const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

FILE *safe_file_open (const char *path) {
    char *tmp_path = get_tmp_path(path);
    if (!tmp_path) {
        return NULL;
    }
    // The leftover may be the only good copy, so put it back before writing over it.
    safe_file_recover(path);
    FILE *f = fopen(tmp_path, "wb");
    if (f) {
        setvbuf(f, NULL, _IOFBF, WRITE_BUFFER_SIZE);
    }
    free(tmp_path);
    return f;
}

bool safe_file_commit (FILE *f, const char *path) {
    bool ok = !ferror(f);
    if (fflush(f)) {
        ok = false;
    }
    if (fclose(f)) {
        ok = false;
    }

    char *tmp_path = get_tmp_path(path);
    if (!tmp_path) {
        return false;
    }
    if (!ok) {
        remove(tmp_path);
    } else {
        ok = file_rename(tmp_path, path);
    }
    free(tmp_path);
    return ok;
}

void safe_file_discard (FILE *f, const char *path) {
    fclose(f);
    char *tmp_path = get_tmp_path(path);
    if (tmp_path) {
        remove(tmp_path);
        free(tmp_path);
    }
}

bool safe_file_recover (const char *path) {
    char *tmp_path = get_tmp_path(path);
    // The directory entry gets its size when the file is closed, so a non-empty leftover is complete.
    // Looking for it first takes one search of the directory in the usual case.
    bool recovered = false;
    if (tmp_path && has_contents(tmp_path)) {
        if (has_contents(path)) {
            file_drop_second_name(tmp_path, path);
        } else {
            recovered = file_rename(tmp_path, path);
        }
    }
    free(tmp_path);
    return recovered;
}

void safe_file_remove (const char *path) {
    char *tmp_path = get_tmp_path(path);
    if (tmp_path) {
        file_drop_second_name(tmp_path, path);
        remove(tmp_path);
        free(tmp_path);
    }
    remove(path);
}
