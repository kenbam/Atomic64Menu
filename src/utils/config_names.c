/**
 * @file config_names.c
 * @brief Which games of a folder have a settings file
 * @ingroup utils
 */

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include "config_names.h"

#define NAMES_MAX   (256)

static char folder[256];
static uint32_t names[NAMES_MAX];   // Hashes. A wrong match only costs a search
static int count = 0;
static bool complete = false;
static int reading = 0;             // Number of the last start

static size_t get_folder_length (const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? (size_t)(slash - path) : 0;
}

/** Hash of the name without .ini or .ini.tmp, or false if it has neither. The card ignores case. */
static bool hash_name (const char *name, uint32_t *hash) {
    size_t length = strlen(name);
    if (length > 4 && strcasecmp(name + length - 4, ".tmp") == 0) {
        length -= 4;
    }
    if (length < 4 || strncasecmp(name + length - 4, ".ini", 4) != 0) {
        return false;
    }
    *hash = 2166136261u;
    for (size_t i = 0; i < length - 4; i++) {
        *hash = (*hash ^ (uint8_t)tolower((unsigned char)name[i])) * 16777619u;
    }
    return true;
}

int config_names_start (const char *path) {
    size_t length = strlen(path);
    if (length > 0 && path[length - 1] == '/') {
        length--;
    }
    count = 0;
    complete = false;
    folder[0] = '\0';
    if (length < sizeof(folder)) {
        memcpy(folder, path, length);
        folder[length] = '\0';
    }
    return ++reading;
}

void config_names_forget (void) {
    config_names_start("");
}

static void add_name (const char *name) {
    uint32_t hash;
    if (!folder[0] || !hash_name(name, &hash)) {
        return;
    }
    if (count == NAMES_MAX) {
        folder[0] = '\0';
        return;
    }
    names[count++] = hash;
}

void config_names_add (int number, const char *name) {
    if (number == reading) {
        add_name(name);
    }
}

void config_names_finish (int number) {
    if (number == reading) {
        complete = folder[0] != '\0';
    }
}

static bool is_in_folder (const char *path) {
    size_t length = get_folder_length(path);
    return folder[0] && strlen(folder) == length && memcmp(folder, path, length) == 0;
}

bool config_names_is_current (int number) {
    return number == reading;
}

bool config_names_is_known (const char *file_path) {
    return complete && is_in_folder(file_path);
}

bool config_names_is_missing (const char *ini_path) {
    uint32_t hash;
    if (!complete || !is_in_folder(ini_path) || !hash_name(ini_path + get_folder_length(ini_path) + 1, &hash)) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        if (names[i] == hash) {
            return false;
        }
    }
    return true;
}

void config_names_written (const char *ini_path) {
    // Also while the folder is being read, which may be past the place of the new file.
    if (is_in_folder(ini_path) && (!complete || config_names_is_missing(ini_path))) {
        add_name(ini_path + get_folder_length(ini_path) + 1);
    }
}
