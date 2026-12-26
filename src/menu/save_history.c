/**
 * @file save_history.c
 * @brief Copies of earlier save files, made when a game starts
 * @ingroup menu
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "menu_paths.h"
#include "save_history.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/safe_file.h"

#define CHUNK_SIZE          (16 * 1024)
#define COPY_PATH_LENGTH    (192)
#define FIRST_REAL_YEAR     (2020)
#define NUMBER_MAX          (99999)
#define CHECKSUM_LENGTH     (6)
#define CHECKSUM_RANGE      (2176782336u)   // 36 to the power of 6
#define ASIDE_MAX           (99)

// On exFAT, losing power while an entry is written across the end of a sector leaves half of it, and FatFs can't read
// past that. The entries of names with 16 to 30 letters never cross one, if all names in a folder are like that.
#define NAME_UNITS_MIN      (16)
#define FOLDER_HEAD         (6)
#define FOLDER_TAIL         (13)
#define FOLDER_UNITS        (FOLDER_HEAD + 2 + FOLDER_TAIL)
#define UNFINISHED_NAME     "not finished.tmp"
#define MARKER_START        "put back "
#define MARKER_END          ".tmp"

typedef struct {
    uint64_t hash;
    bool blank;
} contents_t;

/** The folder with the copies of a game. */
typedef struct {
    char path[COPY_PATH_LENGTH];
    save_history_t history;
    uint32_t next_number;
    char marker[SAVE_HISTORY_NAME_LENGTH];      // see create_marker, or empty
    char leftover[SAVE_HISTORY_NAME_LENGTH];    // from a power cut or a full card, or empty
} folder_t;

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

/** Letters as FAT counts them, in UTF-16. */
static int get_units (const char *text, size_t length) {
    int units = 0;
    for (size_t i = 0; i < length; i++) {
        uint8_t byte = text[i];
        units += ((byte & 0xC0) != 0x80) + (byte >= 0xF0);
    }
    return units;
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

    // The name is for people. Without the region, and without the middle if it is long.
    const char *region = memchr(name, '(', length);
    if (region && region > name && name[length - 1] == ')') {
        length = region - name;
    }
    while (length > 1 && name[length - 1] == ' ') {
        length--;
    }
    size_t head = length;
    size_t tail = length;
    if (get_units(name, length) > FOLDER_UNITS) {
        while (get_units(name, head) > FOLDER_HEAD || (name[head] & 0xC0) == 0x80) {
            head--;
        }
        tail = 0;
        while (get_units(name + tail, length - tail) > FOLDER_TAIL || (name[tail] & 0xC0) == 0x80) {
            tail++;
        }
    }
    int units = get_units(name, head) + (tail < length ? 2 + get_units(name + tail, length - tail) : 0);
    int digits = 8;
    while (units + 1 + digits < NAME_UNITS_MIN) {
        digits++;
    }
    char id[17];
    snprintf(id, sizeof(id), "%016llX", (unsigned long long)hash);
    snprintf(out, COPY_PATH_LENGTH, "%s/%.*s%s%.*s %s", directory, (int)head, name, tail < length ? ".." : "",
        (int)(length - tail), name + tail, id + 16 - digits);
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
    contents->hash = hash;
    return ok;
}

/** Copy a file and read the result back. */
static bool copy_file (const char *from, const char *to, size_t size, uint64_t hash) {
    // "x" refuses to open a file that is already there.
    FILE *f = open_unbuffered(to, "wbx");
    if (!f) {
        return false;
    }
    contents_t contents;
    bool ok = read_contents(from, size, f, &contents) && contents.hash == hash;
    ok = (fclose(f) == 0) && ok;
    play_music();
    ok = ok && read_contents(to, size, NULL, &contents) && contents.hash == hash;
    if (!ok) {
        file_delete(to);
    }
    return ok;
}

static void get_checksum_text (uint32_t checksum, char out[CHECKSUM_LENGTH + 1]) {
    out[CHECKSUM_LENGTH] = '\0';
    for (int i = CHECKSUM_LENGTH - 1; i >= 0; i--, checksum /= 36) {
        out[i] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[checksum % 36];
    }
}

static bool parse_checksum (const char *text, const char *extension, uint32_t *checksum) {
    char *end;
    *checksum = strtoul(text, &end, 36);
    return end == text + CHECKSUM_LENGTH && strcasecmp(end, extension) == 0;
}

