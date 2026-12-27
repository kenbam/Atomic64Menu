/**
 * @file blank_save.c
 * @brief The save file of a game that has not saved yet
 * @ingroup utils
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../menu/sound.h"
#include "blank_save.h"
#include "fs.h"
#include "safe_file.h"

/** The default of 1 KB takes one SD command per KB. */
#define WRITE_BUFFER_SIZE   (32 * 1024)

bool blank_save_is (const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    setbuf(f, NULL);
    uint8_t data[2048];
    bool blank = true;
    size_t length;
    while (blank && (length = fread(data, 1, sizeof(data), f)) > 0) {
        for (size_t i = 0; i < length; i++) {
            blank &= data[i] == 0xFF;
        }
    }
    blank &= !ferror(f);
    fclose(f);
    return blank;
}

/** Without a ".tmp": renaming it changes the folder more often, and a power cut could leave two names for the same data. */
static bool write_blank (const char *path, size_t size) {
    FILE *f = fopen(path, "r+b");   // "wb" would write the entry in the folder once more
    if (!f) {
        return false;
    }
    setvbuf(f, NULL, _IOFBF, WRITE_BUFFER_SIZE);
    uint8_t blank[1024];
    memset(blank, 0xFF, sizeof(blank));
    bool ok = true;
    for (size_t written = 0; ok && written < size; written += sizeof(blank)) {
        size_t length = size - written < sizeof(blank) ? size - written : sizeof(blank);
        ok = fwrite(blank, 1, length, f) == length;
    }
    ok = (fclose(f) == 0) && ok;
    sound_poll_if_low();
    return ok;
}

bool blank_save_make_if_missing (const char *path, size_t size) {
    int64_t actual;
    file_state_t state = safe_file_check_in_place(path, &actual, size);
    // A save that can't be read now must not be replaced by a blank one.
    if (state == FILE_ERROR) {
        return false;
    }
    if (state == FILE_FOUND && actual > 0) {
        if (actual >= (int64_t)size || !blank_save_is(path)) {
            return actual == (int64_t)size;
        }
        // Written over in place. Deleting it would change the folder twice.
    } else if (state == FILE_MISSING && !file_create(path)) {
        return false;
    }
    sound_poll_if_low();
    if (!write_blank(path, size)) {
        file_delete(path);
        return false;
    }
    return file_get_state(path, &actual) == FILE_FOUND && actual == (int64_t)size;
}
