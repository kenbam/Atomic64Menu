// Mods made of random changes must give the same ROM as changing it directly.
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DT_DIR 2
typedef struct {
    char d_name[256];
    int d_type;
} dir_t;

static const dir_t *files;

static int dir_findnext (const char *path, dir_t *info) {
    if (!files->d_name[0]) {
        return -1;
    }
    *info = *files++;
    return 0;
}

static int dir_findfirst (const char *path, dir_t *info) {
    assert(strcmp(path, "sd:/menu/mods/0123456789ABCDEF") == 0);
    return dir_findnext(path, info);
}

static uint8_t rom[64 * 1024 * 1024];
static uint8_t expected[sizeof(rom)];

#define FLASHCART_UTILS_H__
static void pi_dma_read_data (void *src, void *dst, size_t length) {
    size_t address = (uintptr_t)src - 0x10000000;
    assert(address % 2 == 0 && address + length <= sizeof(rom));
    memcpy(dst, rom + address, length);
}

static void pi_dma_write_data (void *src, void *dst, size_t length) {
    size_t address = (uintptr_t)dst - 0x10000000;
    assert(address % 2 == 0 && (uintptr_t)src % 8 == 0 && address + length <= sizeof(rom));
    memcpy(rom + address, src, length);
}

static char renamed_to[256];
static const char *existing = "";

static char *file_basename (char *path) {
    return strrchr(path, '/') + 1;
}

static int64_t file_get_size (char *path) {
    return -1;
}

static bool directory_create (char *path) {
    assert(strcmp(path, "sd:/menu/mods/0123456789ABCDEF") == 0);
    return false;
}

static bool file_is_missing (const char *path) {
    return strcmp(path, existing) != 0;
}

static bool file_rename (const char *old_path, const char *new_path) {
    assert(strcmp(old_path, "sd:/A/My Hack.ips") == 0);
    strcpy(renamed_to, new_path);
    return true;
}

static bool file_exists (char *path) {
    return strcmp(path, "sd:/menu/mods/0123456789ABCDEF/Full.z64") == 0;
}

#include "menu/rom_mod.c"

static FILE *file;

static void put (uint32_t value, int bytes) {
    while (bytes--) {
        fputc((value >> (bytes * 8)) & 0xFF, file);
    }
}

static float last_progress;

static void note_progress (float progress) {
    assert(progress >= last_progress && progress <= 1.0f);
    last_progress = progress;
}

static rom_mod_err_t run (void) {
    static uint8_t data[PAGE_SIZE] __attribute__((aligned(16)));
    page_t page = { .data = data };
    long size = ftell(file);
    rewind(file);
    last_progress = 0.0f;
    rom_mod_err_t err = apply(file, &page, size, note_progress);
    fclose(file);
    return err;
}

int main (void) {
    srand(1);
    for (size_t i = 0; i < sizeof(rom); i++) {
        rom[i] = expected[i] = rand();
    }

    for (int round = 0; round < 40; round++) {
        bool wide = round % 2;
        uint32_t limit = wide ? ROM_MAX_SIZE : 1 << 24;
        file = tmpfile();
        fputs(wide ? "IPS32" : "PATCH", file);
        uint32_t offset = 0;
        for (int i = 0; i < 300; i++) {
            uint32_t size = 1 + rand() % (i % 10 ? 40 : 65535);
            offset = rand() % 3 ? offset + rand() % 5000 : (uint32_t)rand() % limit;
            if (offset > limit - size) {
                offset = limit - size;
            }
            if (offset == (wide ? 0x45454F46 : 0x454F46)) {
                offset--;
            }
            put(offset, wide ? 4 : 3);
            bool repeat = rand() % 4 == 0;
            put(repeat ? 0 : size, 2);
            if (repeat) {
                int value = rand() & 0xFF;
                put(size, 2);
                put(value, 1);
                memset(expected + offset, value, size);
            } else {
                for (uint32_t j = 0; j < size; j++) {
                    expected[offset + j] = rand();
                    fputc(expected[offset + j], file);
                }
            }
            offset += size;
        }
        fputs(wide ? "EEOF" : "EOF", file);
        assert(run() == ROM_MOD_OK);
        assert(memcmp(rom, expected, sizeof(rom)) == 0);
    }

    // Damaged files
    file = tmpfile(); fputs("nothing", file); assert(run() == ROM_MOD_ERR_FORMAT);
    file = tmpfile(); fputs("PA", file); assert(run() == ROM_MOD_ERR_FORMAT);
    file = tmpfile(); fputs("PATCH", file); assert(run() == ROM_MOD_ERR_READ);
    file = tmpfile(); fputs("PATCH", file); put(16, 3); put(100, 2); put(0, 4); assert(run() == ROM_MOD_ERR_READ);
    file = tmpfile(); fputs("IPS32", file); put(ROM_MAX_SIZE, 4); put(1, 2); put(0, 1); assert(run() == ROM_MOD_ERR_FORMAT);
    file = tmpfile(); fputs("IPS32", file); put(0xFFFFFFFF, 4); put(2, 2); put(0, 2); assert(run() == ROM_MOD_ERR_FORMAT);
    assert(memcmp(rom, expected, sizeof(rom)) == 0);

    dir_t list[] = { { "zelda.ips", 1 }, { "Full.z64", 1 }, { "Full.ips", 1 }, { "Beta.IPS", 1 }, { "folder.ips", DT_DIR }, { "._x.ips", 1 }, { ".ips", 1 }, { "a", 1 }, { "readme.txt", 1 }, { "", 0 } };
    files = list;
    rom_mod_name_t *names;
    assert(rom_mod_list("sd:/", 0x0123456789ABCDEF, &names) == 3);
    assert(strcmp(names[0], "Beta") == 0 && strcmp(names[1], "Full") == 0 && strcmp(names[2], "zelda") == 0);
    char *path = rom_mod_get_rom_path("sd:/", 0x0123456789ABCDEF, "Full");
    assert(path);
    free(path);
    assert(!rom_mod_get_rom_path("sd:/", 0x0123456789ABCDEF, "zelda"));
    free(names);

    rom_mod_name_t name;
    assert(rom_mod_add("sd:/", 0x0123456789ABCDEF, "sd:/A/My Hack.ips", name));
    assert(strcmp(name, "My Hack") == 0 && strcmp(renamed_to, "sd:/menu/mods/0123456789ABCDEF/My Hack.ips") == 0);
    existing = renamed_to;
    assert(!rom_mod_add("sd:/", 0x0123456789ABCDEF, "sd:/A/My Hack.ips", name));
    // The complete ROM of the same mod
    existing = "sd:/menu/mods/0123456789ABCDEF/My Hack.z64";
    assert(!rom_mod_add("sd:/", 0x0123456789ABCDEF, "sd:/A/My Hack.ips", name));
    assert(rom_mod_apply("/nowhere/", 1, "x", NULL) == ROM_MOD_ERR_MISSING);
    return 0;
}
