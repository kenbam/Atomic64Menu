/**
 * @file save_history.c
 * @brief Copies of earlier save files, made when a game starts
 * @ingroup menu
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <libdragon.h>

#include "menu_paths.h"
#include "save_history.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/safe_file.h"

#define CHUNK_SIZE          (16 * 1024)
#define GAME_NAME_LENGTH    (64)
#define COPY_PATH_LENGTH    (192)
#define FIRST_REAL_YEAR     (2020)
#define NUMBER_MAX          (99999999)
#define CHECKSUM_LENGTH     (6)
#define CHECKSUM_RANGE      (2176782336u)   // 36 to the power of 6
#define ASIDE_MAX           (99)

typedef enum {
    PRESENT_KEPT,       // or there is nothing to keep
    PRESENT_UNUSABLE,   // wrong size or unreadable
    PRESENT_FAILED,
} present_t;

typedef struct {
    uint32_t checksum;
    bool blank;
} contents_t;

static char directory[64];

/** One call of sound_poll_if_low adds less music than a slow card takes for a chunk. */
static void play_music (void) {
    for (int i = 0; i < 8; i++) {
        sound_poll_if_low();
    }
}


void save_history_init (const char *storage_prefix) {
    snprintf(directory, sizeof(directory), "%s" MENU_DIR_SAVE_HISTORY, storage_prefix);
}

bool save_history_set_path (game_save_t *save, const char *path) {
    size_t length = snprintf(save->path, sizeof(save->path), "%s", path);
    // There has to be room for ".tmp" and ".bak99".
    if (length + 8 > sizeof(save->path)) {
        save->path[0] = '\0';
        return false;
    }
    return true;
}

static bool is_save_size (int64_t size) {
    return size == 512 || size == 2 * 1024 || size == 32 * 1024 || size == 96 * 1024 || size == 128 * 1024;
}

/** The folder has the name of the save file, so a game keeps it when it moves to another folder. */
static void get_folder (const game_save_t *save, char out[COPY_PATH_LENGTH]) {
    const char *name = file_basename((char *)save->path);
    const char *extension = strrchr(name, '.');
    size_t length = extension ? (size_t)(extension - name) : strlen(name);

    // FAT doesn't tell upper and lower case apart.
    uint64_t hash = fnv1a64_str(save->game);
    for (size_t i = 0; i < length; i++) {
        uint8_t letter = tolower((unsigned char)name[i]);
        hash = fnv1a64_buf_update(hash, &letter, 1);
    }

    if (length > GAME_NAME_LENGTH) {
        length = GAME_NAME_LENGTH;
        while (length > 0 && (name[length] & 0xC0) == 0x80) {
            length--;
        }
    }
    snprintf(out, COPY_PATH_LENGTH, "%s/%.*s %08X", directory, (int)length, name, (unsigned)(hash ^ (hash >> 32)));
}

static void get_copy_path (const char *folder, const char *name, char out[COPY_PATH_LENGTH]) {
    snprintf(out, COPY_PATH_LENGTH, "%s/%s", folder, name);
}

static FILE *open_unbuffered (const char *path, const char *mode) {
    FILE *f = fopen(path, mode);
    play_music();
    if (f) {
        setvbuf(f, NULL, _IONBF, 0);    // these are large reads and writes
    }
    return f;
}

/** Read a file of a known size, and write what is read to `out` if that is not NULL. */
static bool read_contents (const char *path, size_t size, FILE *out, contents_t *contents) {
    uint8_t *chunk = malloc(CHUNK_SIZE);
    FILE *f = chunk ? open_unbuffered(path, "rb") : NULL;
    bool ok = f != NULL;
    uint64_t hash = FNV1A_64_OFFSET_BASIS;
    contents->blank = true;
    uint8_t first = 0;
    for (size_t done = 0; ok && done < size;) {
        size_t length = size - done < CHUNK_SIZE ? size - done : CHUNK_SIZE;
        ok = fread(chunk, 1, length, f) == length;
        if (!ok) {
            break;
        }
        if (done == 0) {
            first = chunk[0];
            contents->blank = first == 0x00 || first == 0xFF;
        }
        for (size_t i = 0; contents->blank && i < length; i++) {
            contents->blank = chunk[i] == first;
        }
        hash = fnv1a64_buf_update(hash, chunk, length);
        ok = !out || fwrite(chunk, 1, length, out) == length;
        done += length;
        play_music();
    }
    ok = ok && fgetc(f) == EOF && !ferror(f);
    if (f) {
        fclose(f);
    }
    free(chunk);
    contents->checksum = hash % CHECKSUM_RANGE;
    return ok;
}

