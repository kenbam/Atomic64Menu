/**
 * @file save_history.c
 * @brief Copies of earlier save files, made when a game starts
 * @ingroup menu
 */

#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "save_history.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/safe_file.h"

#define CHUNK_SIZE          (16 * 1024)
#define COPY_PATH_LENGTH    (240)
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
#define MARKERS_MAX         (4)
#define TAG_LENGTH          (5)
#define TAG_RANGE           (60466176)      // 36 to the power of 5

typedef struct {
    uint64_t hash;
    bool blank;
} contents_t;

/**
 * A file that is there while a copy is written over the save, such as "put K3F9ZQ on 4GZCLO 1A2B3.tmp".
 * It only says which two copies the save can be a mix of. Whether it is one is decided by comparing the contents.
 */
typedef struct {
    char name[SAVE_HISTORY_NAME_LENGTH];
    uint32_t target;    // checksum of the copy that is put back
    uint32_t other;     // checksum of the copy of the save before
    uint32_t tag;       // from the path of the save, because games in two folders can share the copies
} marker_t;

/** The folder with the copies of a game. */
typedef struct {
    char path[COPY_PATH_LENGTH];
    save_history_t history;
    uint32_t next_number;
    uint32_t tag;                               // of the save, see marker_t
    marker_t markers[MARKERS_MAX];
    int marker_count;
    char leftover[SAVE_HISTORY_NAME_LENGTH];    // from a power cut or a full card, or empty
} folder_t;

static char directory[96];

/** One call of sound_poll_if_low adds less music than a slow card takes for a chunk. */
static void play_music (void) {
    for (int i = 0; i < 8; i++) {
        sound_poll_if_low();
    }
}

