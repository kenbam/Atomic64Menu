/**
 * @file save_copy.c
 * @brief Copy the save of one player for another one
 * @ingroup menu
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "save_copy.h"
#include "utils/fs.h"
#include "utils/safe_file.h"

#define SIZE_MAX_BYTES  (128 * 1024)

bool save_copy_is_there (const char *path) {
    int64_t size;
    return safe_file_check_in_place(path, &size, 1) == FILE_FOUND && size > 0;
}

bool save_copy_is_unused (const char *path) {
    FILE *f = save_copy_is_there(path) ? fopen(path, "rb") : NULL;
    if (!f) {
        return false;
    }
    setbuf(f, NULL);
    uint8_t data[2048];
    bool unused = true;
    size_t length;
    while (unused && (length = fread(data, 1, sizeof(data), f)) > 0) {
        for (size_t i = 0; i < length; i++) {
            unused &= data[i] == 0xFF;
        }
    }
    unused &= !ferror(f);
    fclose(f);
    return unused;
}

/** Returns NULL if the file can't be read. */
static uint8_t *read_file (const char *path, size_t size) {
    uint8_t *data = malloc(size);
    FILE *f = data ? fopen(path, "rb") : NULL;
    bool ok = f && fread(data, 1, size, f) == size && fgetc(f) == EOF && !ferror(f);
    if (f) {
        fclose(f);
    }
    if (!ok) {
        free(data);
        data = NULL;
    }
    return data;
}

static bool is_blank (const uint8_t *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
        if (data[i] != data[0]) {
            return false;
        }
    }
    return data[0] == 0x00 || data[0] == 0xFF;
}

static save_copy_err_t write_copy (const uint8_t *data, size_t size, const char *to) {
    FILE *f = safe_file_open(to);
    if (!f) {
        return SAVE_COPY_ERR_WRITE;
    }
    fwrite(data, 1, size, f);
    bool ok = safe_file_commit(f, to);
    uint8_t *written = ok ? read_file(to, size) : NULL;
    ok = written && memcmp(written, data, size) == 0;
    free(written);
    if (!ok) {
        // There was none before, or an unused one, so this is only the broken copy.
        safe_file_remove(to);
    }
    return ok ? SAVE_COPY_OK : SAVE_COPY_ERR_WRITE;
}

save_copy_err_t save_copy (const char *from, const char *to) {
    int64_t size;
    file_state_t state = safe_file_check_in_place(to, &size, 1);
    if (state == FILE_ERROR) {
        return SAVE_COPY_ERR_READ;
    }
    if (state == FILE_FOUND && size > 0 && !save_copy_is_unused(to)) {
        return SAVE_COPY_ERR_EXISTS;
    }
    if (safe_file_check_in_place(from, &size, 1) != FILE_FOUND || size <= 0 || size > SIZE_MAX_BYTES) {
        return SAVE_COPY_ERR_READ;
    }
    uint8_t *data = read_file(from, size);
    if (!data) {
        return SAVE_COPY_ERR_READ;
    }
    save_copy_err_t err = is_blank(data, size) ? SAVE_COPY_ERR_EMPTY : write_copy(data, size, to);
    free(data);
    return err;
}