/**
 * The names are like "007 2026-12-25 2001 K3F9ZQ.sav", or "007 no date K3F9ZQ.sav" if the clock was not set.
 * With more digits the date is "20261225", so that they have at most 30 letters.
 */
static bool parse_name (const char *name, save_copy_t *copy) {
    size_t length = strlen(name);
    size_t digits = strspn(name, "0123456789");
    size_t date = digits == 3 ? strlen("2026-12-25 2001") : strlen("20261225 2001");
    size_t rest = digits + strlen("  K3F9ZQ.sav");
    if (digits < 3 || digits > 5 || (length != rest + strlen("no date") && length != rest + date)) {
        return false;
    }
    const char *checksum = name + length - strlen("K3F9ZQ.sav");
    if (name[digits] != ' ' || checksum[-1] != ' ' || !parse_checksum(checksum, ".sav", &copy->checksum)) {
        return false;
    }
    copy->number = strtoul(name, NULL, 10);
    snprintf(copy->name, sizeof(copy->name), "%s", name);
    return true;
}

static bool is_marker (const char *name, uint32_t *checksum) {
    return strncasecmp(name, MARKER_START, strlen(MARKER_START)) == 0
        && strlen(name) == strlen(MARKER_START) + CHECKSUM_LENGTH + strlen(MARKER_END)
        && parse_checksum(name + strlen(MARKER_START), MARKER_END, checksum);
}

/** On FAT32, losing power while a file is deleted can leave its short name, such as "001202~1.SAV". */
static bool is_short_name (const char *name) {
    return strlen(name) <= 12 && strchr(name, '~') && (strspn(name, "0123456789") >= 3
        || strncasecmp(name, "NOTFIN", 6) == 0 || strncasecmp(name, "PUTBAC", 6) == 0);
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
    folder_t *folder = arg;
    save_copy_t copy;
    uint32_t checksum;
    if (is_directory) {
        return;
    }
    bool is_copy = parse_name(name, &copy);
    if (is_copy && is_save_size(size)) {
        copy.size = size;
        add_copy(&folder->history, &copy);
    } else if (is_marker(name, &checksum)) {
        snprintf(folder->marker, sizeof(folder->marker), "%s", name);
    } else if (is_copy || strcasecmp(name, UNFINISHED_NAME) == 0 || is_short_name(name)) {
        // A file gets its size when it is closed, so one that was being written has none.
        snprintf(folder->leftover, sizeof(folder->leftover), "%s", name);
    }
}

static bool read_folder (folder_t *folder) {
    folder->history.count = 0;
    folder->marker[0] = folder->leftover[0] = '\0';
    bool ok = directory_read(folder->path, add_entry, folder) != DIRECTORY_ERROR;
    folder->next_number = folder->history.count > 0 ? folder->history.copies[0].number + 1 : 1;
    play_music();
    return ok;
}

/** Losing power while a file is renamed can leave two names for its data. */
static bool drop_second_name (const folder_t *folder, const char *name, const save_copy_t *keep) {
    char path[COPY_PATH_LENGTH];
    char keep_path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, name, path);
    get_copy_path(folder->path, keep->name, keep_path);
    return file_drop_second_name(path, keep_path);
}

/** Remove what a power cut or a full card left behind. Nothing else may be deleted here before this worked. */
static bool clean_folder (folder_t *folder) {
    const save_history_t *history = &folder->history;
    for (int tries = 0; folder->leftover[0]; tries++) {
        for (int i = 0; i < history->count; i++) {
            if (!drop_second_name(folder, folder->leftover, &history->copies[i])) {
                return false;
            }
        }
        char path[COPY_PATH_LENGTH];
        get_copy_path(folder->path, folder->leftover, path);
        file_delete(path);
        if (tries == SAVE_HISTORY_LISTED_MAX || !read_folder(folder)) {
            return false;
        }
    }
    bool twice = false;
    for (int i = 0; i < history->count; i++) {
        for (int k = i + 1; k < history->count; k++) {
            if (history->copies[i].checksum == history->copies[k].checksum && history->copies[i].size == history->copies[k].size) {
                twice = true;
                if (!drop_second_name(folder, history->copies[k].name, &history->copies[i])) {
                    return false;
                }
            }
        }
    }
    return !twice || read_folder(folder);
}

/** Free the result. NULL if the folder can't be read, or nothing may be changed in it. */
static folder_t *open_folder (const game_save_t *save) {
    folder_t *folder = malloc(sizeof(folder_t));
    if (folder) {
        get_folder(save, folder->path);
        if (!read_folder(folder) || !clean_folder(folder)) {
            free(folder);
            folder = NULL;
        }
    }
    return folder;
}

