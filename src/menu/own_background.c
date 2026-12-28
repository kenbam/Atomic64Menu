/**
 * @file own_background.c
 * @brief Keeps a background picture when another one takes its place
 * @ingroup menu
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "own_background.h"
#include "utils/fs.h"
#include "utils/text_scan.h"

#define FILES_MAX   (99)
#define PATH_LENGTH (256)

static void get_path (const char *folder, int number, char path[PATH_LENGTH]) {
    char text[16] = "";
    if (number > 1) {
        snprintf(text, sizeof(text), " %d", number);
    }
    snprintf(path, PATH_LENGTH, "%s/Your own%s" OWN_BACKGROUND_EXTENSION, folder, text);
}

void own_background_new_path (const char *file, char path[PATH_LENGTH]) {
    snprintf(path, PATH_LENGTH, "%s.tmp", file);
}

/** Finds the numbers of the pictures in the folder. */
static void note_picture (void *arg, const char *name, int64_t size, bool is_directory) {
    bool *found = arg;
    int number = 1;
    if (!is_directory && strncasecmp(name, "Your own", 8) == 0 && (name[8] == '.' || text_scan(name + 8, " %d.", &number) == 1)
        && number >= 1 && number <= FILES_MAX) {
        found[number] = true;
    }
}

/** On exFAT, a cut can leave a file whose clusters were never taken. It is deleted, but with an error. */
static bool remove_file (const char *path) {
    return file_delete(path) || file_is_missing(path);
}

/** A rename that was cut short leaves both names. Deleting one would free the data of the other. */
static bool drop_second_names (const char *file, const char *folder) {
    bool found[FILES_MAX + 1] = { false };
    if (directory_read(folder, note_picture, found) == DIRECTORY_ERROR) {
        return false;
    }
    for (int i = 1; i <= FILES_MAX; i++) {
        char path[PATH_LENGTH];
        get_path(folder, i, path);
        if (!found[i]) {
            continue;
        }
        if (!file_drop_second_name(path, file)) {
            return false;
        }
        int64_t size = 0;
        file_state_t state = file_get_state(path, &size);
        // Power also failed while the second name was dropped.
        if (state == FILE_ERROR || (state == FILE_FOUND && size == 0 && !remove_file(path))) {
            return false;
        }
    }
    return true;
}

/** Whether the new picture is in its place now, or was never complete. False if the card doesn't say. */
static bool finish_or_undo (const char *file, const char *new_path) {
    FILE *f = fopen(new_path, "rb");
    if (!f) {
        return false;
    }
    uint32_t start = 0;
    size_t length = fread(&start, 1, sizeof(start), f);
    bool failed = ferror(f);
    fclose(f);
    if (failed) {
        return false;
    }
    // The header is written last, and until then there are zeros.
    return length == sizeof(start) && start != 0 ? file_rename(new_path, file) : remove_file(new_path);
}

bool own_background_recover (const char *file, const char *folder) {
    char new_path[PATH_LENGTH];
    own_background_new_path(file, new_path);
    file_state_t new_state = file_get_state(new_path, NULL);
    file_state_t state = file_get_state(file, NULL);
    if (new_state == FILE_ERROR || state == FILE_ERROR) {
        return false;
    }
    if (state == FILE_MISSING) {
        return new_state == FILE_MISSING || finish_or_undo(file, new_path);
    }
    return drop_second_names(file, folder)
        && (new_state == FILE_MISSING || (file_drop_second_name(new_path, file) && remove_file(new_path)));
}

bool own_background_move (const char *file, const char *folder) {
    if (file_is_missing(file)) {
        return true;
    }
    directory_create((char *)folder);
    for (int i = 1; i <= FILES_MAX; i++) {
        char path[PATH_LENGTH];
        get_path(folder, i, path);
        // After a read error it could be there, and a rename would replace it.
        if (file_is_missing(path)) {
            return file_rename(file, path);
        }
    }
    return false;
}

bool own_background_swap (const char *file, const char *folder, bool keep, bool (*save_name) (void *arg, bool is_new), void *arg) {
    char new_path[PATH_LENGTH];
    own_background_new_path(file, new_path);
    // With the wrong name, the next change could delete a picture that is nowhere else.
    bool ok = save_name(arg, false)
        && (keep ? own_background_move(file, folder) : remove_file(file))
        && file_rename(new_path, file);
    if (ok) {
        save_name(arg, true);
    } else {
        own_background_recover(file, folder);
    }
    return ok;
}
