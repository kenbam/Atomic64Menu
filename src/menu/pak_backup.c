/**
 * @file pak_backup.c
 * @brief Controller Pak backups on the SD card, and safe changes to a real pak
 * @ingroup menu
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "menu_paths.h"
#include "pak_backup.h"
#include "pak_banks.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/safe_file.h"
#include "utils/date_text.h"
#include "virtual_pak.h"

#define FIRST_REAL_YEAR     (2020)

static char pak_directory[64];
static char note_directory[64];
static char old_pak_directory[64];
static char old_note_directory[64];

// Undoing and redoing a change shouldn't leave a file each time.
static char last_backup_path[PAK_BACKUP_PATH_LENGTH];
static pak_hashes_t last_backup;


void pak_backup_init (const char *storage_prefix) {
    snprintf(pak_directory, sizeof(pak_directory), "%s" MENU_DIR_PAK_BACKUPS, storage_prefix);
    snprintf(note_directory, sizeof(note_directory), "%s" MENU_DIR_PAK_BACKUPS "/notes", storage_prefix);
    snprintf(old_pak_directory, sizeof(old_pak_directory), "%scpak_saves", storage_prefix);
    snprintf(old_note_directory, sizeof(old_note_directory), "%scpak_saves/notes", storage_prefix);
}

const char *pak_backup_get_folder (int index, bool *of_notes) {
    static const char *const folders[] = { pak_directory, old_pak_directory, note_directory, old_note_directory };
    *of_notes = index >= 2;
    return index < (int)(sizeof(folders) / sizeof(folders[0])) ? folders[index] : NULL;
}

void pak_new_serial (uint8_t serial[24]) {
    static uint32_t counter;
    uint64_t seed = get_ticks_us() ^ ((uint64_t)TICKS_READ() << 32);
    for (int i = 0; i < 24; i++) {
        if (i % 8 == 0) {
            counter++;
            seed = fnv1a64_buf_update(seed ^ FNV1A_64_OFFSET_BASIS, &counter, sizeof(counter));
        }
        serial[i] = seed >> ((i % 8) * 8);
    }
}

/** Read a file into new memory. */
static pak_err_t load_file (const char *path, uint8_t **data, size_t *size, size_t max) {
    *data = NULL;
    safe_file_recover(path);
    int64_t length = file_get_size((char *)path);
    if (length <= 0) {
        return length < 0 ? PAK_ERR_FILE_READ : PAK_ERR_FILE_DAMAGED;
    }
    *size = (uint64_t)length < max ? (size_t)length : max;

    FILE *f = fopen(path, "rb");
    if (!f) {
        return PAK_ERR_FILE_READ;
    }
    setvbuf(f, NULL, _IONBF, 0);    // these are large reads
    *data = malloc(*size);
    pak_err_t err = *data ? PAK_OK : PAK_ERR_MEMORY;
    if (err == PAK_OK && fread(*data, 1, *size, f) != *size) {
        err = PAK_ERR_FILE_READ;
    }
    fclose(f);
    if (err != PAK_OK) {
        free(*data);
        *data = NULL;
    }
    return err;
}

static bool file_matches (const char *path, const uint8_t *data, size_t size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    uint8_t buffer[2048];
    size_t done = 0;
    size_t length;
    while ((length = fread(buffer, 1, sizeof(buffer), f)) > 0) {
        if (length > size - done || memcmp(buffer, data + done, length) != 0) {
            break;
        }
        done += length;
    }
    bool matches = done == size && length == 0 && !ferror(f);
    fclose(f);
    return matches;
}

pak_err_t pak_file_save (const char *path, const uint8_t *data, size_t size) {
    FILE *f = safe_file_open(path);
    if (!f) {
        return PAK_ERR_FILE_WRITE;
    }
    bool written = fwrite(data, 1, size, f) == size;
    if (fclose(f) != 0) {
        written = false;
    }

    char tmp_path[PAK_BACKUP_PATH_LENGTH + 8];
    int length = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    if (length >= (int)sizeof(tmp_path)) {
        return PAK_ERR_FILE_WRITE;
    }
    if (!written || !file_matches(tmp_path, data, size)) {
        file_delete(tmp_path);
        return PAK_ERR_FILE_WRITE;
    }
    return file_rename(tmp_path, path) ? PAK_OK : PAK_ERR_FILE_WRITE;
}

