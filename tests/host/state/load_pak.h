// Loads the file of a whole pak into memory.
#pragma once
#include "host.h"
#include "menu/pak_backup.h"

static inline pak_err_t load_pak (const char *path, uint8_t **data, int *banks) {
    pak_contents_t contents;
    *data = NULL;
    pak_err_t err = pak_file_check(path, &contents, banks);
    if (err == PAK_OK) {
        FILE *f = fopen(path, "rb");
        *data = malloc(*banks * PAK_BANK_SIZE);
        CHECK(f && *data && fread(*data, PAK_BANK_SIZE, *banks, f) == (size_t)*banks && fclose(f) == 0);
    }
    return err;
}
