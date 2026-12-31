/**
 * @file emulator_place.c
 * @brief The file in which an emulator keeps the player's place in a game
 * @ingroup menu
 */

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fatfs/ff.h>
#include <rdk.h>

#include "emulator_place.h"
#include "flashcart/flashcart.h"
#include "flashcart/flashcart_utils.h"
#include "suspend/resident/layout.h"
#include "suspended_game.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/random_seed.h"
#include "utils/utils.h"

#define NOTE_MARK           (0x504C4143)    // PLAC
#define FILE_MARK           (0x41363450)    // A64P
#define SLOT_MARK           (0x534C4F54)    // SLOT
#define FORMAT_VERSION      (1)
#define PLACE_SIZE          (0x30000)
#define SLOTS               (2)             // The emulator writes the older one, so a power cut leaves the other
#define SLOT_SECTORS        (1 + (PLACE_SIZE / FS_SECTOR_SIZE))
#define FILE_SECTORS        (1 + (SLOTS * SLOT_SECTORS))
#define FILE_SIZE           (FILE_SECTORS * FS_SECTOR_SIZE)

// Behind every game that such an emulator can play
#define NOTE_ADDRESS        (0x10800000)
#define TABLE_ADDRESS       (NOTE_ADDRESS + 0x200)
#define FILE_ADDRESS        (NOTE_ADDRESS + 0x1000)
#define PIECE_SIZE          (32 * 1024)
#define PATH_LENGTH         (160)

#ifndef CART_POINTER
#define CART_POINTER(address)   ((void *) (address))
#endif

_Static_assert(TABLE_ADDRESS + (FILE_SECTORS * sizeof(uint32_t)) <= FILE_ADDRESS, "The table is too large");
_Static_assert(FILE_ADDRESS + FILE_SIZE <= STATE_CART_ADDRESS, "A suspended game may wait there");

typedef struct {
    uint32_t mark, version, goes_on, now, sectors, id[2], table_sum, rest[7], sum;
} note_t;

typedef struct {
    uint32_t mark, version, id[2], slot_sectors, rest[10], sum;
} file_head_t;

typedef struct {
    uint32_t mark, count, id[2], size, body_sum[2], game_sum[2], layout, when, picture, picture_size, emulator, rest, sum;
} slot_t;

_Static_assert(sizeof(note_t) == 64 && sizeof(file_head_t) == 64 && sizeof(slot_t) == 64, "The emulators have the same");


static uint32_t get_sum (const void *head) {
    const uint32_t *words = head;
    uint32_t sum = FNV1A_32_OFFSET_BASIS;
    for (int i = 0; i < 15; i++) {
        sum = (sum ^ words[i]) * FNV1A_32_PRIME;
    }
    return sum;
}

/** 27 letters, see save_history.c for the reason. */
static bool get_path (const char *id, const char *extension, char out[PATH_LENGTH]) {
    const char *folder = suspended_game_get_folder();
    return folder[0] && id[0] && snprintf(out, PATH_LENGTH, "%s/GAME-%016llX.%s", folder, (unsigned long long) (fnv1a64_str(id)), extension) < PATH_LENGTH;
}

static bool read_at (FIL *file, uint32_t sector, void *out, size_t size) {
    UINT done;
    return f_lseek(file, sector * FS_SECTOR_SIZE) == FR_OK && f_read(file, out, size, &done) == FR_OK && done == size;
}

typedef enum { PLACE_FILE_OK, PLACE_FILE_MISSING, PLACE_FILE_DAMAGED, PLACE_FILE_ERROR } place_file_t;

static place_file_t look (const char *path, file_head_t *head, emulator_place_t *place) {
    *place = (emulator_place_t) { 0 };
    int64_t size;
    file_state_t state = file_get_state(path, &size);
    if (state != FILE_FOUND) {
        return state == FILE_MISSING ? PLACE_FILE_MISSING : PLACE_FILE_ERROR;
    }
    if (size != FILE_SIZE) {
        return PLACE_FILE_DAMAGED;
    }
    FIL file;
    if (f_open(&file, strip_fs_prefix((char *) (path)), FA_READ) != FR_OK) {
        return PLACE_FILE_ERROR;
    }
    place_file_t result = PLACE_FILE_ERROR;
    slot_t slots[SLOTS];
    if (read_at(&file, 0, head, sizeof(*head)) && read_at(&file, 1, &slots[0], sizeof(slots[0])) && read_at(&file, 1 + SLOT_SECTORS, &slots[1], sizeof(slots[1]))) {
        bool fits = head->mark == FILE_MARK && head->version == FORMAT_VERSION && head->slot_sectors == SLOT_SECTORS && head->sum == get_sum(head);
        result = fits ? PLACE_FILE_OK : PLACE_FILE_DAMAGED;
        uint32_t count = 0;
        for (int i = 0; fits && i < SLOTS; i++) {
            const slot_t *slot = &slots[i];
            bool used = slot->mark == SLOT_MARK && slot->sum == get_sum(slot) && slot->id[0] == head->id[0] && slot->id[1] == head->id[1];
            if (used && (!place->found || (int32_t) (slot->count - count) > 0)) {
                *place = (emulator_place_t) { .found = true, .when = slot->when };
                count = slot->count;
            }
        }
    }
    f_close(&file);
    return result;
}

