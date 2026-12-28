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

#include "flaky_file.h"

static uint64_t fake_time = 1;
#define get_ticks_us() (fake_time)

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
static bool background_fails = false;
typedef struct { bool active; uint32_t address; uint32_t end; } background_load_t;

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
    *load = (background_load_t) { true, address, end };
    return true;
}

static void background_load_forget(background_load_t *load) {
    loaded = 0;
    load->end = 0;
    load->active = false;
}

static void background_load_poll(background_load_t *load) {
    if (background_fails) {
        background_load_forget(load);
    }
}

static bool background_load_has(const background_load_t *load, uint32_t offset, uint32_t size) {
    return load->address && (uint64_t)offset + size <= loaded;
}

static void dma_read_raw_async(void *ram_address, uintptr_t pi_address, unsigned long length) {
    memcpy(ram_address, pi_address < 0x20000000 ? cartridge + (pi_address - CARTRIDGE) : (void *)pi_address, length);
}

static void dma_wait(void) {
}

#define data_cache_hit_writeback_invalidate(address, size) ((void)(address))

#include "menu/path.c"
#include "utils/fs.c"

void sound_poll_if_low(void) {}

bool sector_cache_make_directory(const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}
static bool has_no_memory = false;
#define malloc(size) (has_no_memory ? NULL : malloc(size))
static size_t free_memory = 1 << 20;
size_t memory_left(void) { return free_memory; }
#include "cover_pack.c"
#undef malloc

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

/** Pixels of the pack are the number of the cover twice, 0x0101 to 0x0303. */
static bool is_small_cover(const char *path, int number) {
    surface_t *image = cover_pack_load_small(path);
    bool is_good = image && image->width == 4 && image->height == 5;
    for (int i = 0; is_good && i < 20; i++) {
        is_good = ((uint16_t *)((uint8_t *)image->buffer + (i / 4) * image->stride))[i % 4] == (0x0101 * number | 1);
    }
    if (image) {
        surface_free(image);
        free(image);
    }
    return is_good;
}

static void reopen(void) {
    cover_pack_close();
    cover_pack_open("");
}

/** Try like the menu, until there is a cover or it gives up. */
static int load_later(const char *path) {
    int value;
    int tries = 0;
    while ((value = load_cover(path)) == 0 && cover_pack_is_waiting()) {
        assert(++tries < 1000);
        fake_time += RETRY_US;
    }
    return value;
}

static void test_read_errors(void) {
    for (fail_every = 2; fail_every <= 5; fail_every++) {
        reopen();
        int found = 0;
        for (int i = 0; i < 10 * COUNT; i++) {
            found += load_later(PATHS[i % COUNT]) == i % COUNT + 1;
        }
        assert(found == (fail_every == 2 ? 0 : 10 * COUNT));     // Two reads in a row are needed for the index
        assert(load_later("/other.z64") == 0);
    }
    fail_every = 1;
    reopen();
    assert(load_later(PATHS[0]) == 0 && cover_pack_is_unreadable() && !cover_pack_is_missing());
    fail_every = 0;
    assert(load_cover(PATHS[0]) == 0);        // Too early
    fake_time += 100 * 1000000;
    assert(load_cover(PATHS[0]) == 1 && load_cover("/other.z64") == 0 && !cover_pack_is_waiting() && !cover_pack_is_unreadable());
}

static void test_background_errors(void) {
    can_load = background_fails = true;
    reopen();
    assert(load_cover(PATHS[0]) == 1 && loaded > 0);
    cover_pack_poll();
    assert(loaded == 0 && load_cover(PATHS[0]) == 1);     // From the card
    background_fails = false;
    cover_pack_poll();
    assert(loaded == 0);                // Too early
    fake_time += RETRY_US;
    cover_pack_poll();
    assert(loaded > 0);

    // The card fails, and only the first cover is in cartridge memory.
    loaded = 1024;
    fail_every = 1;
    assert(load_cover(PATHS[1]) == 0 && cover_pack_is_waiting());
    assert(load_cover(PATHS[0]) == 1 && !cover_pack_is_waiting());
    assert(load_cover("/other.z64") == 0 && !cover_pack_is_waiting());
    assert(load_later(PATHS[1]) == 0);
    fail_every = 0;
    assert(load_cover(PATHS[1]) == 2);

    // It stops after a few times.
    background_fails = true;
    for (int i = 0; i < 100; i++) {
        fake_time += 100 * 1000000;
        cover_pack_poll();
    }
    background_fails = false;
    cover_pack_poll();
    assert(loaded == 0 && load_cover(PATHS[2]) == 3);
    can_load = false;
}

