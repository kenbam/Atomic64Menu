/**
 * @file read_ahead.c
 * @brief Reads a directory before a file in it is needed
 * @ingroup menu
 *
 * The first file opened in a directory of hundreds makes FatFs read all of it at once, which can take 200 ms.
 * This does it over many frames. The sector cache keeps what was read, and config_names.c which settings files there are.
 */

#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "read_ahead.h"
#include "utils/config_names.h"
#include "utils/fs.h"

#define SLICE_US    (3000)

static char *path = NULL;           // Of the directory, with a slash at the end
static directory_t directory;
static bool reading = false;
static int names = 0;

static void handle_result (directory_result_t result) {
    reading = result == DIRECTORY_MORE;
    if (reading) {
        config_names_add(names, directory.name);
    } else if (result == DIRECTORY_COMPLETE) {
        config_names_finish(names);     // Anything else is an error
    }
}

bool read_ahead_directory (const char *file_path) {
    uint64_t start = get_ticks_us();
    while (reading) {
        if (get_ticks_us() - start >= SLICE_US) {
            return false;
        }
        handle_result(directory_next(&directory));
    }

    const char *slash = strrchr(file_path, '/');
    size_t length = slash ? slash + 1 - file_path : 0;
    bool same = path && strlen(path) == length && strncmp(path, file_path, length) == 0;
    if (length == 0 || config_names_is_known(file_path) || (same && config_names_is_current(names))) {
        return true;
    }

    free(path);
    path = strndup(file_path, length);
    if (!path) {
        return true;
    }
    names = config_names_start(path);
    handle_result(directory_first(&directory, path));
    return !reading;
}
