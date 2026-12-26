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
#define NATIVE_IMAGE_H__

static uint8_t transfer_memory[64 * 1024];
static bool has_transfer_memory = false;

void *sector_cache_get_transfer_memory(void) {
    return has_transfer_memory ? transfer_memory : NULL;
}

static void dma_read_raw_async(void *ram_address, uintptr_t pi_address, unsigned long length) {
    memcpy(ram_address, (void *)pi_address, length);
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

static int load(const char *path) {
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
    assert(load(PATHS[0]) == 0);

    write_pack(PACK_MAGIC, COUNT, 8);
    reopen();
    for (int i = 0; i < 2 * COUNT; i++) {
        has_transfer_memory = i >= COUNT;
        assert(load(PATHS[i % COUNT]) == i % COUNT + 1);
    }
    assert(load("sd:/n64 - usa/f-zero x (usa).Z64") == 1);
    assert(load("/other.z64") == 0);

    assert(truncate("menu/covers.pack", 512 * COUNT + 100) == 0);
    reopen();
    assert(load(PATHS[0]) == 1 && load(PATHS[COUNT - 1]) == 0);

    write_pack(PACK_MAGIC, COUNT, COVER_PACK_WIDTH + 1);
    reopen();
    assert(load(PATHS[0]) == 0);

    write_pack(0, COUNT, 8);
    reopen();
    assert(load(PATHS[0]) == 0);

    write_pack(PACK_MAGIC, 0xFFFFFFFF, 8);
    reopen();
    assert(load(PATHS[0]) == 0);

    cover_pack_close();
    unlink("menu/covers.pack");
    assert(rmdir("menu") == 0 && rmdir(dir) == 0);
    return 0;
}
