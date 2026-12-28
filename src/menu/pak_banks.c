/**
 * @file pak_banks.c
 * @brief Controller Paks and their files, one bank at a time
 * @ingroup menu
 */

#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "libdragon/pak_detect.h"
#include "pak_banks.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/safe_file.h"
#include "virtual_pak.h"


static void add_hash (pak_hashes_t *hashes, const uint8_t *bank_data) {
    if (hashes->banks == 0) {
        hashes->of_all = FNV1A_64_OFFSET_BASIS;
    }
    hashes->of_bank[hashes->banks++] = fnv1a64_buf(bank_data, PAK_BANK_SIZE);
    hashes->of_all = fnv1a64_buf_update(hashes->of_all, bank_data, PAK_BANK_SIZE);
}

bool pak_hashes_match (const pak_hashes_t *a, const pak_hashes_t *b) {
    return a->banks == b->banks && memcmp(a->of_bank, b->of_bank, a->banks * sizeof(a->of_bank[0])) == 0;
}

FILE *pak_banks_open (const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) {
        setvbuf(f, NULL, _IONBF, 0);    // Whole banks are read, so there is no need for a buffer
    }
    return f;
}

bool pak_banks_read (FILE *f, int bank, uint8_t *bank_data, const pak_hashes_t *expected) {
    bool read = fseek(f, bank * PAK_BANK_SIZE, SEEK_SET) == 0
        && fread(bank_data, 1, PAK_BANK_SIZE, f) == PAK_BANK_SIZE
        && (!expected || fnv1a64_buf(bank_data, PAK_BANK_SIZE) == expected->of_bank[bank]);
    sound_poll_if_low();
    return read;
}

bool pak_banks_read_again (FILE **f, const char *path, int bank, uint8_t *bank_data, const pak_hashes_t *expected) {
    if (*f && pak_banks_read(*f, bank, bank_data, expected)) {
        return true;
    }
    // FatFs keeps an error for as long as a file is open.
    if (*f) {
        fclose(*f);
    }
    *f = pak_banks_open(path);
    return *f && pak_banks_read(*f, bank, bank_data, expected);
}

bool pak_banks_hash (FILE *f, int banks, uint8_t *bank_data, pak_hashes_t *hashes) {
    hashes->banks = 0;
    for (int bank = 0; bank < banks; bank++) {
        if (!pak_banks_read(f, bank, bank_data, NULL)) {
            return false;
        }
        add_hash(hashes, bank_data);
    }
    return true;
}

static bool has_banks (const char *path, const pak_hashes_t *hashes, uint8_t *bank_data, bool ends_there) {
    FILE *f = pak_banks_open(path);
    bool same = f != NULL;
    for (int bank = 0; bank < hashes->banks && same; bank++) {
        same = pak_banks_read(f, bank, bank_data, hashes);
    }
    if (same && ends_there) {
        same = fread(bank_data, 1, 1, f) == 0 && !ferror(f);
    }
    if (f) {
        fclose(f);
    }
    return same;
}

bool pak_banks_start (const char *path, const pak_hashes_t *hashes, uint8_t *bank_data) {
    return has_banks(path, hashes, bank_data, false);
}

bool pak_banks_are_in (const char *path, const pak_hashes_t *hashes, uint8_t *bank_data) {
    return has_banks(path, hashes, bank_data, true);
}

pak_err_t open_pak_known (open_pak_t *pak, int port, int banks) {
    *pak = (open_pak_t) {
        .port = port,
        .banks = banks,
        .header = malloc(PAK_HEADER_PAGES(banks) * PAK_PAGE_SIZE),
        .bank_data = malloc(PAK_BANK_SIZE),
        .contents = calloc(1, sizeof(pak_contents_t)),
    };
    if (!pak->header || !pak->bank_data || !pak->contents) {
        return PAK_ERR_MEMORY;
    }
    pak_err_t err = pak_io_read(port, 0, PAK_HEADER_PAGES(banks), pak->header, NULL, NULL);
    if (err == PAK_OK && pak_image_banks(pak->header) <= banks) {
        pak_image_list(pak->header, pak->contents);
    }
    return err;
}

