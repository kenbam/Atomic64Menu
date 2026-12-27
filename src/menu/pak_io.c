/**
 * @file pak_io.c
 * @brief Read and write a real Controller Pak
 * @ingroup menu
 *
 * This works on single blocks. The transfers of libdragon stop the console with an assert if a pak
 * is replaced at the wrong moment, and they write to every bank to count them.
 */

#include <string.h>

#include <libdragon.h>

#include "flashcart/sector_cache.h"
#include "pak_image.h"
#include "pak_io.h"
#include "sound.h"

#define BANK_BLOCKS         (PAK_BANK_SIZE / PAK_BLOCK_SIZE)
#define PAGE_BLOCKS         (PAK_PAGE_SIZE / PAK_BLOCK_SIZE)
#define BANK_SELECT         (0x8000)
#define ATTEMPTS            (5)
#define WRITE_PASSES        (3)
#define PROGRESS_BLOCKS     (8)

/** The transfer in progress. */
typedef struct {
    int port;
    int bank;           // selected on the pak, -1 if unknown
    bool switches;      // it has more than one bank
    pak_progress_t progress;
    const char *message;
    int done;
    int total;
} transfer_t;


const char *pak_error_text (pak_err_t err) {
    switch (err) {
        case PAK_OK: return "Done.";
        case PAK_ERR_MISSING: return "There is no Controller Pak in this controller.";
        case PAK_ERR_READ: return "The Controller Pak can't be read. Take it out, put it back in, and try again.";
        case PAK_ERR_WRITE: return "The Controller Pak didn't keep what was written. Take it out, put it back in, and try again. If this happens again, its battery may be empty.";
        case PAK_ERR_CHANGED: return "The Controller Pak was changed. Nothing was written. Check what is on it now, and try again.";
        case PAK_ERR_TOO_SMALL: return "This needs a larger Controller Pak. Nothing was changed. Put in a larger one and try again.";
        case PAK_ERR_NO_ROOM: return "There isn't enough room on the Controller Pak. Nothing was changed. Delete a save on it and try again.";
        case PAK_ERR_MEMORY: return "There is not enough memory. Nothing was changed. Turn the N64 off and on again.";
        case PAK_ERR_FILE_READ: return "The file on the SD card can't be read. Nothing was changed.";
        case PAK_ERR_FILE_WRITE: return "The SD card can't be written. It may be full. The Controller Pak was not changed.";
        case PAK_ERR_FILE_DAMAGED: return "This file is damaged or isn't a Controller Pak backup. Nothing was changed.";
        case PAK_ERR_NOTE_DAMAGED: return "This save is damaged and can't be copied.";
        case PAK_ERR_IN_USE: return "This Controller Pak still holds a virtual pak. Choose Virtual paks in the Start menu to put your own saves back first.";
        case PAK_ERR_OTHER_PAK: return "This is a different Controller Pak. Put in the one you used for the game.";
        case PAK_ERR_WAITING: return "The last virtual pak is still on your Controller Pak. Put that Controller Pak in and try again.";
        case PAK_ERR_NEEDS_PAK: return "A virtual pak needs a real Controller Pak in controller 1. Your own saves are put back after the game.";
    }
    return "The Controller Pak can't be used. Take it out, put it back in, and try again.";
}

bool pak_io_is_present (int port) {
    return joypad_get_accessory_type((joypad_port_t)port) == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK;
}

void pak_io_wait_for_pak (void) {
    uint64_t start = get_ticks_us();
    while (get_ticks_us() - start < 500 * 1000) {
        for (int port = 0; port < JOYPAD_PORT_COUNT; port++) {
            if (pak_io_is_present(port)) {
                return;
            }
        }
        joypad_poll();
        sound_poll_if_low();
    }
}

static bool can_transfer (int port) {
    // After a press of the reset button there is half a second left. Don't start anything new.
    return pak_io_is_present(port) && exception_reset_time() == 0;
}

