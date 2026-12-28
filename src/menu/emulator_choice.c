/**
 * @file emulator_choice.c
 * @brief Which emulator on the SD card runs a game
 * @ingroup menu
 */

#include <stdio.h>
#include <string.h>

#include "emulator_choice.h"
#include "utils/fs.h"

#define TITLE           "Atomic64 Game Boy"     // In all versions, sometimes with more behind it
#define TITLE_OFFSET    (0x20)
#define TITLE_SIZE      (20)

typedef enum {
    IS_MISSING,
    IS_OTHER,
    IS_ATOMIC,
    IS_UNREADABLE,
} content_t;

bool emulator_choice_is_atomic (const char *title) {
    return memcmp(title, TITLE, strlen(TITLE)) == 0;
}

static content_t look_into (const char *folder, const char *file) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", folder, file);
    file_state_t state = file_get_state(path, NULL);
    if (state != FILE_FOUND) {
        return state == FILE_MISSING ? IS_MISSING : IS_UNREADABLE;
    }
    char header[TITLE_OFFSET + TITLE_SIZE];
    FILE *f = fopen(path, "rb");
    if (!f) {
        return IS_UNREADABLE;
    }
    setbuf(f, NULL);
    size_t length = fread(header, 1, sizeof(header), f);
    bool ok = !ferror(f);
    fclose(f);
    if (!ok) {
        return IS_UNREADABLE;
    }
    return length == sizeof(header) && emulator_choice_is_atomic(header + TITLE_OFFSET) ? IS_ATOMIC : IS_OTHER;
}

emulator_choice_t emulator_choice_game_boy (const char *folder, const char *gb64_file, int setting) {
    content_t own = look_into(folder, EMULATOR_ATOMIC_FILE), other = look_into(folder, gb64_file);
    bool has_other = own == IS_ATOMIC && other == IS_OTHER;
    if (own == IS_ATOMIC && (setting == GAME_BOY_ATOMIC || other == IS_MISSING)) {
        return (emulator_choice_t) { .file = EMULATOR_ATOMIC_FILE, .is_atomic = true, .has_other = has_other };
    }
    return (emulator_choice_t) {
        .file = gb64_file,
        .is_atomic = other == IS_ATOMIC,
        .has_other = has_other,
        .is_unreadable = other == IS_UNREADABLE || (own == IS_UNREADABLE && (setting == GAME_BOY_ATOMIC || other == IS_MISSING)),
    };
}

bool emulator_choice_is_possible (const char *folder) {
    return look_into(folder, EMULATOR_ATOMIC_FILE) == IS_ATOMIC
        && (look_into(folder, "gb.v64") == IS_OTHER || look_into(folder, "gbc.v64") == IS_OTHER);
}