static int find_copy (const folder_t *folder, uint32_t checksum, size_t size) {
    for (int i = 0; i < folder->history.count; i++) {
        if (folder->history.copies[i].checksum == checksum && folder->history.copies[i].size == size) {
            return i;
        }
    }
    return -1;
}

/** The copy that was being put back when power was lost, or -1. */
static int find_marked (const folder_t *folder, size_t size) {
    uint32_t checksum;
    return is_marker(folder->marker, &checksum) ? find_copy(folder, checksum, size) : -1;
}

/** Returns false if the contents are not what the name says. */
static bool read_copy_contents (const folder_t *folder, const save_copy_t *copy, contents_t *contents) {
    char path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, copy->name, path);
    return read_contents(path, copy->size, NULL, contents) && contents->hash % CHECKSUM_RANGE == copy->checksum;
}

/** `date` can be NULL. */
static void set_name (save_copy_t *copy, const struct tm *date) {
    char text[24] = "no date";
    if (date) {
        strftime(text, sizeof(text), copy->number > 999 ? "%Y%m%d %H%M" : "%Y-%m-%d %H%M", date);
    }
    char checksum[CHECKSUM_LENGTH + 1];
    get_checksum_text(copy->checksum, checksum);
    snprintf(copy->name, sizeof(copy->name), "%03u %s %s.sav", (unsigned)copy->number, text, checksum);
}

static bool create_copy (const game_save_t *save, folder_t *folder, size_t size, uint64_t hash, time_t now, save_copy_t *copy) {
    if (folder->next_number > NUMBER_MAX || directory_create(folder->path)) {
        return false;
    }
    char tmp[COPY_PATH_LENGTH];
    get_copy_path(folder->path, UNFINISHED_NAME, tmp);
    play_music();
    if (!copy_file(save->path, tmp, size, hash)) {
        return false;
    }

    *copy = (save_copy_t) { .number = folder->next_number++, .checksum = hash % CHECKSUM_RANGE, .size = size };
    struct tm *tm = now > 0 ? localtime(&now) : NULL;
    bool has_date = tm && tm->tm_year + 1900 >= FIRST_REAL_YEAR && tm->tm_year + 1900 <= 9999;
    set_name(copy, has_date ? tm : NULL);
    char path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, copy->name, path);
    bool ok = file_rename(tmp, path);
    // Losing power while a folder grows can damage its end, where a new name can't be found again.
    ok = file_get_state(path, NULL) == FILE_FOUND && ok;
    play_music();
    return ok;
}

/** Make a copy the newest one, so that it is not the next to go. If this fails it stays where it is. */
static void renew_copy (folder_t *folder, const save_copy_t *copy) {
    if (folder->next_number > NUMBER_MAX || copy->number + 1 == folder->next_number) {
        return;
    }
    struct tm date;
    save_copy_t renewed = *copy;
    renewed.number = folder->next_number++;
    set_name(&renewed, save_history_get_date(copy, &date) ? &date : NULL);
    char from[COPY_PATH_LENGTH];
    char to[COPY_PATH_LENGTH];
    get_copy_path(folder->path, copy->name, from);
    get_copy_path(folder->path, renewed.name, to);
    file_rename(from, to);
    play_music();
}

/**
 * Make sure that there is a copy of the present save. `in_use` is a copy that must stay, or NULL.
 * With `verify` a copy that is already there is read too, because the present save is about to go.
 */
static bool keep_contents (const game_save_t *save, folder_t *folder, size_t size, const contents_t *contents, time_t now,
        const save_copy_t *in_use, bool verify, save_copy_t *kept) {
    const save_history_t *history = &folder->history;
    int known = find_copy(folder, contents->hash % CHECKSUM_RANGE, size);
    if (known >= 0) {
        *kept = history->copies[known];
        contents_t actual;
        if (!verify || (read_copy_contents(folder, kept, &actual) && actual.hash == contents->hash)) {
            return true;
        }
    }
    if (!create_copy(save, folder, size, contents->hash, now, kept)) {
        return false;
    }
    // The old copies only go after the new one was read back.
    int count = history->count + 1;
    for (int i = history->count - 1; i >= 0; i--) {
        const save_copy_t *copy = &history->copies[i];
        if (i == known || (count > SAVE_HISTORY_COPIES && (!in_use || strcmp(copy->name, in_use->name) != 0))) {
            char path[COPY_PATH_LENGTH];
            get_copy_path(folder->path, copy->name, path);
            file_delete(path);
            play_music();
            count--;
        }
    }
    return true;
}