static pak_err_t transfer_block (int port, uint16_t address, uint8_t *data, bool write) {
#ifdef FEATURE_PERF_TRACE
    // A test must not change the owner's pak.
    if (write && address < BANK_SELECT && sector_cache_is_read_only()) {
        return PAK_ERR_WRITE;
    }
#endif
    int status = JOYBUS_ACCESSORY_IO_STATUS_NO_PAK;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (!can_transfer(port)) {
            return PAK_ERR_MISSING;
        }
        status = write ? joybus_accessory_write(port, address, data) : joybus_accessory_read(port, address, data);
        if (status == JOYBUS_ACCESSORY_IO_STATUS_OK) {
            return PAK_OK;
        }
    }
    if (status == JOYBUS_ACCESSORY_IO_STATUS_NO_PAK) {
        return PAK_ERR_MISSING;
    }
    return write ? PAK_ERR_WRITE : PAK_ERR_READ;
}

static pak_err_t select_bank (transfer_t *t, int bank) {
    // A pak without banks would take this for a write to its first block.
    if (!t->switches || t->bank == bank) {
        return PAK_OK;
    }
    uint8_t value[PAK_BLOCK_SIZE];
    memset(value, bank, sizeof(value));
    pak_err_t err = transfer_block(t->port, BANK_SELECT, value, true);
    t->bank = err == PAK_OK ? bank : -1;
    return err;
}

static pak_err_t move_block (transfer_t *t, int block, uint8_t *data, bool write) {
    pak_err_t err = select_bank(t, block / BANK_BLOCKS);
    if (err == PAK_OK) {
        err = transfer_block(t->port, (block % BANK_BLOCKS) * PAK_BLOCK_SIZE, data, write);
    }
    if (t->progress && (t->done++ % PROGRESS_BLOCKS) == 0) {
        // The checks at the end aren't counted. Stay below 1, which can mean that it's over.
        t->progress(t->done < t->total ? (float)t->done / (float)t->total : 0.99f, t->message);
    }
    sound_poll_if_low();
    return err;
}

static transfer_t start (int port, int total, pak_progress_t progress, const char *message) {
    return (transfer_t) {
        .port = port,
        .bank = -1,
        .switches = cpak_supports_bankswitching((joypad_port_t)port),
        .progress = progress,
        .message = message,
        .total = total,
    };
}

static pak_err_t finish (transfer_t *t, pak_err_t err) {
    // Games and libdragon expect the first bank.
    pak_err_t bank_err = t->bank != 0 && pak_io_is_present(t->port) ? select_bank(t, 0) : PAK_OK;
    return err != PAK_OK ? err : bank_err;
}

/** An unplugged controller reads as zeros without an error, so look again at blocks with a known value. */
static pak_err_t check_same_pak (transfer_t *t, const uint8_t *page) {
    uint8_t now[PAK_BLOCK_SIZE];
    for (int block = 0; block < PAK_PAGE_SIZE / PAK_BLOCK_SIZE; block++) {
        pak_err_t err = move_block(t, block, now, false);
        if (err != PAK_OK) {
            return err;
        }
        if (memcmp(now, page + (block * PAK_BLOCK_SIZE), sizeof(now)) != 0) {
            return PAK_ERR_CHANGED;
        }
    }
    return PAK_OK;
}

pak_err_t pak_io_read (int port, int first, int count, uint8_t *data, pak_progress_t progress, const char *message) {
    int blocks = count * PAGE_BLOCKS;
    transfer_t t = start(port, blocks, progress, message);
    pak_err_t err = pak_io_is_present(port) ? PAK_OK : PAK_ERR_MISSING;
    for (int i = 0; i < blocks && err == PAK_OK; i++) {
        err = move_block(&t, (first * PAGE_BLOCKS) + i, data + (i * PAK_BLOCK_SIZE), false);
    }
    if (err == PAK_OK && first == 0) {
        err = check_same_pak(&t, data);
    }
    return finish(&t, err);
}

void pak_io_set_pages (const uint8_t **pages, const uint8_t *data, int count) {
    for (int i = 0; i < count; i++) {
        pages[i] = data + (i * PAK_PAGE_SIZE);
    }
}

static const uint8_t *get_block (const uint8_t *const *pages, int block) {
    return pages[block / PAGE_BLOCKS] + ((block % PAGE_BLOCKS) * PAK_BLOCK_SIZE);
}

