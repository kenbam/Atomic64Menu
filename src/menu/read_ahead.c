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

#define SLICE_US    (3000)

static char *directory = NULL;
static dir_t info;
static bool reading = false;
static int names = 0;

static void handle_result (int result) {
    reading = result == 0;
    if (reading) {
        config_names_add(names, info.d_name);
    } else if (result == -1) {
        config_names_finish(names);     // Anything else is an error
    }
}

bool read_ahead_directory (const char *file_path) {
    uint64_t start = get_ticks_us();
    // Always to the end, libdragon only closes the directory there.
    while (reading) {
        if (get_ticks_us() - start >= SLICE_US) {
            return false;
        }
        handle_result(dir_findnext(directory, &info));
    }

    const char *slash = strrchr(file_path, '/');
    size_t length = slash ? slash + 1 - file_path : 0;
    bool same = directory && strlen(directory) == length && strncmp(directory, file_path, length) == 0;
    if (length == 0 || config_names_is_known(file_path) || (same && config_names_is_current(names))) {
        return true;
    }

    free(directory);
    directory = strndup(file_path, length);
    if (!directory) {
        return true;
    }
    names = config_names_start(directory);
    handle_result(dir_findfirst(directory, &info));
    return !reading;
}