/** What failed for a moment must not count as a game without a cover. */
static void test_missing(void) {
    reopen();
    for (int i = 0; i < 2; i++) {       // First for the index, then for the cover
        has_no_memory = true;
        assert(load_cover(PATHS[0]) == 0 && !cover_pack_is_missing());
        has_no_memory = false;
        if (i == 0) {
            assert(load_cover(PATHS[0]) == 0 && cover_pack_is_waiting());       // Too early
            fake_time += RETRY_US;
        }
        assert(load_cover(PATHS[0]) == 1 && !cover_pack_is_missing());
    }
    free_memory = KEEP_FREE;    // A cover leaves some for everything else
    assert(load_cover(PATHS[0]) == 0 && !cover_pack_is_missing() && !cover_pack_is_waiting());
    free_memory = 1 << 20;
    assert(load_cover("/other.z64") == 0 && cover_pack_is_missing() && !cover_pack_gave_up());
    loaded = 0;     // From the card
    fail_every = 1;
    assert(load_cover(PATHS[1]) == 0 && !cover_pack_is_missing());
    fake_time += RETRY_US;
    assert(load_later(PATHS[1]) == 0 && cover_pack_is_missing() && cover_pack_gave_up());
    fail_every = 0;
    fake_time += 100 * 1000000;
    assert(load_cover(PATHS[1]) == 2 && !cover_pack_is_missing() && !cover_pack_gave_up());
}

/** The CPU can't write to cartridge memory, so only reads of whole sectors may go there. */
static void test_transfer_memory(void) {
    has_transfer_memory = true;
    memset(transfer_memory, 0xEE, sizeof(transfer_memory));
    assert(truncate("menu/covers.pack", 512 * COUNT + 100) == 0);
    reopen();
    assert(load_cover(PATHS[COUNT - 1]) == 0 && transfer_memory[0] == 0xEE);
    fake_time += 100 * 1000000;
    assert(!cover_pack_load_small(PATHS[COUNT - 1]));
    assert(transfer_memory[0] == 0xEE);
    fake_time += 100 * 1000000;
    covers[0].offset = 700;
    covers[1].offset = 0xFFFFFE00;
    for (int i = 0; i < COUNT; i++) {
        bool is_moved = path_make_key(PATHS[i]) == covers[0].key || path_make_key(PATHS[i]) == covers[1].key;
        int value = is_moved ? load_cover(PATHS[i]) : 0;
        assert(value == 0 || value == 1 || value == 2);
        fake_time += 100 * 1000000;
        is_small_cover(PATHS[i], is_moved ? 1 : 0);
        assert(!is_moved || transfer_memory[0] == 0xEE);
        memset(transfer_memory, 0xEE, sizeof(transfer_memory));
        fake_time += 100 * 1000000;
    }
    has_transfer_memory = false;
}

int main(void) {
    char dir[] = "/tmp/menu_covers_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0 && mkdir("menu", 0700) == 0);

    reopen(); // No pack
    assert(load_cover(PATHS[0]) == 0 && cover_pack_is_missing());

    write_pack(PACK_MAGIC, COUNT, 8);
    reopen();
    for (int i = 0; i < 2 * COUNT; i++) {
        has_transfer_memory = i >= COUNT;
        assert(load_cover(PATHS[i % COUNT]) == i % COUNT + 1);
    }
    assert(load_cover("sd:/n64 - usa/f-zero x (usa).Z64") == 1);
    assert(load_cover("/other.z64") == 0);

    for (int i = 0; i < 2 * COUNT; i++) {
        has_transfer_memory = i >= COUNT;
        assert(is_small_cover(PATHS[i % COUNT], i % COUNT + 1));
    }
    assert(!cover_pack_load_small("/other.z64") && cover_pack_is_missing());
    assert(cover_pack_mix(0xF801, 1, 0xF801, 1) == 0x7801 && cover_pack_mix(0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF) == 0xFFFF);

    // Covers come from cartridge memory as soon as they are there, and from the card before.
    can_load = true;
    reopen();
    assert(load_cover(PATHS[0]) == 1);
    loaded = 512 * 2 + 160;
    memset(cartridge + 512, 9, 512);
    int from_cartridge = 0;
    for (int i = 0; i < COUNT; i++) {
        int value = load_cover(PATHS[i]);
        assert(value == i + 1 || value == 9);
        from_cartridge += value == 9;
    }
    assert(from_cartridge == 1);
    assert(is_small_cover(PATHS[0], 9));
    can_load = false;
    test_missing();
    test_read_errors();
    test_background_errors();

    assert(truncate("menu/covers.pack", 512 * COUNT + 100) == 0);
    reopen();
    assert(load_cover(PATHS[0]) == 1 && load_cover(PATHS[COUNT - 1]) == 0);
    test_transfer_memory();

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