/** Copy a file and read the result back. */
static bool copy_file (const char *from, const char *to, size_t size, uint32_t checksum) {
    // "x" refuses to open a file that is already there.
    FILE *f = open_unbuffered(to, "wbx");
    if (!f) {
        return false;
    }
    contents_t contents;
    bool ok = read_contents(from, size, f, &contents) && contents.checksum == checksum;
    ok = (fclose(f) == 0) && ok;
    play_music();
    ok = ok && read_contents(to, size, NULL, &contents) && contents.checksum == checksum;
    if (!ok) {
        file_delete(to);
    }
    return ok;
}

/**
 * The names are like "007 2026-12-25 2001 K3F9ZQ.sav", or "007 no date K3F9ZQ.sav" if the clock was not set.
 * On exFAT a name with 16 to 30 letters never crosses the end of a sector here, so a power cut can't leave half of one.
 */
static bool parse_name (const char *name, save_copy_t *copy) {
    size_t length = strlen(name);
    size_t digits = strspn(name, "0123456789");
    if (length >= SAVE_HISTORY_NAME_LENGTH || digits < 3 || digits > 8
        || (length != digits + strlen(" no date K3F9ZQ.sav") && length != digits + strlen(" 2026-12-25 2001 K3F9ZQ.sav"))) {
        return false;
    }
    const char *checksum = name + length - strlen("K3F9ZQ.sav");
    char *end;
    copy->number = strtoul(name, NULL, 10);
    copy->checksum = strtoul(checksum, &end, 36);
    if (name[digits] != ' ' || checksum[-1] != ' ' || end != checksum + CHECKSUM_LENGTH || strcasecmp(end, ".sav") != 0) {
        return false;
    }
    snprintf(copy->name, sizeof(copy->name), "%s", name);
    return true;
}

static int compare_copies (const save_copy_t *a, const save_copy_t *b) {
    if (a->number != b->number) {
        return a->number < b->number ? 1 : -1;
    }
    return strcasecmp(b->name, a->name);
}

static void add_copy (save_history_t *history, const save_copy_t *copy) {
    int position = history->count;
    while (position > 0 && compare_copies(copy, &history->copies[position - 1]) < 0) {
        position--;
    }
    if (position == SAVE_HISTORY_LISTED_MAX) {
        return;
    }
    if (history->count < SAVE_HISTORY_LISTED_MAX) {
        history->count++;
    }
    for (int i = history->count - 1; i > position; i--) {
        history->copies[i] = history->copies[i - 1];
    }
    history->copies[position] = *copy;
}

static void add_entry (void *arg, const char *name, int64_t size, bool is_directory) {
    save_copy_t copy;
    // A file gets its size when it is closed, so one that was being written has none.
    if (!is_directory && is_save_size(size) && parse_name(name, &copy)) {
        copy.size = size;
        add_copy(arg, &copy);
    }
}

/** Get all copies in a folder. Returns false if there may be more. */
static bool read_folder (const char *folder, save_history_t *history) {
    history->count = 0;
    return directory_read(folder, add_entry, history) != DIRECTORY_ERROR;
}

static void find_incomplete (void *arg, const char *name, int64_t size, bool is_directory) {
    save_copy_t copy;
    if (!is_directory && !is_save_size(size) && parse_name(name, &copy)) {
        snprintf(arg, SAVE_HISTORY_NAME_LENGTH, "%s", copy.name);
    }
}

