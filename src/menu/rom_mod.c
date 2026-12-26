/**
 * @file rom_mod.c
 * @brief Mods and translations, applied to a ROM in cartridge memory
 * @ingroup menu
 */

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "flashcart/flashcart_utils.h"
#include "rom_mod.h"
#include "utils/fs.h"

#define MODS_DIRECTORY  "menu/mods"
#define PATCH_EXTENSION ".ips"
#define ROM_EXTENSION   ".z64"    // Both are equally long
#define EXTENSION_LENGTH (4)
#define ROM_BASE        (0x10000000)
#define ROM_MAX_SIZE    ((64 * 1024 * 1024) - (128 * 1024))     /**< The SC64 has the rest in flash memory */
#define PAGE_SIZE       (16 * 1024)
#define READ_SIZE       (32 * 1024)

/** Changes collect in a copy of one page, as cartridge memory can't be written byte by byte. */
typedef struct {
    uint8_t *data;
    uint32_t address;
    bool loaded;
} page_t;

static void page_flush (page_t *page) {
    if (page->loaded) {
        pi_dma_write_data(page->data, (void *)(uintptr_t)(ROM_BASE + page->address), PAGE_SIZE);
        page->loaded = false;
    }
}

/** Returns where to write `offset`, and how many bytes fit after it. A page that is overwritten from its start for `size` bytes may not need its old data. */
static uint8_t *page_at (page_t *page, uint32_t offset, uint32_t size, uint32_t *space) {
    uint32_t address = offset - (offset % PAGE_SIZE);
    if (!page->loaded || page->address != address) {
        page_flush(page);
        if (offset != address || size < PAGE_SIZE) {
            pi_dma_read_data((void *)(uintptr_t)(ROM_BASE + address), page->data, PAGE_SIZE);
        }
        page->address = address;
        page->loaded = true;
    }
    *space = PAGE_SIZE - (offset - address);
    return page->data + (offset - address);
}

static bool read_number (FILE *f, int bytes, uint32_t *out) {
    uint8_t data[4];
    if (fread(data, 1, bytes, f) != (size_t)bytes) {
        return false;
    }
    *out = 0;
    for (int i = 0; i < bytes; i++) {
        *out = (*out << 8) | data[i];
    }
    return true;
}

static rom_mod_err_t apply (FILE *f, page_t *page) {
    char magic[5];
    if (fread(magic, 1, sizeof(magic), f) != sizeof(magic)) {
        return ROM_MOD_ERR_FORMAT;
    }
    bool wide = memcmp(magic, "IPS32", 5) == 0;
    if (!wide && memcmp(magic, "PATCH", 5) != 0) {
        return ROM_MOD_ERR_FORMAT;
    }
    uint32_t end = wide ? 0x45454F46 : 0x454F46;    // "EEOF" or "EOF"

    while (true) {
        uint32_t offset, size, value = 0;
        if (!read_number(f, wide ? 4 : 3, &offset)) {
            return ROM_MOD_ERR_READ;
        }
        if (offset == end) {
            page_flush(page);
            return ROM_MOD_OK;
        }
        if (!read_number(f, 2, &size)) {
            return ROM_MOD_ERR_READ;
        }
        bool repeat = size == 0;
        if (repeat && (!read_number(f, 2, &size) || !read_number(f, 1, &value))) {
            return ROM_MOD_ERR_READ;
        }
        if (offset > ROM_MAX_SIZE || size > ROM_MAX_SIZE - offset) {
            return ROM_MOD_ERR_FORMAT;
        }

        while (size > 0) {
            uint32_t length;
            uint8_t *data = page_at(page, offset, size, &length);
            if (length > size) {
                length = size;
            }
            if (repeat) {
                memset(data, (int)value, length);
            } else if (fread(data, 1, length, f) != length) {
                return ROM_MOD_ERR_READ;
            }
            offset += length;
            size -= length;
        }
    }
}

/** Path of a mod, or of the folder for a ROM without a name. */
static bool make_path (char *path, size_t size, const char *storage_prefix, uint64_t check_code, const char *name, const char *extension) {
    int length = snprintf(path, size, "%s%s/%016llX%s%s%s", storage_prefix, MODS_DIRECTORY, (unsigned long long)check_code,
        name ? "/" : "", name ? name : "", extension);
    return length > 0 && (size_t)length < size;
}

char *rom_mod_get_rom_path (const char *storage_prefix, uint64_t check_code, const char *name) {
    char path[256];
    return make_path(path, sizeof(path), storage_prefix, check_code, name, ROM_EXTENSION) && file_exists(path) ? strdup(path) : NULL;
}

rom_mod_err_t rom_mod_apply (const char *storage_prefix, uint64_t check_code, const char *name) {
    char path[256];
    FILE *f = make_path(path, sizeof(path), storage_prefix, check_code, name, PATCH_EXTENSION) ? fopen(path, "rb") : NULL;
    if (!f) {
        return ROM_MOD_ERR_MISSING;
    }
    setvbuf(f, NULL, _IOFBF, READ_SIZE);

    page_t page = { .data = memalign(16, PAGE_SIZE) };
    rom_mod_err_t err = page.data ? apply(f, &page) : ROM_MOD_ERR_READ;
    free(page.data);
    fclose(f);
    return err;
}

static int compare_names (const void *a, const void *b) {
    return strcasecmp(a, b);
}

int rom_mod_list (const char *storage_prefix, uint64_t check_code, rom_mod_name_t **names) {
    *names = NULL;
    char path[256];
    if (!make_path(path, sizeof(path), storage_prefix, check_code, NULL, "")) {
        return 0;
    }

    int count = 0;
    dir_t info;
    for (int result = dir_findfirst(path, &info); result == 0; result = dir_findnext(path, &info)) {
        size_t length = strlen(info.d_name);
        size_t name_length = length - EXTENSION_LENGTH;
        if (info.d_type == DT_DIR || info.d_name[0] == '.' || length <= EXTENSION_LENGTH || name_length >= ROM_MOD_NAME_LENGTH
            || (strcasecmp(info.d_name + name_length, PATCH_EXTENSION) != 0 && strcasecmp(info.d_name + name_length, ROM_EXTENSION) != 0)) {
            continue;
        }
        rom_mod_name_t *more = realloc(*names, (count + 1) * sizeof(**names));
        if (!more) {
            break;
        }
        *names = more;
        memcpy(more[count], info.d_name, name_length);
        more[count++][name_length] = '\0';
    }
    if (count > 1) {
        qsort(*names, count, sizeof(**names), compare_names);
    }
    // A mod can be there as a patch and as a complete ROM.
    int unique = 0;
    for (int i = 0; i < count; i++) {
        if (unique == 0 || strcmp((*names)[i], (*names)[unique - 1]) != 0) {
            memmove((*names)[unique++], (*names)[i], sizeof(**names));
        }
    }
    count = unique;
    return count;
}
