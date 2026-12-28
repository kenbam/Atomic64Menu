/**
 * @file state_file.c
 * @brief Suspended games on the SD card
 * @ingroup suspend
 */

#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include <fatfs/ff.h>
#include <libdragon.h>

#include "flashcart/flashcart_utils.h"
#include "state_file.h"
#include "utils/fs.h"
#include "utils/safe_file.h"
#include "utils/utils.h"

#define PIECE_SIZE              (64 * 1024)
#define PATH_LENGTH             (512)
#define ROM_ADDRESS             (0x10000000)
// All of a small game, and 4 of every 128 KB of one with 32 MB
#define ROM_PIECE_SIZE          (4 * 1024)
#define ROM_PIECES              (256)

// Shares of the progress when a state is written. The SD card takes most of the time.
#define CHECK_SHARE             (0.2f)
#define WRITE_SHARE             (0.5f)

#ifndef CART_POINTER
#define CART_POINTER(address)   ((void *) (address))
#endif

typedef struct {
    state_progress_t *draw;
    float start;
    float share;
} part_t;

static uint8_t *piece;

/** The rest of the file is built for size, but this goes over 8 MB each time. */
__attribute__((optimize("O2"), noinline)) static void add_piece (state_checksum_t *checksum, uint32_t size) {
    state_checksum_add(checksum, (const uint32_t *) (piece), size);
}

static void draw_part (const part_t *part, uint32_t done) {
    if (part->draw) {
        part->draw(part->start + part->share * ((float) (done) / STATE_SIZE));
    }
}

/** The menu can't use a header that doesn't fit, not even its size. */
static state_file_err_t check_header (const state_header_t *header, const state_game_t *game) {
    if (header->magic != STATE_MAGIC) {
        return STATE_FILE_ERR_DAMAGED;
    }
    if (header->version != STATE_VERSION) {
        return STATE_FILE_ERR_OTHER_VERSION;
    }
    if (!state_checksum_is_same(header->header, state_header_checksum(header)) || (header->size != STATE_SIZE)) {
        return STATE_FILE_ERR_DAMAGED;
    }
    if (game && (memcmp(header->rom, game->rom, sizeof(header->rom)) != 0)) {
        return STATE_FILE_ERR_OTHER_GAME;
    }
    if (game && (header->memory_size != game->memory_size)) {
        return STATE_FILE_ERR_OTHER_MEMORY;
    }
    if (game && game->file.size && (memcmp(&header->origin.rom_file, &game->file, sizeof(game->file)) != 0)) {
        return STATE_FILE_ERR_OTHER_FILE;
    }
    return STATE_FILE_OK;
}

state_rom_file_t state_file_describe_rom (size_t rom_size) {
    uint32_t buffer[ROM_PIECE_SIZE / sizeof(uint32_t)] __attribute__((aligned(16)));
    state_rom_file_t file = { .size = rom_size };
    uint32_t size = MIN(ROM_PIECE_SIZE, rom_size & ~7), last = rom_size - size;
    for (int i = 0; i < ROM_PIECES; i++) {
        // From the first bytes to the last ones. The pieces of a small game overlap.
        uint32_t offset = ((uint64_t) (last) * i / (ROM_PIECES - 1)) & ~7;
        pi_dma_read_data(CART_POINTER(ROM_ADDRESS + offset), buffer, size);
        state_checksum_add(&file.pieces, buffer, size);
    }
    return file;
}

static void read_header_in_cart (state_header_t *header) {
    pi_dma_read_data(CART_POINTER(STATE_CART_ADDRESS), piece, STATE_HEADER_SIZE);
    memcpy(header, piece, sizeof(state_header_t));
}

/** Checks everything behind the header in cartridge memory. */
static bool check_cart (const state_header_t *header, part_t part) {
    state_checksum_t body = { 0, 0 };
    for (uint32_t offset = STATE_HEADER_SIZE; offset < STATE_SIZE;) {
        uint32_t size = MIN(PIECE_SIZE, STATE_SIZE - offset);
        pi_dma_read_data(CART_POINTER(STATE_CART_ADDRESS + offset), piece, size);
        add_piece(&body, size);
        offset += size;
        draw_part(&part, offset);
    }
    return state_checksum_is_same(body, header->body);
}