static save_present_t read_present (const game_save_t *save, size_t *size, contents_t *contents) {
    *size = 0;
    int64_t actual;
    bool leftover;
    file_state_t state = save->path[0] ? safe_file_check(save->path, &actual, &leftover) : FILE_ERROR;
    play_music();
    if (state == FILE_ERROR) {
        return SAVE_PRESENT_UNKNOWN;
    }
    if (state == FILE_MISSING || actual == 0) {
        return SAVE_PRESENT_NONE;
    }
    *size = actual;
    if (!is_save_size(actual) || (save->size > 0 && *size != save->size)) {
        return SAVE_PRESENT_UNUSABLE;
    }
    // Reading can fail once and work the next time.
    if (!read_contents(save->path, *size, NULL, contents) && !read_contents(save->path, *size, NULL, contents)) {
        return SAVE_PRESENT_UNUSABLE;
    }
    if (leftover) {
        // It would come back when somebody deletes the save.
        char tmp[SAVE_HISTORY_PATH_LENGTH + 4];
        snprintf(tmp, sizeof(tmp), "%s.tmp", save->path);
        file_delete(tmp);
    }
    return contents->blank ? SAVE_PRESENT_BLANK : SAVE_PRESENT_GOOD;
}

static void delete_marker (folder_t *folder) {
    if (folder->marker[0]) {
        char path[COPY_PATH_LENGTH];
        get_copy_path(folder->path, folder->marker, path);
        file_delete(path);
        folder->marker[0] = '\0';
    }
}

/** While this file is there, the save file can be a mix of two saves, and the next start puts the copy back again. */
static bool create_marker (folder_t *folder, const save_copy_t *copy) {
    char name[SAVE_HISTORY_NAME_LENGTH];
    char checksum[CHECKSUM_LENGTH + 1];
    get_checksum_text(copy->checksum, checksum);
    snprintf(name, sizeof(name), MARKER_START "%s" MARKER_END, checksum);
    if (strcasecmp(name, folder->marker) == 0) {
        return true;
    }
    char path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, name, path);
    FILE *f = fopen(path, "wbx");
    if (!f || fclose(f) != 0 || file_get_state(path, NULL) != FILE_FOUND) {
        file_delete(path);
        return false;
    }
    delete_marker(folder);
    snprintf(folder->marker, sizeof(folder->marker), "%s", name);
    return true;
}

/** Tell if a save is what a power cut left while `target` was written over another copy. */
static bool is_mix (const game_save_t *save, const folder_t *folder, const save_copy_t *target) {
    bool mix = false;
    uint8_t *chunks = malloc(3 * CHUNK_SIZE);
    for (int i = 0; chunks && !mix && i < folder->history.count; i++) {
        const save_copy_t *other = &folder->history.copies[i];
        if (other->size != target->size) {
            continue;
        }
        char target_path[COPY_PATH_LENGTH];
        char other_path[COPY_PATH_LENGTH];
        get_copy_path(folder->path, target->name, target_path);
        get_copy_path(folder->path, other->name, other_path);
        FILE *files[] = { open_unbuffered(save->path, "rb"), open_unbuffered(target_path, "rb"), open_unbuffered(other_path, "rb") };
        mix = files[0] && files[1] && files[2];
        for (size_t done = 0; mix && done < target->size; done += CHUNK_SIZE) {
            size_t length = target->size - done < CHUNK_SIZE ? target->size - done : CHUNK_SIZE;
            for (int k = 0; k < 3; k++) {
                mix = mix && fread(chunks + k * CHUNK_SIZE, 1, length, files[k]) == length;
            }
            for (size_t at = 0; mix && at < length; at += FS_SECTOR_SIZE) {
                mix = memcmp(chunks + at, chunks + CHUNK_SIZE + at, FS_SECTOR_SIZE) == 0
                    || memcmp(chunks + at, chunks + 2 * CHUNK_SIZE + at, FS_SECTOR_SIZE) == 0;
            }
            play_music();
        }
        for (int k = 0; k < 3; k++) {
            if (files[k]) {
                fclose(files[k]);
            }
        }
    }
    free(chunks);
    return mix;
}

