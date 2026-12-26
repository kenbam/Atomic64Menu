/**
 * @file read_ahead.c
 * @brief Reads a directory before a file in it is needed
 * @ingroup menu
 *
 * The first file opened in a directory of hundreds makes FatFs read all of it at once, which can take 200 ms.
 * This does it over many frames. The sector cache keeps what was read.
 */

#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "read_ahead.h"

#define SLICE_US    (3000)

static char *directory = NULL;
static dir_t info;
static bool reading = false;

bool read_ahead_directory (const char *file_path) {
    uint64_t start = get_ticks_us();
    // Always to the end, libdragon only closes the directory there.
    while (reading) {
        if (get_ticks_us() - start >= SLICE_US) {
            return false;
        }
        reading = dir_findnext(directory, &info) == 0;
    }

    const char *slash = strrchr(file_path, '/');
    size_t length = slash ? slash + 1 - file_path : 0;
    if (length == 0 || (directory && strlen(directory) == length && strncmp(directory, file_path, length) == 0)) {
        return true;
    }

    free(directory);
    directory = strndup(file_path, length);
    if (!directory) {
        return true;
    }
    reading = dir_findfirst(directory, &info) == 0;
    return !reading;
}