/** Checks all of an open file, from the card. */
static state_file_err_t check_file (FIL *file, const state_game_t *game, part_t part) {
    state_header_t header;
    state_checksum_t body = { 0, 0 };
    if (f_size(file) != STATE_SIZE) {
        return STATE_FILE_ERR_DAMAGED;
    }
    for (uint32_t offset = 0; offset < STATE_SIZE;) {
        // The header alone first
        UINT size = offset ? MIN(PIECE_SIZE, STATE_SIZE - offset) : STATE_HEADER_SIZE, done;
        if (f_read(file, piece, size, &done) != FR_OK || done != size) {
            return STATE_FILE_ERR_CARD;
        }
        if (offset == 0) {
            memcpy(&header, piece, sizeof(header));
            state_file_err_t err = check_header(&header, game);
            if (err != STATE_FILE_OK) {
                return err;
            }
        } else {
            add_piece(&body, size);
        }
        offset += size;
        draw_part(&part, offset);
    }
    return state_checksum_is_same(body, header.body) ? STATE_FILE_OK : STATE_FILE_ERR_DAMAGED;
}

/**
 * The new file. On exFAT a longer name could cut the entries of the other games in half, so it can't be "<path>.tmp".
 * Returns false if the path is too long.
 */
static bool get_new_path (const char *path, char out[PATH_LENGTH]) {
    const char *extension = strrchr(path, '.');
    int length = extension ? extension - path : (int) (strlen(path));
    return snprintf(out, PATH_LENGTH, "%.*s.tmp", length, path) < PATH_LENGTH;
}

static file_state_t look_for_file (const char *path) {
    char new_path[PATH_LENGTH];
    return get_new_path(path, new_path) ? safe_file_check_from(new_path, path) : FILE_ERROR;
}

static state_file_err_t open_file (FIL *file, const char *path) {
    file_state_t state = look_for_file(path);
    if (state != FILE_FOUND) {
        return state == FILE_MISSING ? STATE_FILE_MISSING : STATE_FILE_ERR_CARD;
    }
    return f_open(file, strip_fs_prefix((char *) (path)), FA_READ) == FR_OK ? STATE_FILE_OK : STATE_FILE_ERR_CARD;
}

/** The flashcart writes it from its own memory to the card. Only the header is new. */
static bool write_file (FIL *file, const state_header_t *header, part_t part) {
    memset(piece, 0, STATE_HEADER_SIZE);
    memcpy(piece, header, sizeof(state_header_t));
    for (uint32_t offset = 0; offset < STATE_SIZE;) {
        UINT size = offset ? MIN(PIECE_SIZE, STATE_SIZE - offset) : STATE_HEADER_SIZE, done;
        const void *source = offset ? CART_POINTER(STATE_CART_ADDRESS + offset) : piece;
        if (f_write(file, source, size, &done) != FR_OK || done != size) {
            return false;
        }
        offset += size;
        draw_part(&part, offset);
    }
    return true;
}

static state_file_err_t keep (const char *path, time_t now, state_progress_t *progress) {
    state_header_t header;
    read_header_in_cart(&header);
    if (check_header(&header, NULL) != STATE_FILE_OK || header.purpose != STATE_IS_NEW
        || !check_cart(&header, (part_t) { progress, 0.0f, CHECK_SHARE })) {
        return STATE_FILE_ERR_DAMAGED;
    }
    header.purpose = STATE_IS_KEPT;
    header.suspended_at = now;
    header.header = state_header_checksum(&header);

    char new_path[PATH_LENGTH];
    // A finished new file may be the only one
    if (!get_new_path(path, new_path) || look_for_file(path) == FILE_ERROR || (!file_delete(new_path) && !file_is_missing(new_path)) || !file_create(new_path)) {
        return STATE_FILE_ERR_CARD;
    }
    const char *new_name = strip_fs_prefix(new_path);
    FIL file;
    if (f_open(&file, new_name, FA_WRITE) != FR_OK) {
        return STATE_FILE_ERR_CARD;
    }
    bool written = write_file(&file, &header, (part_t) { progress, CHECK_SHARE, WRITE_SHARE });
    written = f_close(&file) == FR_OK && written;

    state_file_err_t err = STATE_FILE_ERR_CARD;
    if (written && f_open(&file, new_name, FA_READ) == FR_OK) {
        part_t part = { progress, CHECK_SHARE + WRITE_SHARE, 1.0f - CHECK_SHARE - WRITE_SHARE };
        err = check_file(&file, NULL, part);
        f_close(&file);
    }
    if (err != STATE_FILE_OK) {
        file_delete(new_path);
        return STATE_FILE_ERR_CARD;
    }
    return file_rename(new_path, path) ? STATE_FILE_OK : STATE_FILE_ERR_CARD;
}

