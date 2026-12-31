/**
 * @file pak_io.c
 * @brief Read and write a real Controller Pak
 * @ingroup menu
 *
 * This works on single blocks. The transfers of RDK stop the console with an assert if a pak
 * is replaced at the wrong moment, and they write to every bank to count them.
 */

#include <string.h>

#include <rdk.h>

#include "flashcart/sector_cache.h"
#include "libdragon/pak_detect.h"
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
    int total;          // in this part
    int part;
    int parts;
} transfer_t;


const char *pak_error_text (pak_err_t err) {
    switch (err) {
        case PAK_OK: return "Done.";
        case PAK_ERR_MISSING: return "There is no Controller Pak in this controller.";
        case PAK_ERR_READ: return "The Controller Pak can't be read. Take it out, put it back in, and try again.";
        case PAK_ERR_WRITE: return "The Controller Pak didn't keep what was written. Take it out, put it back in, and try again. If this happens again, its battery may be empty.";
        case PAK_ERR_CHANGED: return "The Controller Pak was changed. Nothing was written. Check what is on it now, and try again.";
        case PAK_ERR_TOO_SMALL: return "This needs a larger Controller Pak. Nothing was changed. Put in a larger one and try again.";
        case PAK_ERR_WRONG_SIZE: return "This Controller Pak has less memory than its label says, so not all saves fit. Nothing was changed. Erase it first, which makes a backup, or use another one.";
        case PAK_ERR_NO_ROOM: return "There isn't enough room on the Controller Pak. Nothing was changed. Delete a save on it and try again.";
        case PAK_ERR_MEMORY: return "There is not enough memory. Nothing was changed. Turn off the music and try again.";
        case PAK_ERR_FILE_READ: return "The file on the SD card can't be read. Nothing was changed.";
        case PAK_ERR_FILE_LOST: return "The SD card can't be read anymore. The Controller Pak is only half restored, so don't play with it yet. Check the SD card and try again.";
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

/** Works for the half second after a press of the reset button too, to put something back. */
static pak_err_t send_block (int port, uint16_t address, uint8_t *data, bool write) {
#ifdef FEATURE_PERF_TRACE
    // A test must not change the owner's pak.
    if (write && address < BANK_SELECT && sector_cache_is_read_only()) {
        return PAK_ERR_WRITE;
    }
#endif
    int status = JOYBUS_ACCESSORY_IO_STATUS_NO_PAK;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (!pak_io_is_present(port)) {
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

static pak_err_t transfer_block (int port, uint16_t address, uint8_t *data, bool write) {
    return can_transfer(port) ? send_block(port, address, data, write) : PAK_ERR_MISSING;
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
        float progress = t->done < t->total * 0.99f ? (float)t->done / (float)t->total : 0.99f;
        t->progress((t->part + progress) / t->parts, t->message);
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
        .parts = 1,
    };
}

/** Without banks to select, all of them would be the first one. The pak was put in again since its banks were counted. */
static pak_err_t check_banks (const transfer_t *t, int banks) {
    return !pak_io_is_present(t->port) ? PAK_ERR_MISSING : banks > 1 && !t->switches ? PAK_ERR_CHANGED : PAK_OK;
}

static pak_err_t finish (transfer_t *t, pak_err_t err) {
    // Games and RDK expect the first bank, also after a press of the reset button.
    uint8_t first_bank[PAK_BLOCK_SIZE] = {0};
    bool must_select = t->switches && t->bank != 0 && pak_io_is_present(t->port);
    pak_err_t bank_err = must_select ? send_block(t->port, BANK_SELECT, first_bank, true) : PAK_OK;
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

/** Look at the first block only. It is enough to notice another pak while writing. */
static pak_err_t check_same_label (transfer_t *t, const uint8_t *label) {
    uint8_t now[PAK_BLOCK_SIZE];
    pak_err_t err = move_block(t, 0, now, false);
    return err == PAK_OK && memcmp(now, label, sizeof(now)) != 0 ? PAK_ERR_WRITE : err;
}

static void start_part (transfer_t *t, int part, int total) {
    t->part = part;
    t->done = 0;
    t->total = total;
}

static pak_err_t read_bank (transfer_t *t, int bank, uint8_t *data) {
    pak_err_t err = PAK_OK;
    for (int i = 0; i < BANK_BLOCKS && err == PAK_OK; i++) {
        err = move_block(t, (bank * BANK_BLOCKS) + i, data + (i * PAK_BLOCK_SIZE), false);
    }
    return err;
}

pak_err_t pak_io_read (int port, int first, int count, uint8_t *data, pak_progress_t progress, const char *message) {
    int blocks = count * PAGE_BLOCKS;
    transfer_t t = start(port, blocks, progress, message);
    if (first + count <= PAK_BANK_PAGES) {
        t.switches = false;     // The ID can be wrong about the banks, and then selecting one overwrites the first block
    }
    pak_err_t err = pak_io_is_present(port) ? PAK_OK : PAK_ERR_MISSING;
    for (int i = 0; i < blocks && err == PAK_OK; i++) {
        err = move_block(&t, (first * PAGE_BLOCKS) + i, data + (i * PAK_BLOCK_SIZE), false);
    }
    if (err == PAK_OK && first == 0) {
        err = check_same_pak(&t, data);
    }
    return finish(&t, err);
}

pak_err_t pak_io_read_banks (int port, int banks, uint8_t *bank_data, pak_use_bank_t use, void *context, pak_progress_t progress, const char *message) {
    uint8_t first_page[PAK_PAGE_SIZE];
    transfer_t t = start(port, BANK_BLOCKS, progress, message);
    t.parts = banks;
    pak_err_t err = check_banks(&t, banks);
    for (int bank = 0; bank < banks && err == PAK_OK; bank++) {
        start_part(&t, bank, BANK_BLOCKS);
        err = read_bank(&t, bank, bank_data);
        if (bank == 0) {
            memcpy(first_page, bank_data, sizeof(first_page));
        }
        if (err == PAK_OK) {
            err = use(context, bank, bank_data);
        }
    }
    if (err == PAK_OK) {
        err = check_same_pak(&t, first_page);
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

/**
 * Write the blocks of a bank from first to last that are different, until they read back right.
 * label is the first block of the pak at this time, or NULL if that is what gets written.
 */
static pak_err_t write_blocks (transfer_t *t, int bank, const uint8_t *const *pages, const uint8_t *current, int first, int last, const uint8_t *label) {
    uint8_t block[PAK_BLOCK_SIZE];
    pak_err_t err = PAK_OK;
    int start_block = bank * BANK_BLOCKS;
    for (int pass = 0; pass < WRITE_PASSES; pass++) {
        for (int i = first; i < last && err == PAK_OK; i++) {
            const uint8_t *wanted = get_block(pages, i);
            if (memcmp(wanted, current + (i * PAK_BLOCK_SIZE), PAK_BLOCK_SIZE) == 0) {
                continue;
            }
            bool right = false;
            if (pass > 0) {
                err = move_block(t, start_block + i, block, false);
                right = memcmp(block, wanted, sizeof(block)) == 0;
            }
            if (err == PAK_OK && !right) {
                memcpy(block, wanted, sizeof(block));
                err = move_block(t, start_block + i, block, true);
            }
        }

        bool same = true;
        for (int i = first; i < last && err == PAK_OK && same; i++) {
            const uint8_t *wanted = get_block(pages, i);
            if (memcmp(wanted, current + (i * PAK_BLOCK_SIZE), PAK_BLOCK_SIZE) != 0) {
                err = move_block(t, start_block + i, block, false);
                same = memcmp(block, wanted, sizeof(block)) == 0;
            }
        }
        if (err != PAK_OK || same) {
            return err;
        }

        // Before trying again, make sure that this isn't another pak.
        if (label) {
            err = check_same_label(t, label);
            if (err != PAK_OK) {
                return err;
            }
        }
    }
    return PAK_ERR_WRITE;
}

static int count_changed (const uint8_t *const *pages, const uint8_t *current) {
    int changed = 0;
    for (int i = 0; i < BANK_BLOCKS; i++) {
        changed += memcmp(get_block(pages, i), current + (i * PAK_BLOCK_SIZE), PAK_BLOCK_SIZE) != 0;
    }
    return changed;
}

pak_err_t pak_io_write_banks (int port, const uint8_t *first_page, int banks, const pak_banks_t *source, pak_label_order_t order, pak_progress_t progress, const char *message) {
    const uint8_t *pages[PAK_BANK_PAGES];
    uint8_t new_page[PAK_PAGE_SIZE];
    const uint8_t *new_first = new_page;

    transfer_t t = start(port, 0, NULL, message);
    t.parts = banks;
    pak_err_t err = check_banks(&t, banks);
    if (err == PAK_OK) {
        // The time between reading and writing is enough to swap paks.
        err = check_same_pak(&t, first_page);
    }
    t.progress = progress;      // This check isn't a part of the bar
    for (int bank = 0; bank < banks && err == PAK_OK; bank++) {
        const uint8_t *current = source->get_current(source->context, bank);
        int read = 0;
        if (!current) {
            // How much there is to write isn't known yet, so expect a whole bank, written and read back.
            read = BANK_BLOCKS;
            start_part(&t, bank, read + (BANK_BLOCKS * 2));
            err = read_bank(&t, bank, source->bank_data);
            current = source->bank_data;
        }
        if (err == PAK_OK) {
            err = source->get_wanted(source->context, bank, current, pages);
        }
        if (err != PAK_OK) {
            break;
        }
        start_part(&t, bank, read + (count_changed(pages, current) * 2));
        t.done = read;
        if (bank == 0) {
            memcpy(new_page, pages[0], sizeof(new_page));
            if (order == PAK_LABEL_FIRST) {
                err = write_blocks(&t, 0, &new_first, first_page, 0, 1, NULL);
            }
        }
        const uint8_t *label = order == PAK_LABEL_FIRST ? new_page : first_page;
        if (err == PAK_OK && bank > 0) {
            err = check_same_label(&t, label);
        }
        if (err == PAK_OK) {
            err = write_blocks(&t, bank, pages, current, bank == 0, BANK_BLOCKS, label);
        }
    }
    if (err == PAK_OK && order == PAK_LABEL_LAST) {
        err = check_same_label(&t, first_page);
    }
    if (err == PAK_OK && order == PAK_LABEL_LAST) {
        err = write_blocks(&t, 0, &new_first, first_page, 0, 1, NULL);
    }
    if (err == PAK_OK) {
        err = check_same_pak(&t, new_page);
        err = err == PAK_ERR_CHANGED ? PAK_ERR_WRITE : err;
    }
    return finish(&t, err);
}

pak_err_t pak_io_write_label (int port, const uint8_t *label) {
    uint8_t block[PAK_BLOCK_SIZE];
    memcpy(block, label, sizeof(block));
    pak_err_t err = transfer_block(port, 0, block, true);
    if (err == PAK_OK) {
        err = transfer_block(port, 0, block, false);
    }
    return err == PAK_OK && memcmp(block, label, sizeof(block)) != 0 ? PAK_ERR_WRITE : err;
}

pak_err_t pak_io_select_first_bank (int port) {
    if (!can_transfer(port)) {
        return PAK_ERR_MISSING;
    }
#ifdef FEATURE_PERF_TRACE
    if (sector_cache_is_read_only()) {
        return PAK_ERR_WRITE;       // The first block could not be put back
    }
#endif
    uint8_t label[PAK_BLOCK_SIZE];
    uint8_t value[PAK_BLOCK_SIZE];
    uint8_t found[PAK_BLOCK_SIZE];
    pak_err_t err = transfer_block(port, 0, label, false);
    if (err != PAK_OK) {
        return err;
    }

    // Not with bank 0: its first block is often empty, as if the zeros had landed there.
    bool landed = true;
    for (int bank = 1; bank <= 2 && landed && err == PAK_OK; bank++) {
        memset(value, bank, sizeof(value));
        err = send_block(port, BANK_SELECT, value, true);
        if (err == PAK_OK) {
            err = send_block(port, 0, found, false);
        }
        landed = memcmp(found, value, sizeof(found)) == 0;
    }
    if (err != PAK_OK) {
        return err;
    }
    memset(value, 0, sizeof(value));
    err = landed ? send_block(port, 0, label, true) : send_block(port, BANK_SELECT, value, true);
    if (err == PAK_OK) {
        pak_detect_set_switching(port, !landed);
    }
    return err;
}

pak_err_t pak_io_banks_differ (int port, int banks, bool *sure) {
    // With fewer banks, this one is the first one again.
    int upper = 1;
    while (upper * 2 < banks) {
        upper *= 2;
    }
    transfer_t t = start(port, 1, NULL, NULL);
    uint8_t first_id[PAK_BLOCK_SIZE];
    uint8_t found[PAK_BLOCK_SIZE];
    pak_err_t err = move_block(&t, 1, first_id, false);
    if (err == PAK_OK) {
        err = move_block(&t, (upper * BANK_BLOCKS) + 1, found, false);
    }
    *sure = err == PAK_OK && memcmp(first_id, found, sizeof(found)) != 0;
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

    // Also after a press of the reset button
    uint8_t first_bank[PAK_BLOCK_SIZE] = {0};
    pak_err_t restore_err = send_block(port, BANK_SELECT, first_bank, true);
    if (restore_err == PAK_OK) {
        restore_err = send_block(port, 0, label, true);
    }
    return err != PAK_OK ? err : restore_err;
}
