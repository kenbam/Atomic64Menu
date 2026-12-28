/**
 * @file safe_file.c
 * @brief Replace a file without losing the old one if power fails or the card is full
 * @ingroup utils
 */

#include <stdlib.h>
#include <string.h>

#include "../menu/sound.h"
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

static void delete_tmp (const char *path) {
    char *tmp_path = get_tmp_path(path);
    if (tmp_path) {
        file_delete(tmp_path);
        free(tmp_path);
    }
}

FILE *safe_file_open (const char *path) {
    char *tmp_path = get_tmp_path(path);
    if (!tmp_path) {
        return NULL;
    }
    // The leftover may be the only good copy, so put it back before writing over it.
    FILE *f = NULL;
    if (safe_file_check(path, NULL, NULL) != FILE_ERROR) {
        f = file_recreate(tmp_path) ? fopen(tmp_path, "w+b") : NULL;
    }
    sound_poll_if_low();    // All of this is about 14 commands, which take 0.3 s with a slow card
    if (f) {
        setvbuf(f, NULL, _IOFBF, WRITE_BUFFER_SIZE);
    }
    free(tmp_path);
    return f;
}

bool safe_file_commit (FILE *f, const char *path) {
    return safe_file_close(f, path) && safe_file_replace(path);
}

bool safe_file_close (FILE *f, const char *path) {
    bool ok = !ferror(f);
    if (fflush(f)) {
        ok = false;
    }
    if (fclose(f)) {
        ok = false;
    }
    sound_poll_if_low();
    if (!ok) {
        delete_tmp(path);
    }
    return ok;
}

bool safe_file_replace (const char *path) {
    char *tmp_path = get_tmp_path(path);
    bool ok = tmp_path && file_rename(tmp_path, path);
    sound_poll_if_low();
    free(tmp_path);
    return ok;
}

void safe_file_discard (FILE *f, const char *path) {
    fclose(f);
    delete_tmp(path);
}

/** Returns the state of the file afterwards. */
static file_state_t recover_from (const char *tmp_path, const char *path, int64_t *size, bool *recovered, bool *leftover) {
    *size = 0;
    *recovered = *leftover = false;
    // The directory entry gets its size when the file is closed, so a non-empty leftover is complete.
    int64_t tmp_size;
    file_state_t tmp_state = file_get_state(tmp_path, &tmp_size);
    file_state_t state = file_get_state(path, size);
    bool has_contents = state == FILE_FOUND && *size > 0;

    if (tmp_state == FILE_ERROR) {
        // The leftover may be the only good copy, or a second name for the file. Writing to it would free the space of the file.
        state = FILE_ERROR;
    } else if (tmp_state == FILE_FOUND && has_contents) {
        *leftover = true;
        if (!file_drop_second_name(tmp_path, path)) {
            state = FILE_ERROR;
        }
    } else if (tmp_state == FILE_FOUND && tmp_size > 0 && state != FILE_ERROR) {
        *recovered = file_rename(tmp_path, path);
        state = *recovered ? file_get_state(path, size) : FILE_ERROR;
    }
    return state;
}

static file_state_t recover (const char *path, int64_t *size, bool *recovered, bool *leftover) {
    *size = 0;
    *recovered = *leftover = false;
    char *tmp_path = get_tmp_path(path);
    file_state_t state = tmp_path ? recover_from(tmp_path, path, size, recovered, leftover) : FILE_ERROR;
    free(tmp_path);
    return state;
}

file_state_t safe_file_check_from (const char *tmp_path, const char *path) {
    int64_t size;
    bool recovered, leftover;
    return recover_from(tmp_path, path, &size, &recovered, &leftover);
}

file_state_t safe_file_check (const char *path, int64_t *size, bool *leftover) {
    int64_t found_size;
    bool recovered, found_leftover;
    file_state_t state = recover(path, &found_size, &recovered, &found_leftover);
    if (size) {
        *size = found_size;
    }
    if (leftover) {
        *leftover = found_leftover;
    }
    return state;
}

file_state_t safe_file_check_in_place (const char *path, int64_t *size, int64_t needed) {
    file_state_t state = safe_file_check(path, size, NULL);
    if (state == FILE_ERROR && file_get_state(path, size) == FILE_FOUND && *size >= needed) {
        return FILE_FOUND;
    }
    return state;
}

bool safe_file_recover (const char *path) {
    char *tmp_path = get_tmp_path(path);
    bool has_leftover = !tmp_path || !file_is_missing(tmp_path);
    free(tmp_path);
    if (!has_leftover) {
        return false;       // Nearly always, and the search for the file itself takes as long
    }
    int64_t size;
    bool recovered, leftover;
    recover(path, &size, &recovered, &leftover);
    return recovered;
}

void safe_file_remove (const char *path) {
    char *tmp_path = get_tmp_path(path);
    if (tmp_path) {
        file_drop_second_name(tmp_path, path);
        file_delete(tmp_path);
        free(tmp_path);
    }
    file_delete(path);
}