/** Remove what a power cut or a full card left behind. */
static void remove_incomplete (const char *folder) {
    char name[SAVE_HISTORY_NAME_LENGTH];
    char path[COPY_PATH_LENGTH];
    do {
        name[0] = '\0';
        directory_read(folder, find_incomplete, name);
        get_copy_path(folder, name, path);
    } while (name[0] && file_delete(path));
}

static bool create_copy (const game_save_t *save, const char *folder, const save_history_t *history, size_t size, uint32_t checksum, time_t now) {
    uint32_t number = history->count > 0 ? history->copies[0].number + 1 : 1;
    if (number > NUMBER_MAX || directory_create((char *)folder)) {
        return false;
    }
    char date[24] = "no date";
    struct tm *tm = now > 0 ? localtime(&now) : NULL;
    if (tm && tm->tm_year + 1900 >= FIRST_REAL_YEAR && tm->tm_year + 1900 <= 9999) {
        strftime(date, sizeof(date), "%Y-%m-%d %H%M", tm);
    }
    char name[SAVE_HISTORY_NAME_LENGTH];
    char path[COPY_PATH_LENGTH];
    char text[CHECKSUM_LENGTH + 1] = "";
    uint32_t rest = checksum;
    for (int i = CHECKSUM_LENGTH - 1; i >= 0; i--, rest /= 36) {
        text[i] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[rest % 36];
    }
    snprintf(name, sizeof(name), "%03u %s %s.sav", (unsigned)number, date, text);
    get_copy_path(folder, name, path);
    play_music();
    // It gets its name at once. Renaming could leave two names for the same data if power is lost.
    return copy_file(save->path, path, size, checksum);
}

/** `in_use` is a copy that must stay, or NULL. */
static present_t keep_present (const game_save_t *save, time_t now, const save_copy_t *in_use) {
    safe_file_recover(save->path);
    struct stat st;
    if (stat(save->path, &st)) {
        return errno == ENOENT ? PRESENT_KEPT : PRESENT_FAILED;
    }
    if (!is_save_size(st.st_size) || (save->size > 0 && (size_t)st.st_size != save->size)) {
        return PRESENT_UNUSABLE;
    }
    contents_t contents;
    // Reading can fail once and work the next time.
    if (!read_contents(save->path, st.st_size, NULL, &contents) && !read_contents(save->path, st.st_size, NULL, &contents)) {
        return PRESENT_UNUSABLE;
    }
    if (contents.blank) {
        return PRESENT_KEPT;
    }

    save_history_t *history = malloc(sizeof(save_history_t));
    if (!history) {
        return PRESENT_FAILED;
    }
    char folder[COPY_PATH_LENGTH];
    get_folder(save, folder);
    bool ok = read_folder(folder, history);
    play_music();
    bool known = false;
    for (int i = 0; i < history->count; i++) {
        known |= history->copies[i].checksum == contents.checksum && history->copies[i].size == (size_t)st.st_size;
    }
    if (ok && !known) {
        remove_incomplete(folder);
        ok = create_copy(save, folder, history, st.st_size, contents.checksum, now);
        // The old copies only go after the new one was read back.
        int count = history->count + 1;
        for (int i = history->count - 1; ok && i >= 0 && count > SAVE_HISTORY_COPIES; i--) {
            if (!in_use || strcmp(history->copies[i].name, in_use->name) != 0) {
                char path[COPY_PATH_LENGTH];
                get_copy_path(folder, history->copies[i].name, path);
                file_delete(path);
                play_music();
                count--;
            }
        }
    }
    free(history);
    return ok ? PRESENT_KEPT : PRESENT_FAILED;
}

bool save_history_keep (const game_save_t *save, time_t now) {
    return !save->path[0] || keep_present(save, now, NULL) == PRESENT_KEPT;
}