pak_err_t pak_file_check (const char *path, pak_contents_t *contents, int *banks) {
    memset(contents, 0, sizeof(*contents));
    *banks = 0;
    safe_file_recover(path);
    int64_t size = file_get_size((char *)path);
    if (size < PAK_BANK_SIZE) {
        return size < 0 ? PAK_ERR_FILE_READ : PAK_ERR_FILE_DAMAGED;
    }
    FILE *f = pak_banks_open(path);
    if (!f) {
        return PAK_ERR_FILE_READ;
    }

    uint8_t first_page[PAK_PAGE_SIZE];
    uint8_t *header = NULL;
    pak_err_t err = fread(first_page, 1, sizeof(first_page), f) == sizeof(first_page) ? PAK_OK : PAK_ERR_FILE_READ;
    if (err == PAK_OK) {
        *banks = pak_image_banks(first_page);
        size_t header_size = PAK_HEADER_PAGES(*banks) * PAK_PAGE_SIZE;
        if (*banks == 0 || *banks * (int64_t)PAK_BANK_SIZE > size) {
            err = PAK_ERR_FILE_DAMAGED;
        } else if (!(header = malloc(header_size))) {
            err = PAK_ERR_MEMORY;
        } else if (fseek(f, 0, SEEK_SET) != 0 || fread(header, 1, header_size, f) != header_size) {
            err = PAK_ERR_FILE_READ;
        } else if (!pak_image_list(header, contents)) {
            err = PAK_ERR_FILE_DAMAGED;
        }
    }
    free(header);
    fclose(f);
    return err;
}

pak_err_t pak_note_file_load (const char *path, uint8_t **note, size_t *size) {
    uint8_t *file;
    size_t length;
    *note = NULL;
    pak_err_t err = load_file(path, &file, &length, PAK_MAX_BANKS * PAK_BANK_SIZE);
    if (err != PAK_OK) {
        return err;
    }

    if (length % PAK_PAGE_SIZE == PAK_NOTE_HEADER_SIZE && pak_note_header_is_valid(file)) {
        *note = file;
        *size = length;
        return PAK_OK;
    }

    // Older versions only stored the pages, in a file called "GAME.01-NAME.EXT_date.paknote".
    char name[256];
    snprintf(name, sizeof(name), "%s", file_basename((char *)path));
    char *end = strchr(name, '_');
    end = end ? end : strrchr(name, '.');
    if (end) {
        *end = '\0';
    }
    *note = malloc(PAK_NOTE_HEADER_SIZE + length);
    if (!*note) {
        err = PAK_ERR_MEMORY;
    } else if (!pak_note_header_parse(name, *note)) {
        free(*note);
        *note = NULL;
        err = PAK_ERR_FILE_DAMAGED;
    } else {
        memcpy(*note + PAK_NOTE_HEADER_SIZE, file, length);
        *size = PAK_NOTE_HEADER_SIZE + length;
    }
    free(file);
    return err;
}

/** Copy the characters that Windows and FAT accept in a file name. */
static void sanitize_name (const char *in, char *out, size_t size) {
    size_t length = 0;
    for (; *in && length + 1 < size; in++) {
        if (*in >= ' ' && *in < 0x7F && !strchr("\\/:*?\"<>|", *in) && !(*in == ' ' && length == 0)) {
            out[length++] = *in;
        }
    }
    while (length > 0 && (out[length - 1] == ' ' || out[length - 1] == '.')) {
        length--;
    }
    out[length] = '\0';
}

/** Build "directory/kind date what.extension" with a number at the end if that file exists. */
static bool new_path (const char *directory, const char *kind, const char *what, time_t now, const char *extension, char path[PAK_BACKUP_PATH_LENGTH]) {
    if (directory_create((char *)directory)) {
        return false;
    }
    char date[32] = "";
    struct tm *tm = now > 0 ? localtime(&now) : NULL;
    if (tm && tm->tm_year + 1900 >= FIRST_REAL_YEAR) {
        date_text(date, sizeof(date), " %Y-%m-%d %H.%M", tm);
    }
    for (int number = 1; number < 10000; number++) {
        char suffix[16] = "";
        if (number > 1) {
            snprintf(suffix, sizeof(suffix), " (%d)", number);
        }
        int length = snprintf(path, PAK_BACKUP_PATH_LENGTH, "%s/%s%s%s%s%s.%s",
            directory, kind, date, *what ? " " : "", what, suffix, extension);
        if (length >= PAK_BACKUP_PATH_LENGTH) {
            return false;
        }
        safe_file_recover(path);
        if (file_is_missing(path)) {
            return true;
        }
    }
    return false;
}