/** Write a copy over the save file, which has the same size, and read it back. */
static bool overwrite (const game_save_t *save, const folder_t *folder, const save_copy_t *copy, uint64_t hash) {
    char path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, copy->name, path);
    uint8_t *chunk = malloc(CHUNK_SIZE);
    FILE *f = chunk ? open_unbuffered(path, "rb") : NULL;
    bool ok = f != NULL;
    for (size_t done = 0; ok && done < copy->size; done += CHUNK_SIZE) {
        size_t length = copy->size - done < CHUNK_SIZE ? copy->size - done : CHUNK_SIZE;
        ok = fread(chunk, 1, length, f) == length && file_overwrite(save->path, done, chunk, length);
        play_music();
    }
    if (f) {
        fclose(f);
    }
    free(chunk);
    contents_t contents;
    return ok && read_contents(save->path, copy->size, NULL, &contents) && contents.hash == hash;
}

/** `kept` is the copy of the present save, or NULL if that is already a mix. */
static save_history_err_t put_over (const game_save_t *save, folder_t *folder, const save_copy_t *copy, uint64_t hash,
        const save_copy_t *kept, uint64_t kept_hash) {
    // Nothing in the folder of the save changes, so losing power can't damage that.
    if (!create_marker(folder, copy)) {
        return kept ? SAVE_HISTORY_ERR_WRITE : SAVE_HISTORY_ERR_UNSURE;
    }
    if (overwrite(save, folder, copy, hash)) {
        return SAVE_HISTORY_OK;
    }
    if (kept && overwrite(save, folder, kept, kept_hash)) {
        delete_marker(folder);
        return SAVE_HISTORY_ERR_WRITE;
    }
    return SAVE_HISTORY_ERR_UNSURE;
}