static state_file_err_t load (const char *path, const state_game_t *game, state_header_t *header, state_progress_t *progress) {
    state_file_err_t err = state_file_look(path, game, header);
    if (err != STATE_FILE_OK) {
        return err;
    }
    FIL file;
    if (f_open(&file, strip_fs_prefix((char *) (path)), FA_READ) != FR_OK) {
        return STATE_FILE_ERR_CARD;
    }
    err = STATE_FILE_OK;
    part_t part = { progress, 0.0f, 0.5f };
    for (uint32_t offset = 0; offset < STATE_SIZE && err == STATE_FILE_OK;) {
        UINT size = MIN(PIECE_SIZE, STATE_SIZE - offset), done;
        if (fatfs_read_to_cart(&file, CART_POINTER(STATE_CART_ADDRESS + offset), size, &done) != FR_OK) {
            err = STATE_FILE_ERR_CARD;
        } else if (done != size) {
            err = STATE_FILE_ERR_DAMAGED;
        }
        offset += size;
        draw_part(&part, offset);
    }
    f_close(&file);
    if (err != STATE_FILE_OK) {
        return err;
    }
    // From here on only what is in cartridge memory counts
    read_header_in_cart(header);
    err = check_header(header, game);
    if (err == STATE_FILE_OK && (header->purpose != STATE_IS_KEPT || !check_cart(header, (part_t) { progress, 0.5f, 0.5f }))) {
        err = STATE_FILE_ERR_DAMAGED;
    }
    return err;
}

bool state_file_is_waiting (state_header_t *header) {
    // Reading a few words is enough for nearly every start
    if (io_read(STATE_CART_ADDRESS) != STATE_MAGIC) {
        return false;
    }
    piece = memalign(16, PIECE_SIZE);
    if (!piece) {
        return false;
    }
    read_header_in_cart(header);
    free(piece);
    return check_header(header, NULL) == STATE_FILE_OK && header->purpose == STATE_IS_NEW;
}

void state_file_forget_waiting (void) {
    io_write(STATE_CART_ADDRESS, 0);
}

state_file_err_t state_file_keep (const char *path, time_t now, state_progress_t *progress) {
    piece = memalign(16, PIECE_SIZE);
    state_file_err_t err = piece ? keep(path, now, progress) : STATE_FILE_ERR_CARD;
    free(piece);
    if (err == STATE_FILE_OK) {
        state_file_forget_waiting();
    }
    return err;
}

state_file_err_t state_file_look (const char *path, const state_game_t *game, state_header_t *header) {
    FIL file;
    state_file_err_t err = open_file(&file, path);
    if (err != STATE_FILE_OK) {
        return err;
    }
    UINT done;
    if (f_read(&file, header, sizeof(state_header_t), &done) != FR_OK) {
        err = STATE_FILE_ERR_CARD;
    } else if (done != sizeof(state_header_t)) {
        err = STATE_FILE_ERR_DAMAGED;
    } else {
        err = check_header(header, game);
        if (err == STATE_FILE_OK && f_size(&file) != STATE_SIZE) {
            err = STATE_FILE_ERR_DAMAGED;
        }
    }
    f_close(&file);
    return err;
}

state_file_err_t state_file_load (const char *path, const state_game_t *game, state_header_t *header, state_progress_t *progress) {
    piece = memalign(16, PIECE_SIZE);
    state_file_err_t err = piece ? load(path, game, header, progress) : STATE_FILE_ERR_CARD;
    free(piece);
    if (err != STATE_FILE_OK) {
        state_file_forget_waiting();
    }
    return err;
}
