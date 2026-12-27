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
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/safe_file.h"
#include "virtual_pak.h"

#define FIRST_REAL_YEAR     (2020)

static char pak_directory[64];
static char note_directory[64];
static char old_pak_directory[64];
static char old_note_directory[64];

// Undoing and redoing a change shouldn't leave a file each time.
static char last_backup_path[PAK_BACKUP_PATH_LENGTH];
static uint64_t last_backup_hash;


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

pak_err_t pak_file_load_raw (const char *path, uint8_t **data, int *banks) {
    size_t size = 0;
    pak_err_t err = load_file(path, data, &size, PAK_MAX_BANKS * PAK_BANK_SIZE);
    if (err == PAK_OK && (size < PAK_BANK_SIZE || size % PAK_BANK_SIZE != 0)) {
        free(*data);
        *data = NULL;
        err = PAK_ERR_FILE_DAMAGED;
    }
    *banks = size / PAK_BANK_SIZE;
    return err;
}

pak_err_t pak_file_load (const char *path, uint8_t **data, int *banks) {
    size_t size = 0;
    pak_err_t err = load_file(path, data, &size, PAK_MAX_BANKS * PAK_BANK_SIZE);
    if (err != PAK_OK) {
        return err;
    }
    pak_contents_t *contents = malloc(sizeof(*contents));
    *banks = size >= PAK_BANK_SIZE ? pak_image_banks(*data) : 0;
    bool usable = contents && *banks > 0 && (size_t)*banks * PAK_BANK_SIZE <= size && pak_image_list(*data, contents);
    free(contents);
    if (!usable) {
        free(*data);
        *data = NULL;
        return PAK_ERR_FILE_DAMAGED;
    }
    return PAK_OK;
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
        strftime(date, sizeof(date), " %Y-%m-%d %H.%M", tm);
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

pak_err_t pak_read_all (int port, int at_least, uint8_t **data, int *banks, pak_progress_t progress, const char *message) {
    *data = NULL;
    uint8_t first[PAK_PAGE_SIZE];
    pak_err_t err = pak_io_read(port, 0, 1, first, NULL, NULL);
    if (err != PAK_OK) {
        return err;
    }
    int used = pak_image_banks(first);
    *banks = used > at_least ? used : at_least;
    if (used == 0 || at_least > used) {
        int real;
        err = pak_io_count_banks(port, &real);
        if (err != PAK_OK) {
            return err;
        }
        if (at_least > real) {
            return PAK_ERR_TOO_SMALL;
        }
        if (used == 0) {
            *banks = real;
        }
    }
    *data = malloc(*banks * PAK_BANK_SIZE);
    if (!*data) {
        return PAK_ERR_MEMORY;
    }
    err = pak_io_read(port, 0, *banks * PAK_BANK_PAGES, *data, progress, message);
    if (err != PAK_OK) {
        free(*data);
        *data = NULL;
    }
    return err;
}

static pak_err_t save_pak (const uint8_t *data, int banks, const char *reason, time_t now, char path[PAK_BACKUP_PATH_LENGTH]) {
    size_t size = banks * PAK_BANK_SIZE;
    uint64_t hash = fnv1a64_buf(data, size);
    if (reason && hash == last_backup_hash && last_backup_path[0] && file_matches(last_backup_path, data, size)) {
        snprintf(path, PAK_BACKUP_PATH_LENGTH, "%s", last_backup_path);
        return PAK_OK;
    }

    pak_contents_t *contents = malloc(sizeof(*contents));
    if (!contents) {
        return PAK_ERR_MEMORY;
    }
    pak_image_list(data, contents);
    bool named = pak_backup_new_path(contents, reason, now, path);
    free(contents);
    pak_err_t err = named ? pak_file_save(path, data, size) : PAK_ERR_FILE_WRITE;
    if (err == PAK_OK) {
        last_backup_hash = hash;
        snprintf(last_backup_path, sizeof(last_backup_path), "%s", path);
    } else {
        path[0] = '\0';
    }
    return err;
}

pak_err_t pak_backup_create (int port, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    uint8_t *data;
    int banks;
    path[0] = '\0';
    pak_err_t err = pak_read_all(port, 0, &data, &banks, progress, "Reading the Controller Pak");
    if (err == PAK_OK) {
        err = save_pak(data, banks, NULL, now, path);
    }
    free(data);
    return err;
}

static bool header_matches (const uint8_t *data, const uint8_t *header) {
    // The first block can change when paks are detected.
    int banks = pak_image_banks(header);
    size_t size = PAK_HEADER_PAGES(banks > 0 ? banks : 1) * PAK_PAGE_SIZE;
    return memcmp(data + PAK_LABEL_SIZE, header + PAK_LABEL_SIZE, size - PAK_LABEL_SIZE) == 0;
}

pak_err_t pak_backup_note (int port, const uint8_t *header, int index, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    uint8_t *data;
    int banks;
    path[0] = '\0';
    pak_err_t err = pak_read_all(port, 0, &data, &banks, progress, "Reading the Controller Pak");
    if (err != PAK_OK) {
        return err;
    }
    size_t size = 0;
    uint8_t *note = NULL;
    if (!header_matches(data, header)) {
        err = PAK_ERR_CHANGED;
    } else {
        note = pak_image_extract_note(data, index, &size);
        err = note ? PAK_OK : PAK_ERR_NOTE_DAMAGED;
    }
    free(data);
    if (err == PAK_OK) {
        pak_note_t description;
        char name[32];
        pak_note_header_describe(note, &description);
        sanitize_name(description.name, name, sizeof(name));
        err = new_path(note_directory, "Save", name, now, "paknote", path) ? pak_file_save(path, note, size) : PAK_ERR_FILE_WRITE;
    }
    free(note);
    return err;
}

/** What the pak should have. Only the pages that change take memory of their own. */
typedef struct {
    const uint8_t **pages;
    uint8_t *header;
    uint16_t *targets;                  // where the pages of a save go
    uint8_t last_page[PAK_PAGE_SIZE];   // of a save that ends within a page
} wanted_t;

static void free_wanted (wanted_t *wanted) {
    if (wanted) {
        free(wanted->pages);
        free(wanted->header);
        free(wanted->targets);
        free(wanted);
    }
}

static wanted_t *new_wanted (int banks) {
    wanted_t *wanted = calloc(1, sizeof(*wanted));
    if (wanted) {
        wanted->pages = malloc(banks * PAK_BANK_PAGES * sizeof(*wanted->pages));
        wanted->header = malloc(PAK_HEADER_PAGES(banks) * PAK_PAGE_SIZE);
        wanted->targets = malloc(banks * PAK_BANK_PAGES * sizeof(*wanted->targets));
    }
    if (wanted && (!wanted->pages || !wanted->header || !wanted->targets)) {
        free_wanted(wanted);
        return NULL;
    }
    return wanted;
}

static pak_err_t apply_change (const pak_change_t *change, const uint8_t *now, int banks, wanted_t *wanted) {
    static const uint8_t empty_page[PAK_PAGE_SIZE];
    int header_pages = PAK_HEADER_PAGES(banks);
    pak_io_set_pages(wanted->pages, now, banks * PAK_BANK_PAGES);
    if (change->type == PAK_CHANGE_REPLACE) {
        pak_io_set_pages(wanted->pages, change->data, change->banks * PAK_BANK_PAGES);
        return PAK_OK;
    }

    memcpy(wanted->header, now, header_pages * PAK_PAGE_SIZE);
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
    return count > 0 ? PAK_OK : PAK_ERR_NO_ROOM;
}

pak_err_t pak_change_apply (int port, const pak_change_t *change, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress) {
    path[0] = '\0';
    uint8_t *data;
    int banks;
    int needed = change->type == PAK_CHANGE_REPLACE ? change->banks : 0;
    if (change->type == PAK_CHANGE_ERASE) {
        // A large pak that was used as a small one gets its full size back.
        pak_err_t err = pak_io_count_banks(port, &needed);
        if (err != PAK_OK) {
            return err;
        }
    }
    pak_err_t err = pak_read_all(port, needed, &data, &banks, progress, "Reading the Controller Pak");
    if (err != PAK_OK) {
        return err;
    }

    wanted_t *wanted = new_wanted(banks);
    pak_contents_t *contents = malloc(sizeof(*contents));
    if (!wanted || !contents) {
        err = PAK_ERR_MEMORY;
    } else if (change->header && !header_matches(data, change->header)) {
        err = PAK_ERR_CHANGED;
    } else if (virtual_pak_owns_label(data)) {
        err = PAK_ERR_IN_USE;
    } else {
        err = apply_change(change, data, banks, wanted);
    }
    if (err == PAK_OK) {
        bool empty = pak_image_list(data, contents) && contents->count == 0 && contents->free_pages == contents->total_pages;
        if (!empty) {
            err = save_pak(data, banks, change->reason, now, path);
        }
    }
    if (err == PAK_OK) {
        err = pak_io_write(port, wanted->pages, data, banks, PAK_LABEL_LAST, progress, "Writing the Controller Pak");
    }
    free(contents);
    free_wanted(wanted);
    free(data);
#ifdef FEATURE_PERF_TRACE
    debugf("PAK change %d gave %d\n", (int)change->type, (int)err);
#endif
    return err;
}