bool pak_backup_new_path (const pak_contents_t *contents, const char *reason, time_t now, char path[PAK_BACKUP_PATH_LENGTH]) {
    char what[64] = "";
    if (contents && contents->count > 0) {
        char name[32];
        sanitize_name(contents->notes[0].name, name, sizeof(name));
        if (contents->count > 1) {
            snprintf(what, sizeof(what), "%s +%d", name, contents->count - 1);
        } else {
            snprintf(what, sizeof(what), "%s", name);
        }
    }
    if (reason) {
        size_t length = strlen(what);
        snprintf(what + length, sizeof(what) - length, "%s%s", length ? " " : "", reason);
    }
    return new_path(pak_directory, "Pak", what, now, "pak", path);
}

/** Copy the pak to a new file. */
static pak_err_t save_pak (open_pak_t *pak, const char *reason, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    if (!pak_backup_new_path(pak->contents, reason, now, path)) {
        path[0] = '\0';
        return PAK_ERR_FILE_WRITE;
    }
    pak_copy_t copy = { .path = path, .banks = pak->banks };
    pak_err_t err = pak_copy_make(&copy, pak, progress, "Reading the Controller Pak");
    if (err == PAK_OK && reason && last_backup_path[0] && pak_hashes_match(&copy.of_file, &last_backup)
        && pak_banks_are_in(last_backup_path, &last_backup, pak->bank_data)) {
        pak_copy_drop(&copy);
        snprintf(path, PAK_BACKUP_PATH_LENGTH, "%s", last_backup_path);
        return PAK_OK;
    }
    if (err == PAK_OK && !pak_copy_keep(&copy)) {
        err = PAK_ERR_FILE_WRITE;
    }
    if (err == PAK_OK) {
        last_backup = copy.of_file;
        snprintf(last_backup_path, sizeof(last_backup_path), "%s", path);
    } else {
        path[0] = '\0';
    }
    return err;
}

pak_err_t pak_backup_create (int port, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    open_pak_t pak;
    path[0] = '\0';
    pak_err_t err = open_pak_find(&pak, port, 0);
    if (err == PAK_OK) {
        err = save_pak(&pak, NULL, now, path, progress);
    }
    open_pak_close(&pak);
    return err;
}

/** Whether this is the pak that the user saw. */
static bool header_matches (const open_pak_t *pak, const uint8_t *header) {
    // The first block can change when paks are detected.
    if (memcmp(pak->header + PAK_LABEL_SIZE, header + PAK_LABEL_SIZE, PAK_PAGE_SIZE - PAK_LABEL_SIZE) != 0) {
        return false;
    }
    // A broken pak can claim more banks than it has, and the user saw it with those.
    int banks = pak_image_banks(header);
    if (banks > pak->banks) {
        banks = pak->banks;
    }
    size_t size = PAK_HEADER_PAGES(banks > 0 ? banks : 1) * PAK_PAGE_SIZE;
    return memcmp(pak->header + PAK_LABEL_SIZE, header + PAK_LABEL_SIZE, size - PAK_LABEL_SIZE) == 0;
}

typedef struct {
    const open_pak_t *pak;
    const uint16_t *pages;
    int count;
    uint8_t *out;
} note_copy_t;

static pak_err_t copy_note_pages (void *context, int bank, const uint8_t *data) {
    const note_copy_t *copy = context;
    if (!open_pak_is_same(copy->pak, bank, data)) {
        return PAK_ERR_CHANGED;
    }
    for (int i = 0; i < copy->count; i++) {
        if (copy->pages[i] / PAK_BANK_PAGES == bank) {
            memcpy(copy->out + (i * PAK_PAGE_SIZE), data + ((copy->pages[i] % PAK_BANK_PAGES) * PAK_PAGE_SIZE), PAK_PAGE_SIZE);
        }
    }
    return PAK_OK;
}

