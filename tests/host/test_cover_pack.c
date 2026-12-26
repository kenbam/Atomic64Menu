#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <surface.h>

bool native_image_read_pixels(FILE *f, surface_t *image, size_t offset, size_t size) {
    return fread((uint8_t *)image->buffer + offset, 1, size, f) == size;
}
#define MENU_NATIVE_IMAGE_H__
#define BACKGROUND_LOAD_H__
#define ROM_PRELOAD_H__

static uint8_t transfer_memory[64 * 1024];
static bool has_transfer_memory = false;

void *sector_cache_get_transfer_memory(void) {
    return has_transfer_memory ? transfer_memory : NULL;
}

// The first `loaded` bytes of the pack are in cartridge memory.
#define CARTRIDGE 0x13000000
static uint8_t cartridge[4096];
static bool can_load = false;
static uint32_t loaded = 0;
typedef struct { bool active; uint32_t address; } background_load_t;

static bool background_read_is_available(void) {
    return can_load;
}

static uint32_t rom_preload_reserve(uint32_t size) {
    return CARTRIDGE;
}

static bool background_load_open(background_load_t *load, const char *path, uint32_t address, uint32_t start, uint32_t end, bool byte_swap) {
    FILE *f = fopen(path, "rb");
    assert(f && address == CARTRIDGE && start == 0 && end % 512 == 0);
    loaded = fread(cartridge, 1, sizeof(cartridge), f);
    fclose(f);
    *load = (background_load_t) { true, address };
    return true;
}

static void background_load_poll(background_load_t *load) {
}

static bool background_load_has(const background_load_t *load, uint32_t offset, uint32_t size) {
    return load->address && offset + size <= loaded;
}

static void background_load_forget(background_load_t *load) {
    loaded = 0;
}

static void dma_read_raw_async(void *ram_address, uintptr_t pi_address, unsigned long length) {
    memcpy(ram_address, pi_address < 0x20000000 ? cartridge + (pi_address - CARTRIDGE) : (void *)pi_address, length);
}

static void dma_wait(void) {
}

#include "menu/path.c"
#include "utils/fs.c"
#include "cover_pack.c"

static const char *PATHS[] = {"/N64 - USA/F-Zero X (USA).z64", "/a.z64", "/N64 - JP/Zelda.n64"};
#define COUNT 3

static int by_key(const void *a, const void *b) {
    return compare_keys(&((const cover_t *)a)->key, b);
}

/** Numbers are in the byte order of the PC. Cover i has i + 1 in every byte. */
static void write_pack(uint32_t magic, uint32_t count, int width) {
    cover_t index[COUNT];
    for (int i = 0; i < COUNT; i++) {
        index[i] = (cover_t) { path_make_key(PATHS[i]), 512 * (i + 1), width, 10 };
    }
    qsort(index, COUNT, sizeof(*index), by_key);
    header_t header = {magic, count};
    FILE *f = fopen("menu/covers.pack", "wb");
    assert(f && fwrite(&header, sizeof(header), 1, f) == 1 && fwrite(index, sizeof(index), 1, f) == 1);
    for (int i = 0; i < COUNT; i++) {
        uint8_t pixels[512];
        memset(pixels, i + 1, sizeof(pixels));
        assert(fseek(f, 512 * (i + 1), SEEK_SET) == 0 && fwrite(pixels, sizeof(pixels), 1, f) == 1);
    }
    assert(fclose(f) == 0);
}

static int load_cover(const char *path) {
    surface_t *image = cover_pack_load(path);
    if (!image) {
        return 0;
    }
    int value = ((uint8_t *)image->buffer)[image->height * image->stride - 1];
    surface_free(image);
    free(image);
    return value;
}

static void reopen(void) {
    cover_pack_close();
    cover_pack_open("");
}

int main(void) {
    char dir[] = "/tmp/menu_covers_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0 && mkdir("menu", 0700) == 0);

    reopen(); // No pack
    assert(load_cover(PATHS[0]) == 0);

    write_pack(PACK_MAGIC, COUNT, 8);
    reopen();
    for (int i = 0; i < 2 * COUNT; i++) {
        has_transfer_memory = i >= COUNT;
        assert(load_cover(PATHS[i % COUNT]) == i % COUNT + 1);
    }
    assert(load_cover("sd:/n64 - usa/f-zero x (usa).Z64") == 1);
    assert(load_cover("/other.z64") == 0);

    // Covers come from cartridge memory as soon as they are there, and from the card before.
    can_load = true;
    reopen();
    loaded = 512 * 2 + 160;
    memset(cartridge + 512, 9, 512);
    int from_cartridge = 0;
    for (int i = 0; i < COUNT; i++) {
        int value = load_cover(PATHS[i]);
        assert(value == i + 1 || value == 9);
        from_cartridge += value == 9;
    }
    assert(from_cartridge == 1);

    assert(truncate("menu/covers.pack", 512 * COUNT + 100) == 0);
    reopen();
    assert(load_cover(PATHS[0]) == 1 && load_cover(PATHS[COUNT - 1]) == 0);

    write_pack(PACK_MAGIC, COUNT, COVER_PACK_WIDTH + 1);
    reopen();
    assert(load_cover(PATHS[0]) == 0);

    write_pack(0, COUNT, 8);
    reopen();
    assert(load_cover(PATHS[0]) == 0);

    write_pack(PACK_MAGIC, 0xFFFFFFFF, 8);
    reopen();
    assert(load_cover(PATHS[0]) == 0);

    cover_pack_close();
    unlink("menu/covers.pack");
    assert(rmdir("menu") == 0 && rmdir(dir) == 0);
    return 0;
}