/** Everything in it is written, because the sectors still have what was deleted there. */
static bool create (const char *id, const char *path, uint8_t *piece, file_head_t *head) {
    char new_path[PATH_LENGTH];
    if (!get_path(id, "tmp", new_path)) {
        return false;
    }
    directory_create((char *) (suspended_game_get_folder()));
    *head = (file_head_t) { .mark = FILE_MARK, .version = FORMAT_VERSION, .id = { random_seed(), random_seed() }, .slot_sectors = SLOT_SECTORS };
    head->sum = get_sum(head);
    FIL file;
    if (!file_recreate(new_path) || f_open(&file, strip_fs_prefix(new_path), FA_WRITE) != FR_OK) {
        return false;
    }
    memset(piece, 0, PIECE_SIZE);
    memcpy(piece, head, sizeof(*head));
    bool written = true;
    for (uint32_t offset = 0; written && offset < FILE_SIZE; offset += PIECE_SIZE) {
        UINT size = MIN(PIECE_SIZE, FILE_SIZE - offset), done;
        written = f_write(&file, piece, size, &done) == FR_OK && done == size;
        memset(piece, 0, sizeof(*head));
    }
    written = f_close(&file) == FR_OK && written;
    if (!written || !file_rename(new_path, path)) {
        file_delete(new_path);
        return false;
    }
    return true;
}

static bool load (const char *path) {
    FIL file;
    if (f_open(&file, strip_fs_prefix((char *) (path)), FA_READ) != FR_OK) {
        return false;
    }
    bool ok = true;
    for (uint32_t offset = 0; ok && offset < FILE_SIZE; offset += PIECE_SIZE) {
        UINT size = MIN(PIECE_SIZE, FILE_SIZE - offset), done;
        ok = fatfs_read_to_cart(&file, CART_POINTER(FILE_ADDRESS + offset), size, &done) == FR_OK && done == size;
    }
    f_close(&file);
    return ok;
}

/** The emulator writes to these sectors, so all of them have to be known. */
static bool write_table (const char *path, uint32_t *table, uint32_t *sum) {
    memset(table, 0, FILE_SECTORS * sizeof(uint32_t));
    if (fatfs_get_file_sectors((char *) (path), table, ADDRESS_TYPE_MEM, FILE_SECTORS, NULL)) {
        return false;
    }
    uint32_t a = 0, b = 0;
    for (int i = 0; i < FILE_SECTORS; i++) {
        if (table[i] == 0) {
            return false;
        }
        a += table[i];
        b += a;
    }
    *sum = b;
    size_t size = (FILE_SECTORS + 1) * sizeof(uint32_t);    // Even
    data_cache_hit_writeback(table, size);
    pi_dma_write_data(table, CART_POINTER(TABLE_ADDRESS), size);
    return true;
}

emulator_place_t emulator_place_find (const char *id) {
    char path[PATH_LENGTH];
    file_head_t head;
    emulator_place_t place = { 0 };
    if (flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL) && get_path(id, "place", path)) {
        look(path, &head, &place);
    }
    return place;
}

void emulator_place_clear (void) {
    if (flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL)) {
        note_t note __attribute__((aligned(16))) = { 0 };
        data_cache_hit_writeback(&note, sizeof(note));
        pi_dma_write_data(&note, CART_POINTER(NOTE_ADDRESS), sizeof(note));
    }
}

bool emulator_place_stage (const char *id, bool goes_on, time_t now) {
    emulator_place_clear();
    char path[PATH_LENGTH];
    if (!flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL) || !get_path(id, "place", path)) {
        return false;
    }
    uint8_t *piece = memalign(16, PIECE_SIZE);
    if (!piece) {
        return false;
    }
    file_head_t head;
    emulator_place_t place;
    place_file_t state = look(path, &head, &place);
    // One that can't be read now may be fine the next time
    bool ok = state == PLACE_FILE_OK || (state != PLACE_FILE_ERROR && create(id, path, piece, &head));

    note_t note __attribute__((aligned(16))) = {
        .mark = NOTE_MARK, .version = FORMAT_VERSION, .goes_on = goes_on, .now = now > 0 ? now : 0, .sectors = FILE_SECTORS, .id = { head.id[0], head.id[1] },
    };
    ok = ok && load(path) && write_table(path, (uint32_t *) (piece), &note.table_sum);
    free(piece);
    if (ok) {
        note.sum = get_sum(&note);
        data_cache_hit_writeback(&note, sizeof(note));
        pi_dma_write_data(&note, CART_POINTER(NOTE_ADDRESS), sizeof(note));
    }
    return ok;
}