pak_err_t pak_backup_note (int port, const uint8_t *header, int index, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    open_pak_t pak;
    size_t size = 0;
    uint8_t *note = NULL;
    uint16_t *pages = NULL;
    path[0] = '\0';
    pak_err_t err = open_pak_find(&pak, port, 0);
    if (err == PAK_OK && !header_matches(&pak, header)) {
        err = PAK_ERR_CHANGED;
    }
    if (err == PAK_OK && pak_image_banks(pak.header) > pak.banks) {
        err = PAK_ERR_WRONG_SIZE;       // The save can be in a bank that isn't there, and the header is not complete
    }
    if (err == PAK_OK) {
        pages = malloc(pak.banks * PAK_BANK_PAGES * sizeof(*pages));
        if (pages && !pak_image_start_note(pak.header, index, &note, &size, pages)) {
            err = PAK_ERR_NOTE_DAMAGED;
        } else if (!note) {
            err = PAK_ERR_MEMORY;
        }
    }
    if (err == PAK_OK) {
        note_copy_t copy = { .pak = &pak, .pages = pages, .count = (size - PAK_NOTE_HEADER_SIZE) / PAK_PAGE_SIZE, .out = note + PAK_NOTE_HEADER_SIZE };
        err = pak_io_read_banks(port, pak.banks, pak.bank_data, copy_note_pages, &copy, progress, "Reading the Controller Pak");
    }
    free(pages);
    open_pak_close(&pak);
    if (err == PAK_OK) {
        pak_note_t description;
        char name[32];
        pak_note_header_describe(note, &description);
        sanitize_name(description.name, name, sizeof(name));
        err = new_path(note_directory, "Save", name, now, "paknote", path) ? pak_file_save(path, note, size) : PAK_ERR_FILE_WRITE;
    }
    if (err != PAK_OK) {
        path[0] = '\0';
    }
    free(note);
    return err;
}

/** What the pak should have. Only the pages that change take memory of their own, and those of a file are read when it's their turn. */
typedef struct {
    const uint8_t **pages;              // NULL for those that stay as they are
    uint8_t *header;
    uint16_t *targets;                  // where the pages of a save go
    uint8_t last_page[PAK_PAGE_SIZE];   // of a save that ends within a page
    FILE *file;                         // whole banks, for PAK_CHANGE_REPLACE
    pak_hashes_t file_hashes;
    uint8_t *file_data;                 // one bank of it
} wanted_t;

static void free_wanted (wanted_t *wanted) {
    if (wanted) {
        free(wanted->pages);
        free(wanted->header);
        free(wanted->targets);
        free(wanted->file_data);
        if (wanted->file) {
            fclose(wanted->file);
        }
        free(wanted);
    }
}

static wanted_t *new_wanted (int banks) {
    wanted_t *wanted = calloc(1, sizeof(*wanted));
    if (wanted) {
        wanted->pages = calloc(banks * PAK_BANK_PAGES, sizeof(*wanted->pages));
        wanted->header = malloc(PAK_HEADER_PAGES(banks) * PAK_PAGE_SIZE);
        wanted->targets = malloc(banks * PAK_BANK_PAGES * sizeof(*wanted->targets));
    }
    if (wanted && (!wanted->pages || !wanted->header || !wanted->targets)) {
        free_wanted(wanted);
        return NULL;
    }
    return wanted;
}

/** Read the whole file once. After this, only a card that fails can stop it from getting on the pak. */
static pak_err_t open_file_to_restore (const pak_change_t *change, wanted_t *wanted) {
    pak_contents_t *contents = malloc(sizeof(*contents));
    wanted->file_data = malloc(PAK_BANK_SIZE);
    int banks;
    pak_err_t err = contents && wanted->file_data ? pak_file_check(change->path, contents, &banks) : PAK_ERR_MEMORY;
    free(contents);
    if (err == PAK_OK && banks != change->banks) {
        err = PAK_ERR_FILE_DAMAGED;
    }
    if (err == PAK_OK && !(wanted->file = pak_banks_open(change->path))) {
        err = PAK_ERR_FILE_READ;
    }
    if (err == PAK_OK && !pak_banks_hash(wanted->file, banks, wanted->file_data, &wanted->file_hashes)) {
        err = PAK_ERR_FILE_READ;
    }
    return err;
}