pak_err_t open_pak_find (open_pak_t *pak, int port, int at_least) {
    *pak = (open_pak_t) { 0 };
    uint8_t first[PAK_PAGE_SIZE];
    pak_err_t err = pak_io_read(port, 0, 1, first, NULL, NULL);
    if (err != PAK_OK) {
        return err;
    }
    // What follows can change the label for a moment, and that is how a virtual pak is found.
    if (virtual_pak_owns_label(first)) {
        return PAK_ERR_IN_USE;
    }
    int used = pak_image_banks(first);
    int real = used;
    int counted = 0;
    // The marker of another card is only in the first bank too, so that one is selected already.
    bool has_marker = memcmp(first, PAK_MARKER_TEXT, sizeof(PAK_MARKER_TEXT)) == 0;
    if (at_least != 0 || used == 0 || !has_marker) {
        uint8_t seen[PAK_PAGE_SIZE];
        memcpy(seen, first, sizeof(seen));
        err = pak_io_select_first_bank(port);
        if (err == PAK_OK) {
            err = pak_io_read(port, 0, 1, first, NULL, NULL);
        }
        if (err != PAK_OK) {
            return err;
        }
        if (virtual_pak_owns_label(first)) {
            return PAK_ERR_IN_USE;
        }
        // Another bank was selected, and the user saw that one.
        if (at_least == 0 && memcmp(first + PAK_LABEL_SIZE, seen + PAK_LABEL_SIZE, PAK_PAGE_SIZE - PAK_LABEL_SIZE) != 0) {
            return PAK_ERR_CHANGED;
        }
        used = pak_image_banks(first);
        // Only counted if reading can't tell, because a power cut during the count loses the label.
        bool is_sure = !cpak_supports_bankswitching((joypad_port_t)port);
        if (is_sure) {
            real = counted = 1;
        } else if (used > 1) {
            err = pak_io_banks_differ(port, used, &is_sure);
            counted = is_sure ? used : 0;
        } else {
            is_sure = used == 1;
        }
        if (err == PAK_OK && (used == 0 || at_least > used || at_least == PAK_ALL_BANKS || !is_sure)) {
            err = pak_io_count_banks(port, &counted);
            real = counted;
        }
        if (err != PAK_OK) {
            return err;
        }
    }
    if (at_least > real) {
        return PAK_ERR_TOO_SMALL;
    }
    if (used > real && at_least > 0) {
        return PAK_ERR_WRONG_SIZE;
    }
    int banks = used == 0 || used > real || at_least == PAK_ALL_BANKS ? real : used > at_least ? used : at_least;
    err = open_pak_known(pak, port, banks);
    pak->counted = counted;
    bool has_more = err == PAK_OK && at_least != PAK_ALL_BANKS && pak_image_banks(pak->header) > (used > banks ? used : banks);
    return has_more ? PAK_ERR_CHANGED : err;
}

void open_pak_close (open_pak_t *pak) {
    free(pak->header);
    free(pak->bank_data);
    free(pak->contents);
}

bool open_pak_is_same (const open_pak_t *pak, int bank, const uint8_t *data) {
    return bank > 0 || memcmp(data, pak->header, PAK_HEADER_PAGES(pak->banks) * PAK_PAGE_SIZE) == 0;
}

typedef struct {
    pak_copy_t *copy;
    const open_pak_t *pak;
    FILE *f;
} copy_work_t;

static pak_err_t copy_bank (void *context, int bank, const uint8_t *data) {
    copy_work_t *work = context;
    pak_copy_t *copy = work->copy;
    if (!open_pak_is_same(work->pak, bank, data)) {
        return PAK_ERR_CHANGED;
    }
    add_hash(&copy->of_pak, data);
    if (bank >= copy->banks) {
        return PAK_OK;
    }
    if (bank == 0 && copy->label) {
        memcpy(work->pak->bank_data, copy->label, PAK_LABEL_SIZE);      // The same memory as data
    }
    add_hash(&copy->of_file, data);
    bool written = !work->f || fwrite(data, 1, PAK_BANK_SIZE, work->f) == PAK_BANK_SIZE;
    sound_poll_if_low();
    return written ? PAK_OK : PAK_ERR_FILE_WRITE;
}

static void get_tmp_path (const pak_copy_t *copy, char *path, size_t size) {
    snprintf(path, size, "%s.tmp", copy->path);
}

pak_err_t pak_copy_make (pak_copy_t *copy, open_pak_t *pak, pak_progress_t progress, const char *message) {
    copy->of_pak.banks = copy->of_file.banks = 0;
    copy_work_t work = { .copy = copy, .pak = pak, .f = copy->path ? safe_file_open(copy->path) : NULL };
    if (copy->path && !work.f) {
        return PAK_ERR_FILE_WRITE;
    }
    if (work.f) {
        setvbuf(work.f, NULL, _IONBF, 0);       // Whole banks are written, and the memory is needed
    }
    pak_err_t err = pak_io_read_banks(pak->port, pak->banks, pak->bank_data, copy_bank, &work, progress, message);
    if (!work.f) {
        return err;
    }
    if (err != PAK_OK) {
        safe_file_discard(work.f, copy->path);
        return err;
    }
    if (!safe_file_close(work.f, copy->path)) {
        return PAK_ERR_FILE_WRITE;
    }
    char tmp_path[600];
    get_tmp_path(copy, tmp_path, sizeof(tmp_path));
    if (!pak_banks_are_in(tmp_path, &copy->of_file, pak->bank_data)) {
        pak_copy_drop(copy);
        return PAK_ERR_FILE_WRITE;
    }
    return PAK_OK;
}

bool pak_copy_keep (const pak_copy_t *copy) {
    bool kept = safe_file_replace(copy->path);
    if (!kept) {
        pak_copy_drop(copy);
    }
    return kept;
}

void pak_copy_drop (const pak_copy_t *copy) {
    char tmp_path[600];
    get_tmp_path(copy, tmp_path, sizeof(tmp_path));
    file_delete(tmp_path);
}