bool save_history_list (const game_save_t *save, save_history_t *history) {
    history->count = 0;
    if (!save->path[0]) {
        return false;
    }
    char folder[COPY_PATH_LENGTH];
    get_folder(save, folder);
    read_folder(folder, history);

    size_t size = save->size;
    if (size == 0 && history->count > 0) {
        // The present save was made by the game itself.
        int64_t present = file_get_size((char *)save->path);
        size = is_save_size(present) ? (size_t)present : history->copies[0].size;
    }
    int count = 0;
    for (int i = 0; i < history->count; i++) {
        if (history->copies[i].size == size) {
            history->copies[count++] = history->copies[i];
        }
    }
    history->count = count;
    return count > 0;
}

int save_history_find_present (const game_save_t *save, const save_history_t *history) {
    contents_t contents;
    if (history->count == 0 || file_get_size((char *)save->path) != (int64_t)history->copies[0].size
        || !read_contents(save->path, history->copies[0].size, NULL, &contents)) {
        return -1;
    }
    for (int i = 0; i < history->count; i++) {
        if (history->copies[i].checksum == contents.checksum) {
            return i;
        }
    }
    return -1;
}

/** Give a save that can't be copied another name, so that it is not lost. */
static bool move_aside (const char *path, char aside[SAVE_HISTORY_PATH_LENGTH]) {
    for (int i = 1; i <= ASIDE_MAX; i++) {
        snprintf(aside, SAVE_HISTORY_PATH_LENGTH, (i == 1) ? "%s.bak" : "%s.bak%d", path, i);
        file_drop_second_name(aside, path);
        if (file_is_missing(aside)) {
            // Losing power while a directory grows can damage its end. Check that a new name there can be found again.
            FILE *f = fopen(aside, "wbx");
            if (!f || fclose(f) != 0 || !file_delete(aside)) {
                return false;
            }
            // An error at the end of the renaming can come after it was done.
            return file_rename(path, aside) || (file_is_missing(path) && file_exists(aside));
        }
    }
    return false;
}

save_history_err_t save_history_restore (const game_save_t *save, const save_copy_t *copy, time_t now) {
    present_t present = save->path[0] ? keep_present(save, now, copy) : PRESENT_FAILED;
    if (present == PRESENT_FAILED) {
        return SAVE_HISTORY_ERR_KEEP;
    }

    char folder[COPY_PATH_LENGTH];
    char from[COPY_PATH_LENGTH];
    get_folder(save, folder);
    get_copy_path(folder, copy->name, from);
    contents_t contents;
    if (!read_contents(from, copy->size, NULL, &contents) || contents.checksum != copy->checksum) {
        return SAVE_HISTORY_ERR_DAMAGED;
    }

    // The present save stays until the new one was read back. safe_file_recover finishes this after a power cut.
    char tmp[SAVE_HISTORY_PATH_LENGTH];
    snprintf(tmp, sizeof(tmp), "%s.tmp", save->path);
    file_delete(tmp);
    if (!copy_file(from, tmp, copy->size, copy->checksum)) {
        return SAVE_HISTORY_ERR_WRITE;
    }
    char aside[SAVE_HISTORY_PATH_LENGTH];
    if (present == PRESENT_UNUSABLE && !move_aside(save->path, aside)) {
        file_delete(tmp);
        return SAVE_HISTORY_ERR_KEEP;
    }
    if (!file_rename(tmp, save->path)) {
        safe_file_recover(save->path);
    }
    bool ok = read_contents(save->path, copy->size, NULL, &contents) && contents.checksum == copy->checksum;
    return ok ? SAVE_HISTORY_OK : SAVE_HISTORY_ERR_WRITE;
}

bool save_history_get_date (const save_copy_t *copy, struct tm *date) {
    memset(date, 0, sizeof(*date));
    if (sscanf(copy->name, "%*u %4d-%2d-%2d %2d%2d ", &date->tm_year, &date->tm_mon, &date->tm_mday, &date->tm_hour, &date->tm_min) != 5
        || date->tm_mon < 1 || date->tm_mon > 12) {
        return false;
    }
    date->tm_year -= 1900;
    date->tm_mon--;
    return true;
}