static pak_err_t apply_change (const pak_change_t *change, const open_pak_t *pak, wanted_t *wanted) {
    static const uint8_t empty_page[PAK_PAGE_SIZE];
    int banks = pak->banks;
    int header_pages = PAK_HEADER_PAGES(banks);
    if (change->type == PAK_CHANGE_REPLACE) {
        return open_file_to_restore(change, wanted);
    }

    memcpy(wanted->header, pak->header, header_pages * PAK_PAGE_SIZE);
    pak_io_set_pages(wanted->pages, wanted->header, header_pages);
    if (change->type == PAK_CHANGE_DELETE_NOTE) {
        return pak_image_delete_note(wanted->header, change->index) ? PAK_OK : PAK_ERR_NOTE_DAMAGED;
    }
    if (change->type == PAK_CHANGE_ERASE) {
        uint8_t serial[24];
        pak_new_serial(serial);
        pak_image_format(wanted->header, banks, serial);
        for (int i = header_pages; i < banks * PAK_BANK_PAGES; i++) {
            wanted->pages[i] = empty_page;
        }
        return PAK_OK;
    }

    int count = pak_image_add_note(wanted->header, change->data, change->size, wanted->targets);
    for (int i = 0; i < count; i++) {
        size_t start = PAK_NOTE_HEADER_SIZE + (i * PAK_PAGE_SIZE);
        const uint8_t *page = change->data + start;
        if (change->size - start < PAK_PAGE_SIZE) {
            memcpy(wanted->last_page, page, change->size - start);
            page = wanted->last_page;
        }
        wanted->pages[wanted->targets[i]] = page;
    }
    return count > 0 ? PAK_OK : count < 0 ? PAK_ERR_MEMORY : PAK_ERR_NO_ROOM;
}

/** Where the new contents of a pak and those from before come from. */
typedef struct {
    open_pak_t *pak;
    wanted_t *wanted;
    const char *path;   // of the file to restore
    FILE *backup;       // NULL if there is none
} change_source_t;

static const uint8_t *get_current_bank (void *context, int bank) {
    const change_source_t *source = context;
    // This is faster than the pak. If the card fails, the pak still has the same.
    bool read = source->backup && pak_banks_read(source->backup, bank, source->pak->bank_data, &last_backup);
    return read ? source->pak->bank_data : NULL;
}

static pak_err_t get_wanted_bank (void *context, int bank, const uint8_t *current, const uint8_t **pages) {
    const change_source_t *source = context;
    wanted_t *wanted = source->wanted;
    if (bank < wanted->file_hashes.banks) {
        if (!pak_banks_read_again(&wanted->file, source->path, bank, wanted->file_data, &wanted->file_hashes)) {
            return bank == 0 ? PAK_ERR_FILE_READ : PAK_ERR_FILE_LOST;
        }
        pak_io_set_pages(pages, wanted->file_data, PAK_BANK_PAGES);
        return PAK_OK;
    }
    for (int i = 0; i < PAK_BANK_PAGES; i++) {
        const uint8_t *page = wanted->pages[(bank * PAK_BANK_PAGES) + i];
        pages[i] = page ? page : current + (i * PAK_PAGE_SIZE);
    }
    return PAK_OK;
}

pak_err_t pak_change_apply (int port, const pak_change_t *change, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    path[0] = '\0';
    // Erasing gives a large pak that was used as a small one its full size back.
    int needed = change->type == PAK_CHANGE_ERASE ? PAK_ALL_BANKS : change->type == PAK_CHANGE_REPLACE ? change->banks : 1;

    open_pak_t pak;
    wanted_t *wanted = NULL;
    pak_err_t err = open_pak_find(&pak, port, needed);
    if (err == PAK_OK) {
        wanted = new_wanted(pak.banks);
        if (!wanted) {
            err = PAK_ERR_MEMORY;
        } else if (change->header && !header_matches(&pak, change->header)) {
            err = PAK_ERR_CHANGED;
        } else if (virtual_pak_owns_label(pak.header)) {
            err = PAK_ERR_IN_USE;
        } else {
            err = apply_change(change, &pak, wanted);
        }
    }

    change_source_t source = { .pak = &pak, .wanted = wanted, .path = change->path };
    if (err == PAK_OK) {
        const pak_contents_t *contents = pak.contents;
        bool empty = contents->banks > 0 && contents->count == 0 && contents->free_pages == contents->total_pages;
        if (!empty) {
            err = save_pak(&pak, change->reason, now, path, progress);
            source.backup = err == PAK_OK ? pak_banks_open(path) : NULL;
        }
    }
    if (err == PAK_OK) {
        pak_banks_t banks = { .get_current = get_current_bank, .get_wanted = get_wanted_bank, .bank_data = pak.bank_data, .context = &source };
        err = pak_io_write_banks(port, pak.header, pak.banks, &banks, PAK_LABEL_LAST, progress, "Writing the Controller Pak");
    }
    if (source.backup) {
        fclose(source.backup);
    }
    free_wanted(wanted);
    open_pak_close(&pak);
#ifdef FEATURE_PERF_TRACE
    debugf("PAK change %d with %d banks gave %d\n", (int)change->type, pak.banks, (int)err);
#endif
    return err;
}
