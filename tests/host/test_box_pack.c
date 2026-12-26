// Finds pictures in a small pack, with read errors and damaged files.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "flaky_file.h"

#define PATH_H__
static uint64_t path_make_key (const char *path) {
    return strtoull(strrchr(path, '/') + 1, NULL, 10);
}

#include "menu/box_pack.c"

#define GAMES (300)

static void write_pack (uint32_t magic, uint32_t count, long size) {
    FILE *f = fopen("menu/boxes.pack", "wb");
    fwrite(&(header_t) { magic, count }, sizeof(header_t), 1, f);
    for (uint64_t i = 0; i < GAMES; i++) {
        fwrite(&(uint64_t) { i * 10 }, 8, 1, f);
    }
    for (int i = 0; i < GAMES; i++) {
        box_pack_entry_t table[BOX_PACK_PICTURES] = {
            [BOX_PACK_LARGE_BACK] = { 512 * (i + 1), 320, 220 },
            [BOX_PACK_TOP] = { 512, 0, 22 },
            [BOX_PACK_LEFT] = { 513, 158, 22 },
            [BOX_PACK_RIGHT] = { 512, 158, 400 },
        };
        fwrite(table, sizeof(table), 1, f);
    }
    fclose(f);
    if (size > 0) {
        assert(truncate("menu/boxes.pack", size) == 0);
    }
    free(games);
    games = NULL;
    is_missing = has_last_game = false;
}

static file_state_t find (int key, box_pack_picture_t picture, box_pack_entry_t *entry) {
    char directory[32];
    snprintf(directory, sizeof(directory), "metadata/%d", key);
    return box_pack_find("", directory, picture, entry);
}

int main (void) {
    char folder[] = "/tmp/box_pack_XXXXXX";
    assert(mkdtemp(folder) && chdir(folder) == 0 && system("mkdir menu") == 0);
    box_pack_entry_t entry;

    assert(find(10, BOX_PACK_LARGE_BACK, &entry) == FILE_MISSING && is_missing);

    write_pack(PACK_MAGIC, GAMES, 0);
    for (int i = 0; i < GAMES; i++) {
        assert(find(i * 10, BOX_PACK_LARGE_BACK, &entry) == FILE_FOUND);
        assert(entry.offset == 512u * (i + 1) && entry.width == 320 && entry.height == 220);
        assert(find(i * 10, BOX_PACK_LARGE_TOP, &entry) == FILE_MISSING);
        assert(find((i * 10) + 5, BOX_PACK_LARGE_BACK, &entry) == FILE_MISSING);
    }
    assert(find(20, BOX_PACK_TOP, &entry) == FILE_MISSING);
    assert(find(20, BOX_PACK_LEFT, &entry) == FILE_MISSING);
    assert(find(20, BOX_PACK_RIGHT, &entry) == FILE_MISSING);
    FILE *file = box_pack_open();
    assert(file);
    fclose(file);

    // The same numbers are in test_make_box_pack.py.
    const uint32_t pixels[] = { 1, 2, 0xFFFFFFFF };
    box_pack_checksum_t checksum = { 0 };
    box_pack_add_to_checksum(&checksum, pixels, 8);
    box_pack_add_to_checksum(&checksum, pixels + 2, 4);
    assert(checksum.sum == 6);

    // It never takes an error for a missing picture, and works again afterwards.
    write_pack(PACK_MAGIC, GAMES, 0);
    int found = 0;
    fail_every = 3;
    for (int i = 0; i < GAMES; i++) {
        file_state_t state = find(i * 10, BOX_PACK_LARGE_BACK, &entry);
        assert(state == FILE_ERROR || (state == FILE_FOUND && entry.offset == 512u * (i + 1)));
        found += state == FILE_FOUND;
    }
    fail_every = 0;
    assert(found > GAMES / 2 && find(0, BOX_PACK_LARGE_BACK, &entry) == FILE_FOUND);

    write_pack(PACK_MAGIC + 1, GAMES, 0);
    assert(find(10, BOX_PACK_LARGE_BACK, &entry) == FILE_MISSING && is_missing);
    write_pack(PACK_MAGIC, MAX_GAMES + 1, 0);
    assert(find(10, BOX_PACK_LARGE_BACK, &entry) == FILE_MISSING && is_missing);
    write_pack(PACK_MAGIC, GAMES, 5);
    assert(find(10, BOX_PACK_LARGE_BACK, &entry) == FILE_MISSING && is_missing);
    write_pack(PACK_MAGIC, GAMES, 1000);
    assert(find(10, BOX_PACK_LARGE_BACK, &entry) == FILE_MISSING && is_missing);
    write_pack(PACK_MAGIC, GAMES, 8 + (GAMES * 8) + 200);
    assert(find(10, BOX_PACK_LARGE_BACK, &entry) != FILE_FOUND);

    free(games);
    assert(chdir("/") == 0);
    return 0;
}