/** Write the blocks from first to last that are different, until they read back right. label is the first block at this time. */
static pak_err_t write_blocks (transfer_t *t, const uint8_t *const *pages, const uint8_t *current, int first, int last, const uint8_t *label) {
    uint8_t block[PAK_BLOCK_SIZE];
    pak_err_t err = PAK_OK;
    for (int pass = 0; pass < WRITE_PASSES; pass++) {
        for (int i = first; i < last && err == PAK_OK; i++) {
            const uint8_t *wanted = get_block(pages, i);
            if (memcmp(wanted, current + (i * PAK_BLOCK_SIZE), PAK_BLOCK_SIZE) == 0) {
                continue;
            }
            bool right = false;
            if (pass > 0) {
                err = move_block(t, i, block, false);
                right = memcmp(block, wanted, sizeof(block)) == 0;
            }
            if (err == PAK_OK && !right) {
                memcpy(block, wanted, sizeof(block));
                err = move_block(t, i, block, true);
            }
        }

        bool same = true;
        for (int i = first; i < last && err == PAK_OK && same; i++) {
            const uint8_t *wanted = get_block(pages, i);
            if (memcmp(wanted, current + (i * PAK_BLOCK_SIZE), PAK_BLOCK_SIZE) != 0) {
                err = move_block(t, i, block, false);
                same = memcmp(block, wanted, sizeof(block)) == 0;
            }
        }
        if (err != PAK_OK || same) {
            return err;
        }

        // Before trying again, make sure that this isn't another pak.
        if (first > 0) {
            err = move_block(t, 0, block, false);
            if (err != PAK_OK) {
                return err;
            }
            if (memcmp(block, label, sizeof(block)) != 0) {
                return PAK_ERR_WRITE;
            }
        }
    }
    return PAK_ERR_WRITE;
}

pak_err_t pak_io_write (int port, const uint8_t *const *pages, const uint8_t *current, int banks, pak_label_order_t order, pak_progress_t progress, const char *message) {
    int blocks = banks * BANK_BLOCKS;
    int changed = 0;
    for (int i = 0; i < blocks; i++) {
        changed += memcmp(get_block(pages, i), current + (i * PAK_BLOCK_SIZE), PAK_BLOCK_SIZE) != 0;
    }

    transfer_t t = start(port, changed * 2, progress, message);
    pak_err_t err = pak_io_is_present(port) ? PAK_OK : PAK_ERR_MISSING;
    if (err == PAK_OK) {
        // The time between reading and writing is enough to swap paks.
        err = check_same_pak(&t, current);
    }
    if (err == PAK_OK && order == PAK_LABEL_FIRST) {
        err = write_blocks(&t, pages, current, 0, 1, NULL);
    }
    if (err == PAK_OK) {
        err = write_blocks(&t, pages, current, 1, blocks, order == PAK_LABEL_FIRST ? pages[0] : current);
    }
    if (err == PAK_OK && order == PAK_LABEL_LAST) {
        err = write_blocks(&t, pages, current, 0, 1, NULL);
    }
    if (err == PAK_OK) {
        err = check_same_pak(&t, pages[0]);
        err = err == PAK_ERR_CHANGED ? PAK_ERR_WRITE : err;
    }
    return finish(&t, err);
}

pak_err_t pak_io_count_banks (int port, int *banks) {
    *banks = 1;
    transfer_t t = start(port, 1, NULL, NULL);
    if (!t.switches) {
        return pak_io_is_present(port) ? PAK_OK : PAK_ERR_MISSING;
    }

    uint8_t label[PAK_BLOCK_SIZE];
    pak_err_t err = move_block(&t, 0, label, false);
    if (err != PAK_OK) {
        return finish(&t, err);
    }

    // Selecting a bank that isn't there selects one that is, so the changed label shows up again.
    uint8_t probe[PAK_BLOCK_SIZE];
    uint8_t found[PAK_BLOCK_SIZE];
    for (int i = 0; i < PAK_BLOCK_SIZE; i++) {
        probe[i] = ~label[i];
    }
    err = move_block(&t, 0, probe, true);
    while (err == PAK_OK && *banks < 64) {
        err = move_block(&t, *banks * BANK_BLOCKS, found, false);
        if (err == PAK_OK && memcmp(found, probe, sizeof(found)) == 0) {
            break;
        }
        *banks *= 2;
    }
    if (*banks > PAK_MAX_BANKS) {
        *banks = PAK_MAX_BANKS;
    }
    pak_err_t restore_err = move_block(&t, 0, label, true);
    return finish(&t, err != PAK_OK ? err : restore_err);
}