/** Give a save that can't be copied another name, so that it is not lost. */
static bool move_aside (const char *path) {
    for (int i = 1; i <= ASIDE_MAX; i++) {
        char aside[SAVE_HISTORY_PATH_LENGTH + 8];
        snprintf(aside, sizeof(aside), (i == 1) ? "%s.bak" : "%s.bak%d", path, i);
        if (!file_drop_second_name(aside, path)) {
            return false;
        }
        if (file_is_missing(aside)) {
            // See create_copy. Check that a new name can be found again.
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

/** For a save file that is not there or not of use. */
static save_history_err_t put_new (const game_save_t *save, const folder_t *folder, const save_copy_t *copy, uint64_t hash, save_present_t present) {
    char tmp[SAVE_HISTORY_PATH_LENGTH + 4];
    snprintf(tmp, sizeof(tmp), "%s", save->path);
    char *slash = strrchr(tmp, '/');
    if (slash) {
        // The game can have moved to a folder that has no saves yet.
        *slash = '\0';
        if (strchr(tmp, '/') && directory_create(tmp)) {
            return SAVE_HISTORY_ERR_WRITE;
        }
    }
    snprintf(tmp, sizeof(tmp), "%s.tmp", save->path);
    file_delete(tmp);
    char from[COPY_PATH_LENGTH];
    get_copy_path(folder->path, copy->name, from);
    if (!file_is_missing(tmp) || !copy_file(from, tmp, copy->size, hash)) {
        return SAVE_HISTORY_ERR_WRITE;
    }
    if (present == SAVE_PRESENT_UNUSABLE && !move_aside(save->path)) {
        file_delete(tmp);
        return file_exists((char *)save->path) ? SAVE_HISTORY_ERR_KEEP : SAVE_HISTORY_ERR_UNSURE;
    }
    if (!file_rename(tmp, save->path)) {
        safe_file_recover(save->path);
    }
    contents_t contents;
    if (read_contents(save->path, copy->size, NULL, &contents) && contents.hash == hash) {
        return SAVE_HISTORY_OK;
    }
    if (present == SAVE_PRESENT_NONE && file_is_missing(save->path) && file_delete(tmp)) {
        return SAVE_HISTORY_ERR_WRITE;
    }
    return SAVE_HISTORY_ERR_UNSURE;
}

static save_history_err_t restore (const game_save_t *save, folder_t *folder, const save_copy_t *wanted, time_t now,
        save_present_t present, size_t size, const contents_t *contents) {
    // Its number can have changed, see renew_copy.
    int index = find_copy(folder, wanted->checksum, wanted->size);
    contents_t copy_contents;
    if (index < 0 || !read_copy_contents(folder, &folder->history.copies[index], &copy_contents)) {
        return SAVE_HISTORY_ERR_DAMAGED;
    }
    save_copy_t copy = folder->history.copies[index];

    save_history_err_t err = SAVE_HISTORY_OK;
    if (present != SAVE_PRESENT_GOOD) {
        err = put_new(save, folder, &copy, copy_contents.hash, present);
    } else if (size != copy.size || contents->hash != copy_contents.hash) {
        int marked = find_marked(folder, size);
        bool mix = marked >= 0 && is_mix(save, folder, &folder->history.copies[marked]);
        save_copy_t kept;
        if (!mix && !keep_contents(save, folder, size, contents, now, &copy, true, &kept)) {
            return SAVE_HISTORY_ERR_KEEP;
        }
        err = size == copy.size ? put_over(save, folder, &copy, copy_contents.hash, mix ? NULL : &kept, contents->hash)
            : put_new(save, folder, &copy, copy_contents.hash, present);
    }
    if (err == SAVE_HISTORY_OK) {
        delete_marker(folder);
        renew_copy(folder, &copy);
    }
    return err;
}

bool save_history_keep (const game_save_t *save, time_t now) {
    if (!save->path[0]) {
        return true;
    }
    size_t size;
    contents_t contents = {0};
    save_present_t present = read_present(save, &size, &contents);
    if (present == SAVE_PRESENT_UNKNOWN || present == SAVE_PRESENT_UNUSABLE) {
        return false;
    }
    folder_t *folder = open_folder(save);
    if (!folder) {
        return present != SAVE_PRESENT_GOOD;
    }
    bool ok = true;
    int marked = find_marked(folder, size);
    int known = find_copy(folder, contents.hash % CHECKSUM_RANGE, size);
    save_copy_t copy;
    if (present != SAVE_PRESENT_GOOD) {
        delete_marker(folder);
    } else if (marked >= 0 && marked != known) {
        copy = folder->history.copies[marked];
        ok = restore(save, folder, &copy, now, present, size, &contents) == SAVE_HISTORY_OK;
    } else {
        delete_marker(folder);
        ok = keep_contents(save, folder, size, &contents, now, NULL, false, &copy);
        if (known > 0) {
            renew_copy(folder, &copy);
        }
    }
    free(folder);
    return ok;
}

bool save_history_list (const game_save_t *save, save_history_t *history) {
    history->count = 0;
    folder_t *folder = save->path[0] ? malloc(sizeof(folder_t)) : NULL;
    if (!folder) {
        return false;
    }
    get_folder(save, folder->path);
    read_folder(folder);

    size_t size = save->size;
    if (size == 0 && folder->history.count > 0) {
        // The present save was made by the game itself.
        int64_t present = file_get_size((char *)save->path);
        size = is_save_size(present) ? (size_t)present : folder->history.copies[0].size;
    }
    for (int i = 0; i < folder->history.count; i++) {
        const save_copy_t *copy = &folder->history.copies[i];
        if (copy->size == size && find_copy(folder, copy->checksum, size) == i) {
            history->copies[history->count++] = *copy;
        }
    }
    free(folder);
    return history->count > 0;
}

save_present_t save_history_find_present (const game_save_t *save, const save_history_t *history, int *index) {
    size_t size;
    contents_t contents;
    *index = -1;
    save_present_t present = read_present(save, &size, &contents);
    for (int i = 0; present == SAVE_PRESENT_GOOD && *index < 0 && i < history->count; i++) {
        if (history->copies[i].size == size && history->copies[i].checksum == contents.hash % CHECKSUM_RANGE) {
            *index = i;
        }
    }
    return present;
}

save_history_err_t save_history_restore (const game_save_t *save, const save_copy_t *copy, time_t now) {
    size_t size;
    contents_t contents;
    save_present_t present = read_present(save, &size, &contents);
    folder_t *folder = present != SAVE_PRESENT_UNKNOWN ? open_folder(save) : NULL;
    if (!folder) {
        return SAVE_HISTORY_ERR_KEEP;
    }
    save_history_err_t err = restore(save, folder, copy, now, present, size, &contents);
    free(folder);
    return err;
}

bool save_history_get_date (const save_copy_t *copy, struct tm *date) {
    memset(date, 0, sizeof(*date));
    const char *format = strspn(copy->name, "0123456789") == 3 ? "%*u %4d-%2d-%2d %2d%2d " : "%*u %4d%2d%2d %2d%2d ";
    if (sscanf(copy->name, format, &date->tm_year, &date->tm_mon, &date->tm_mday, &date->tm_hour, &date->tm_min) != 5
        || date->tm_mon < 1 || date->tm_mon > 12) {
        return false;
    }
    date->tm_year -= 1900;
    date->tm_mon--;
    return true;
}