void save_history_use_folder (const char *path) {
    assert(strlen(path) < sizeof(directory));
    snprintf(directory, sizeof(directory), "%s", path);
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
    FILE *f = file_create(to) ? open_unbuffered(to, "wb") : NULL;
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

static void get_base36 (uint32_t value, int digits, char *out) {
    out[digits] = '\0';
    for (int i = digits - 1; i >= 0; i--, value /= 36) {
        out[i] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[value % 36];
    }
}

static bool parse_base36 (const char *text, int digits, uint32_t *value) {
    char copy[CHECKSUM_LENGTH + 1] = "";
    for (int i = 0; i < digits; i++) {
        if (!isalnum((unsigned char)text[i])) {
            return false;
        }
        copy[i] = text[i];
    }
    *value = strtoul(copy, NULL, 36);
    return true;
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
    if (name[digits] != ' ' || checksum[-1] != ' '
        || !parse_base36(checksum, CHECKSUM_LENGTH, &copy->checksum) || strcasecmp(checksum + CHECKSUM_LENGTH, ".sav") != 0) {
        return false;
    }
    copy->number = strtoul(name, NULL, 10);
    snprintf(copy->name, sizeof(copy->name), "%s", name);
    return true;
}

static void set_marker (marker_t *marker, uint32_t target, uint32_t other, uint32_t tag) {
    char texts[3][CHECKSUM_LENGTH + 1];
    get_base36(target, CHECKSUM_LENGTH, texts[0]);
    get_base36(other, CHECKSUM_LENGTH, texts[1]);
    get_base36(tag, TAG_LENGTH, texts[2]);
    *marker = (marker_t) { .target = target, .other = other, .tag = tag };
    snprintf(marker->name, sizeof(marker->name), "put %s on %s %s.tmp", texts[0], texts[1], texts[2]);
}

static bool parse_marker (const char *name, marker_t *marker) {
    uint32_t target, other, tag;
    if (strlen(name) != strlen("put K3F9ZQ on 4GZCLO 1A2B3.tmp") || !parse_base36(name + 4, CHECKSUM_LENGTH, &target)
        || !parse_base36(name + 14, CHECKSUM_LENGTH, &other) || !parse_base36(name + 21, TAG_LENGTH, &tag)) {
        return false;
    }
    set_marker(marker, target, other, tag);
    return strcasecmp(marker->name, name) == 0;
}

/** On FAT32, losing power while a file is deleted can leave its short name, such as "001202~1.SAV". */
static bool is_short_name (const char *name) {
    return strlen(name) <= 12 && strchr(name, '~') && (strspn(name, "0123456789") >= 3
        || strncasecmp(name, "NOTFIN", 6) == 0 || strncasecmp(name, "PUT", 3) == 0);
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

/** Those of this save are at the end, and go before others. */
static void add_marker (folder_t *folder, const marker_t *marker) {
    marker_t *markers = folder->markers;
    bool own = marker->tag == folder->tag;
    if (folder->marker_count == MARKERS_MAX) {
        if (!own) {
            return;
        }
        memmove(&markers[0], &markers[1], --folder->marker_count * sizeof(marker_t));
    }
    if (!own) {
        memmove(&markers[1], &markers[0], folder->marker_count * sizeof(marker_t));
    }
    markers[own ? folder->marker_count : 0] = *marker;
    folder->marker_count++;
}

static void add_entry (void *arg, const char *name, int64_t size, bool is_directory) {
    folder_t *folder = arg;
    save_copy_t copy;
    marker_t marker;
    if (is_directory) {
        return;
    }
    bool is_copy = parse_name(name, &copy);
    if (is_copy && is_save_size(size)) {
        copy.size = size;
        add_copy(&folder->history, &copy);
    } else if (parse_marker(name, &marker)) {
        add_marker(folder, &marker);
    } else if (is_copy || strcasecmp(name, UNFINISHED_NAME) == 0 || is_short_name(name)) {
        // A file gets its size when it is closed, so one that was being written has none.
        snprintf(folder->leftover, sizeof(folder->leftover), "%s", name);
    }
}

static bool read_folder (folder_t *folder) {
    folder->history.count = 0;
    folder->marker_count = 0;
    folder->leftover[0] = '\0';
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

static void set_folder (folder_t *folder, const game_save_t *save) {
    get_folder(save, folder->path);
    uint64_t hash = FNV1A_64_OFFSET_BASIS;
    for (const char *c = strip_fs_prefix((char *)save->path); *c; c++) {
        uint8_t letter = tolower((unsigned char)*c);
        hash = fnv1a64_buf_update(hash, &letter, 1);
    }
    folder->tag = hash % TAG_RANGE;
}

/** Free the result. NULL if the folder can't be read, or nothing may be changed in it. */
static folder_t *open_folder (const game_save_t *save) {
    folder_t *folder = malloc(sizeof(folder_t));
    if (folder) {
        set_folder(folder, save);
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

/** Tell if a put-back that was stopped may need the copy. */
static bool is_marked (const folder_t *folder, const save_copy_t *copy) {
    for (int i = 0; i < folder->marker_count; i++) {
        if (folder->markers[i].target == copy->checksum || folder->markers[i].other == copy->checksum) {
            return true;
        }
    }
    return false;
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
    get_base36(copy->checksum, CHECKSUM_LENGTH, checksum);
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
    int count = 1;
    for (int i = 0; i < history->count; i++) {
        count += !is_marked(folder, &history->copies[i]);
    }
    for (int i = history->count - 1; i >= 0; i--) {
        const save_copy_t *copy = &history->copies[i];
        if (i != known && is_marked(folder, copy)) {
            continue;
        }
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

static bool has_right_size (const game_save_t *save, size_t size) {
    return is_save_size(size) && (save->size == 0 || size == save->size);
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
    if (!has_right_size(save, *size)) {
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

/** Returns false if one may still be there. */
static bool delete_marker (folder_t *folder, int index) {
    char path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, folder->markers[index].name, path);
    file_delete(path);
    if (!file_is_missing(path)) {
        return false;
    }
    folder->markers[index] = folder->markers[--folder->marker_count];
    return true;
}

/** Delete the markers of this save. */
static bool delete_markers (folder_t *folder) {
    bool ok = true;
    for (int i = folder->marker_count - 1; i >= 0; i--) {
        if (folder->markers[i].tag == folder->tag) {
            ok = delete_marker(folder, i) && ok;
        }
    }
    return ok;
}

static bool create_marker (folder_t *folder, const save_copy_t *target, const save_copy_t *other) {
    if (!delete_markers(folder)) {
        return false;
    }
    if (folder->marker_count == MARKERS_MAX) {
        folder->marker_count--;     // One of another save. Its file stays.
    }
    marker_t *marker = &folder->markers[folder->marker_count++];
    set_marker(marker, target->checksum, other->checksum, folder->tag);
    char path[COPY_PATH_LENGTH];
    get_copy_path(folder->path, marker->name, path);
    return file_create(path) && file_get_state(path, NULL) == FILE_FOUND;
}

typedef enum {
    MIX_NO,
    MIX_YES,
    MIX_LOST,       // one of the two copies is not there any more, so nobody can tell
    MIX_UNKNOWN,    // an error while reading
} mix_t;

/** Tell if a save is made of sectors of the two copies. `target` gets the one that was put back, and `hash` its contents. */
static mix_t check_mix (const game_save_t *save, const folder_t *folder, const marker_t *marker, size_t size, bool blank,
        save_copy_t *target, uint64_t *hash) {
    int indices[] = { find_copy(folder, marker->target, size), find_copy(folder, marker->other, size) };
    char paths[2][COPY_PATH_LENGTH];
    for (int i = 0; i < 2; i++) {
        contents_t contents;
        const save_copy_t *copy = indices[i] >= 0 ? &folder->history.copies[indices[i]] : NULL;
        // Reading can fail once and work the next time.
        if (!copy || (!read_copy_contents(folder, copy, &contents) && !read_copy_contents(folder, copy, &contents))) {
            return MIX_LOST;
        }
        if (i == 0) {
            *target = *copy;
            *hash = contents.hash;
        }
        get_copy_path(folder->path, copy->name, paths[i]);
    }

    uint8_t *chunks = malloc(3 * CHUNK_SIZE);
    FILE *files[] = { open_unbuffered(save->path, "rb"), open_unbuffered(paths[0], "rb"), open_unbuffered(paths[1], "rb") };
    mix_t mix = chunks && files[0] && files[1] && files[2] ? MIX_YES : MIX_UNKNOWN;
    for (size_t done = 0; mix == MIX_YES && done < size; done += CHUNK_SIZE) {
        size_t length = size - done < CHUNK_SIZE ? size - done : CHUNK_SIZE;
        for (int i = 0; i < 3; i++) {
            if (fread(chunks + i * CHUNK_SIZE, 1, length, files[i]) != length) {
                mix = MIX_UNKNOWN;
            }
        }
        for (size_t at = 0; mix == MIX_YES && at < length; at += FS_SECTOR_SIZE) {
            if (memcmp(chunks + at, chunks + CHUNK_SIZE + at, FS_SECTOR_SIZE) != 0
                && memcmp(chunks + at, chunks + 2 * CHUNK_SIZE + at, FS_SECTOR_SIZE) != 0) {
                mix = MIX_NO;
            }
        }
        play_music();
    }
    for (int i = 0; i < 3; i++) {
        if (files[i]) {
            fclose(files[i]);
        }
    }
    free(chunks);
    // Nothing is lost when a blank save is replaced.
    return mix == MIX_NO && blank && marker->tag == folder->tag ? MIX_YES : mix;
}

/** Tell if a put-back was stopped and not finished yet. `contents` is NULL if the save can't be read. Changes nothing. */
static bool is_unfinished (const game_save_t *save, size_t size, const contents_t *contents) {
    folder_t *folder = malloc(sizeof(folder_t));
    if (!folder) {
        return false;
    }
    set_folder(folder, save);
    read_folder(folder);
    bool found = false;
    bool whole = contents && find_copy(folder, contents->hash % CHECKSUM_RANGE, size) >= 0;
    for (int i = 0; i < folder->marker_count && !whole && !found; i++) {
        save_copy_t target;
        uint64_t hash;
        found = contents ? check_mix(save, folder, &folder->markers[i], size, contents->blank, &target, &hash) == MIX_YES
            : folder->markers[i].tag == folder->tag;
    }
    free(folder);
    return found;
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
    // If writing failed, it can be the right contents all the same.
    return read_contents(save->path, copy->size, NULL, &contents) && contents.hash == hash;
}

/** `kept` is the copy of the present save. */
static save_history_err_t put_over (const game_save_t *save, folder_t *folder, const save_copy_t *copy, uint64_t hash,
        const save_copy_t *kept, uint64_t kept_hash) {
    // Nothing in the folder of the save changes, so losing power can't damage that.
    if (!create_marker(folder, copy, kept)) {
        return SAVE_HISTORY_ERR_WRITE;
    }
    if (overwrite(save, folder, copy, hash)) {
        return SAVE_HISTORY_OK;
    }
    if (overwrite(save, folder, kept, kept_hash)) {
        delete_markers(folder);
        return SAVE_HISTORY_ERR_WRITE;
    }
    return SAVE_HISTORY_ERR_UNSURE;
}

typedef enum {
    RESOLVED,       // the save is a whole one
    RESOLVE_UNSURE, // it may be damaged, or somebody played on without this menu
    RESOLVE_FAILED, // it is a mix
} resolve_t;

/** Finish what a power cut stopped. The save has a size that is right and can be read. */
static resolve_t resolve (const game_save_t *save, folder_t *folder, size_t size, save_present_t *present, contents_t *contents) {
    resolve_t result = RESOLVED;
    bool whole = find_copy(folder, contents->hash % CHECKSUM_RANGE, size) >= 0;
    for (int i = folder->marker_count - 1; i >= 0; i--) {
        // The game can have moved, so look at the markers of other paths too, but only delete one that fits.
        bool own = folder->markers[i].tag == folder->tag;
        save_copy_t target;
        uint64_t hash;
        mix_t mix = whole ? MIX_NO : check_mix(save, folder, &folder->markers[i], size, contents->blank, &target, &hash);
        if (mix == MIX_YES) {
            if (!overwrite(save, folder, &target, hash)) {
                return RESOLVE_FAILED;
            }
            *contents = (contents_t) { .hash = hash };
            *present = SAVE_PRESENT_GOOD;
            whole = own = true;
            result = RESOLVED;
        } else if (own && mix == MIX_UNKNOWN) {
            return RESOLVE_FAILED;
        } else if (own && !whole) {
            result = RESOLVE_UNSURE;
        }
        if (own) {
            // If this fails it does no harm, because the contents decide.
            delete_marker(folder, i);
        }
    }
    return result;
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
            if (!file_create(aside) || !file_delete(aside)) {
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
        save_copy_t kept;
        if (!keep_contents(save, folder, size, contents, now, &copy, true, &kept)) {
            return SAVE_HISTORY_ERR_KEEP;
        }
        err = size == copy.size ? put_over(save, folder, &copy, copy_contents.hash, &kept, contents->hash)
            : put_new(save, folder, &copy, copy_contents.hash, present);
    }
    if (err == SAVE_HISTORY_OK) {
        if (!delete_markers(folder)) {
            return SAVE_HISTORY_ERR_UNSURE;
        }
        renew_copy(folder, &copy);
    }
    return err;
}

save_keep_t save_history_keep (const game_save_t *save, time_t now) {
    if (!save->path[0]) {
        return SAVE_KEEP_OK;
    }
    size_t size;
    contents_t contents = {0};
    save_present_t present = read_present(save, &size, &contents);
    if (present == SAVE_PRESENT_UNKNOWN || present == SAVE_PRESENT_UNUSABLE) {
        // A put-back never changes the size.
        bool unreadable = present == SAVE_PRESENT_UNKNOWN || has_right_size(save, size);
        return unreadable && is_unfinished(save, 0, NULL) ? SAVE_KEEP_UNFINISHED : SAVE_KEEP_FAILED;
    }
    folder_t *folder = open_folder(save);
    if (!folder) {
        if (present != SAVE_PRESENT_NONE && is_unfinished(save, size, &contents)) {
            return SAVE_KEEP_UNFINISHED;
        }
        return present == SAVE_PRESENT_GOOD ? SAVE_KEEP_FAILED : SAVE_KEEP_OK;
    }
    resolve_t resolved = RESOLVED;
    if (present == SAVE_PRESENT_NONE) {
        delete_markers(folder);
    } else {
        resolved = resolve(save, folder, size, &present, &contents);
    }
    bool ok = true;
    if (present == SAVE_PRESENT_GOOD && resolved != RESOLVE_FAILED) {
        save_copy_t copy;
        int known = find_copy(folder, contents.hash % CHECKSUM_RANGE, size);
        ok = keep_contents(save, folder, size, &contents, now, NULL, false, &copy);
        if (known > 0) {
            renew_copy(folder, &copy);
        }
    }
    free(folder);
    return resolved != RESOLVED ? SAVE_KEEP_UNFINISHED : ok ? SAVE_KEEP_OK : SAVE_KEEP_FAILED;
}

bool save_history_keep_unused (const game_save_t *save, time_t now) {
    size_t size;
    contents_t contents = {0};
    if (read_present(save, &size, &contents) != SAVE_PRESENT_BLANK) {
        return false;
    }
    folder_t *folder = open_folder(save);
    save_copy_t copy;
    // With a marker it can be a part of a save that was put back.
    bool ok = folder && folder->marker_count == 0;
    // It isn't worth the place of a real one.
    if (ok && folder->history.count < SAVE_HISTORY_COPIES) {
        ok = keep_contents(save, folder, size, &contents, now, NULL, true, &copy);
    }
    free(folder);
    return ok;
}

void save_history_remove_unused (const game_save_t *save) {
    size_t size;
    contents_t contents = {0};
    if (read_present(save, &size, &contents) != SAVE_PRESENT_BLANK) {
        return;
    }
    folder_t *folder = open_folder(save);
    if (folder && folder->marker_count == 0) {
        file_delete(save->path);
    }
    free(folder);
}

bool save_history_list (const game_save_t *save, save_history_t *history) {
    history->count = 0;
    folder_t *folder = save->path[0] ? malloc(sizeof(folder_t)) : NULL;
    if (!folder) {
        return false;
    }
    set_folder(folder, save);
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
    if ((present == SAVE_PRESENT_GOOD || present == SAVE_PRESENT_BLANK) && is_unfinished(save, size, &contents)) {
        return SAVE_PRESENT_MIX;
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
    if ((present == SAVE_PRESENT_GOOD || present == SAVE_PRESENT_BLANK)
        && resolve(save, folder, size, &present, &contents) == RESOLVE_FAILED) {
        present = SAVE_PRESENT_UNUSABLE;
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
