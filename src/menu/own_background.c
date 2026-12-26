/**
 * @file own_background.c
 * @brief Keeps a background picture when another one takes its place
 * @ingroup menu
 */

#include <stdio.h>

#include "own_background.h"
#include "utils/fs.h"

#define FILES_MAX   (99)

bool own_background_move (const char *file, const char *folder) {
    if (file_is_missing(file)) {
        return true;
    }
    directory_create((char *)folder);
    for (int i = 1; i <= FILES_MAX; i++) {
        char number[8] = "", path[256];
        if (i > 1) {
            snprintf(number, sizeof(number), " %d", i);
        }
        snprintf(path, sizeof(path), "%s/Your own%s" OWN_BACKGROUND_EXTENSION, folder, number);
        // After a read error it could be there, and a rename would replace it.
        if (file_is_missing(path)) {
            return file_rename(file, path);
        }
    }
    return false;
}
