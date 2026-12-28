/**
 * @file library_index.c
 * @brief What is known about every game on the card, from one file
 * @ingroup menu
 *
 * The file has a header, the games sorted by key, the facts in the same order, and the texts. All numbers are big endian.
 * A newer tool can write more after the facts of each game. This menu skips it.
 *
 * library_maker.c adds games. They come after those of the file, and nothing moves in memory, so the number of a game and
 * pointers to it stay valid while the menu runs.
 */

#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "game_name.h"
#include "library_check.h"
#include "library_index.h"
#include "path.h"
#include "utils/hash.h"
#include "utils/memory.h"
#include "utils/safe_file.h"

#define KEEP_FREE       (512 * 1024)
// What the menu makes with 4 MB has to load there again, and with the largest list that loads, large folders and manuals
// have to open. So new games and a list from the card share one limit, about 1,000 games. A build with FEATURE_PERF_TRACE has
// 34 KB less for all of this, see memory_test.sh.
#define LIST_MAX_4MB    (200 * 1024)
#define GAME_MAX_4MB    (4 * 1024)      /**< More than one game needs */
#define KEEP_FREE_4MB   (192 * 1024)    /**< For covers, the game page and a manual, in pieces */
#define PIECE_4MB       (48 * 1024)     /**< The largest of them. A cover is 30 KB. */
#define LOADED_FREE_4MB (160 * 1024)    /**< Less than for new games, so a list that was made with 4 MB always fits */
#define TAKEN_LATER     (1395 * 1024)   /**< By the screen, the fonts and all the rest, with 4 MB. Measured after the start. */
#define OLD_FACTS_SIZE  (16)            /**< Without what library_facts_t says about the file */
#define MAX_FACTS_SIZE  (64)
#define CHUNK_SIZE      (32 * 1024)
#define MAX_ERRORS      (8)             /**< When the menu starts. After that, the rest is read while it runs. */

#define BLOCK_GAMES     (64)
#define BLOCKS          (LIBRARY_GAMES_MAX / BLOCK_GAMES)
#define TEXT_BLOCK      (16 * 1024)     /**< Memory for the texts of new games */
#define TEXT_BLOCKS     (LIBRARY_TEXTS_MAX / TEXT_BLOCK)
#define SLOTS_MIN       (1024)
#define PREPARE_TEXTS   (64)            /**< In one call of library_index_prepare_adding() */

typedef library_header_t header_t;

_Static_assert(sizeof(library_game_t) == 64 && sizeof(library_facts_t) == 28, "Same size as in the file");

static library_game_t *games[BLOCKS];   // The first ones are one allocation, with what is in the file
static library_facts_t *facts[BLOCKS];
static int file_blocks = 0;
static int game_count = 0;              // What the menu sees
static int all_count = 0;               // Also the new ones that library_index_publish() has not shown yet

static char *texts = NULL;              // Of the file
static uint32_t file_text_size = 0;
static char *new_texts[TEXT_BLOCKS];    // Their offsets go on after those of the file
static uint32_t new_text_size = 0;

/** Another game with the same title and version. Looked up when a list shows the game. */
enum { TWIN_KNOWN = 1, TWIN_ELSEWHERE = 2, TWIN_IN_FOLDER = 4 };
// One for each game
static int capacity = 0;
static uint16_t *by_key = NULL;         // The games, sorted by key
static uint8_t *twins = NULL;
static uint16_t *same_title = NULL;     // The next game with the same title. The last one leads to the first.

static bool does_not_fit = false;       // The file is there, but there is no memory for it
static int revision = 0;

uint32_t library_index_add_checksum (uint32_t checksum, const uint32_t *words, size_t count) {
    for (size_t i = 0; i < count; i++) {
        checksum = (checksum ^ words[i]) * FNV1A_32_PRIME;
    }
    return checksum;
}

static bool facts_are_valid (const library_facts_t *entry, const header_t *header) {
    return entry->genres < header->text_size && entry->publisher < header->text_size && entry->series < header->text_size
        && entry->month <= 12 && entry->day <= 31;
}

static bool game_is_valid (const library_game_t *game, const header_t *header) {
    bool valid = game->path < header->text_size && game->title < header->text_size && game->hook < header->text_size
        && game->genres < header->text_size && game->developer < header->text_size && game->best < header->count;
    for (int i = 0; i < LIBRARY_SIMILAR; i++) {
        valid = valid && (game->similar[i] < header->count || game->similar[i] == LIBRARY_NO_GAME);
    }
    return valid;
}

/** The file while it is read. An error only repeats the last part. */
static struct {
    char path[64];
    FILE *file;
    header_t header;
    uint8_t *parts[3];          // Games, facts and texts. NULL until the header is there.
    uint32_t sizes[3];
    uint32_t checksum;
    size_t position;            // In the file
    bool active;
    bool at_start;              // Of the menu, when most of the memory is still free
} loading;

static void stop_loading (void) {
    if (loading.file) {
        fclose(loading.file);
    }
    for (int i = 0; i < 3; i++) {
        free(loading.parts[i]);
        loading.parts[i] = NULL;
    }
    loading.file = NULL;
    loading.active = false;
}

/** A larger list, from a console with an Expansion Pak, could leave so little that the menu can't start. */
static bool has_room_for_file (void) {
    if (is_memory_expanded()) {
        return true;
    }
    return library_index_fits(loading.header.count, loading.header.text_size)
        && memory_left() >= LOADED_FREE_4MB + (loading.at_start ? TAKEN_LATER : 0);
}

/** Returns false after a read error. A file that is missing or too short ends the loading. */
static bool read_part (void *data, size_t size) {
    errno = 0;
    if (!loading.file) {
        loading.file = fopen(loading.path, "rb");
        if (loading.file) {
            setbuf(loading.file, NULL);
        }
    }
    if (loading.file && fseek(loading.file, loading.position, SEEK_SET) == 0 && fread(data, 1, size, loading.file) == size) {
        loading.position += size;
        return true;
    }
    bool is_error = loading.file ? !feof(loading.file) : errno != ENOENT;
    if (!is_error) {
        // Power failed while a new list took the place of the old one. Nobody may take a file that can't be found now for a missing one.
        if (!loading.file && safe_file_check(loading.path, NULL, NULL) != FILE_MISSING) {
            return false;
        }
        stop_loading();
        return true;
    }
    if (loading.file) {
        // FatFs refuses all reads after an error, until the file is opened again.
        fclose(loading.file);
        loading.file = NULL;
    }
    return false;
}

static bool header_is_valid (const header_t *header) {
    bool facts_fit = header->facts_size == 0 || (header->facts_size >= OLD_FACTS_SIZE
        && header->facts_size <= MAX_FACTS_SIZE && header->facts_size % sizeof(uint32_t) == 0);
    return header->magic == LIBRARY_MAGIC && facts_fit && header->count > 0 && header->count <= LIBRARY_GAMES_MAX
        && header->text_size > 0 && header->text_size <= LIBRARY_TEXTS_MAX && header->text_size % sizeof(uint32_t) == 0;
}

static bool has_code (const char *title, const library_game_t *game) {
    char code[sizeof(game->game_code) + 1] = {0};
    memcpy(code, game->game_code, sizeof(game->game_code));
    return code[0] && strstr(title, code);
}

/** A disk like "NUD-EFZE-USA" has only its code for a name. Another copy may have a real one. */
static void name_disks (void) {
    for (int i = 0; i < game_count; i++) {
        const library_game_t *disk = library_index_get(i);
        if (!disk->is_disk || !has_code(library_index_text(disk->title), disk)) {
            continue;
        }
        for (int k = 0; k < game_count; k++) {
            const library_game_t *other = library_index_get(k);
            if (other->is_disk && memcmp(other->game_code, disk->game_code, sizeof(disk->game_code)) == 0
                && !has_code(library_index_text(other->title), disk)) {
                library_index_change(i)->title = other->title;
                break;
            }
        }
    }
}

/** Returns whether there was memory for it. */
static bool link_titles (void) {
    // Hash table: the first game of each bucket, then the next one with another title.
    uint16_t *first = malloc(game_count * sizeof(*first));
    uint16_t *next = malloc(game_count * sizeof(*next));
    bool ok = first && next;
    if (ok) {
        memset(first, 0xFF, game_count * sizeof(*first));
        for (int i = 0; i < game_count; i++) {
            uint32_t title = library_index_get(i)->title;
            uint16_t *link = &first[title % game_count];
            while (*link != LIBRARY_NO_GAME && library_index_get(*link)->title != title) {
                link = &next[*link];
            }
            same_title[i] = i;
            if (*link == LIBRARY_NO_GAME) {
                *link = i;
                next[i] = LIBRARY_NO_GAME;
            } else {
                same_title[i] = same_title[*link];
                same_title[*link] = i;
            }
        }
    }
    free(first);
    free(next);
    return ok;
}

/** Make room for more games in the lists with one entry per game. */
static bool grow (int count) {
    count = (count + BLOCK_GAMES - 1) / BLOCK_GAMES * BLOCK_GAMES;
    if (count <= capacity) {
        return true;
    }
    uint16_t *new_by_key = realloc(by_key, count * sizeof(*by_key));
    by_key = new_by_key ? new_by_key : by_key;
    uint16_t *new_same_title = realloc(same_title, count * sizeof(*same_title));
    same_title = new_same_title ? new_same_title : same_title;
    uint8_t *new_twins = realloc(twins, count);
    twins = new_twins ? new_twins : twins;
    if (!new_by_key || !new_same_title || !new_twins) {
        return false;
    }
    memset(&twins[capacity], 0, count - capacity);
    capacity = count;
    return true;
}

/** With room to fill the last block of games. */
static size_t rounded_count (const header_t *header) {
    return (header->count + BLOCK_GAMES - 1) / BLOCK_GAMES * BLOCK_GAMES;
}

static size_t facts_memory (const header_t *header) {
    size_t size = header->facts_size > sizeof(library_facts_t) ? header->facts_size : sizeof(library_facts_t);
    return rounded_count(header) * size;
}

/** The facts in the file can have another size. They were read to the end of the memory. */
static void unpack_facts (uint8_t *memory, const header_t *header) {
    size_t used = header->facts_size < sizeof(library_facts_t) ? header->facts_size : sizeof(library_facts_t);
    const uint8_t *in = memory + facts_memory(header) - loading.sizes[1];
    for (int i = 0; i < header->count; i++) {
        library_facts_t entry = { .flags = LIBRARY_NO_FACTS };
        memcpy(&entry, &in[i * header->facts_size], used);
        entry.flags |= used < sizeof(entry) ? LIBRARY_KEEP_SUGGEST : 0;
        memcpy(memory + (i * sizeof(entry)), &entry, sizeof(entry));
    }
}

/** Use the games if all of them are good. */
static void finish_loading (void) {
    const header_t *header = &loading.header;
    bool valid = loading.checksum == header->checksum && loading.parts[2][header->text_size - 1] == '\0';
    if (valid && !grow(header->count)) {
        does_not_fit = true;
        valid = false;
    }
    library_game_t *loaded = (library_game_t *)loading.parts[0];
    for (uint32_t i = 0; valid && i < header->count; i++) {
        valid = game_is_valid(&loaded[i], header) && (i == 0 || loaded[i].key > loaded[i - 1].key);
    }
    library_facts_t *loaded_facts = (library_facts_t *)loading.parts[1];
    if (valid) {
        unpack_facts(loading.parts[1], header);
    }
    for (uint32_t i = 0; valid && i < header->count; i++) {
        valid = facts_are_valid(&loaded_facts[i], header);
    }
    if (valid) {
        file_blocks = rounded_count(header) / BLOCK_GAMES;
        for (int i = 0; i < file_blocks; i++) {
            games[i] = &loaded[i * BLOCK_GAMES];
            facts[i] = &loaded_facts[i * BLOCK_GAMES];
        }
        for (int i = 0; i < header->count; i++) {
            by_key[i] = i;
        }
        texts = (char *)loading.parts[2];
        file_text_size = header->text_size;
        game_count = all_count = header->count;
        memset(loading.parts, 0, sizeof(loading.parts));
        name_disks();
        if (!link_titles()) {
            for (int i = 0; i < game_count; i++) {
                same_title[i] = i;
            }
        }
    }
    stop_loading();
}

bool library_index_continue (void) {
    if (!loading.active) {
        return true;
    }
    header_t *header = &loading.header;
    if (!loading.parts[0]) {
        if (!read_part(header, sizeof(*header))) {
            return false;
        }
        if (loading.active) {
            if (header_is_valid(header)) {
                loading.sizes[0] = header->count * sizeof(library_game_t);
                loading.sizes[1] = header->count * header->facts_size;
                loading.sizes[2] = header->text_size;
                loading.parts[0] = malloc(rounded_count(header) * sizeof(library_game_t));
                loading.parts[1] = malloc(facts_memory(header));
                loading.parts[2] = malloc(header->text_size);
                does_not_fit = !loading.parts[0] || !loading.parts[1] || !loading.parts[2] || !has_room_for_file();
            }
            if (!loading.parts[0] || does_not_fit) {
                stop_loading();
            }
            loading.checksum = FNV1A_32_OFFSET_BASIS;
        }
        return true;
    }
    size_t done = loading.position - sizeof(*header);
    int part = 0;
    while (done >= loading.sizes[part]) {
        done -= loading.sizes[part++];
    }
    size_t left = loading.sizes[part] - done;
    size_t size = left < CHUNK_SIZE ? left : CHUNK_SIZE;
    uint8_t *data = loading.parts[part] + done + (part == 1 ? facts_memory(header) - loading.sizes[1] : 0);
    if (!read_part(data, size)) {
        return false;
    }
    if (loading.active) {
        loading.checksum = library_index_add_checksum(loading.checksum, (const uint32_t *)data, size / sizeof(uint32_t));
        if (part == 2 && size == left) {
            finish_loading();
        }
    }
    return true;
}

static void forget (void) {
    for (int i = 0; i < BLOCKS; i++) {
        if (i == 0 || i >= file_blocks) {
            free(games[i]);
            free(facts[i]);
        }
        games[i] = NULL;
        facts[i] = NULL;
    }
    for (int i = 0; i < TEXT_BLOCKS; i++) {
        free(new_texts[i]);
        new_texts[i] = NULL;
    }
    free(texts);
    free(by_key);
    free(twins);
    free(same_title);
    texts = NULL;
    by_key = NULL;
    twins = NULL;
    same_title = NULL;
    file_blocks = game_count = all_count = capacity = 0;
    file_text_size = new_text_size = 0;
    does_not_fit = false;
    library_index_end_adding();
}

void library_index_load (const char *storage_prefix) {
    stop_loading();
    forget();
    snprintf(loading.path, sizeof(loading.path), "%s%s", storage_prefix, LIBRARY_FILE);
    loading.position = 0;
    loading.active = true;
    loading.at_start = true;
    int errors = 0;
    while (loading.active && errors < MAX_ERRORS) {
        errors += library_index_continue() ? 0 : 1;
    }
    loading.at_start = false;
}

bool library_index_is_loading (void) {
    return loading.active;
}

bool library_index_does_not_fit (void) {
    return does_not_fit;
}

bool library_index_is_too_large (void) {
    return does_not_fit && !library_index_fits(loading.header.count, loading.header.text_size);
}

bool library_index_has_file (void) {
    return file_text_size > 0;
}

bool library_index_is_full (void) {
    return all_count >= LIBRARY_GAMES_MAX || !library_index_fits(all_count, file_text_size + new_text_size + GAME_MAX_4MB);
}

int library_index_max_count (void) {
    return is_memory_expanded() ? LIBRARY_GAMES_MAX : LIST_MAX_4MB / (sizeof(library_game_t) + sizeof(library_facts_t));
}

bool library_index_fits (uint32_t count, uint32_t text_size) {
    // In the memory and in the next file, a list from an older tool also has all the facts.
    return is_memory_expanded() || count * (sizeof(library_game_t) + sizeof(library_facts_t)) + text_size <= LIST_MAX_4MB;
}

bool library_index_has_room (size_t bytes) {
    if (is_memory_expanded()) {
        return memory_is_free(bytes + KEEP_FREE);
    }
    return memory_left() >= bytes + KEEP_FREE_4MB && memory_is_free(bytes + PIECE_4MB);
}

int library_index_count (void) {
    return game_count;
}

const library_game_t *library_index_get (int game) {
    return library_index_change(game);
}

const library_facts_t *library_index_get_facts (int game) {
    const library_facts_t *found = library_index_change_facts(game);
    return found->flags & LIBRARY_NO_FACTS ? NULL : found;
}

const char *library_index_text (uint32_t offset) {
    if (offset < file_text_size) {
        return &texts[offset];
    }
    offset -= file_text_size;
    return offset < new_text_size ? &new_texts[offset / TEXT_BLOCK][offset % TEXT_BLOCK] : "";
}

void library_index_get_path (int game, const char *storage_prefix, char *path, size_t size) {
    // Random games need the paths of the whole library in one frame, so no snprintf.
    strlcpy(path, storage_prefix, size);
    strlcat(path, library_index_text(library_index_get(game)->path), size);
}

/** Where a key is in by_key, or would be. */
static int find_place (uint64_t key) {
    int first = 0;
    int end = all_count;
    while (first < end) {
        int middle = (first + end) / 2;
        if (library_index_get(by_key[middle])->key < key) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    return first;
}

int library_index_find_new (const char *path) {
    uint64_t key = path_make_key(path);
    int place = find_place(key);
    return place < all_count && library_index_get(by_key[place])->key == key ? by_key[place] : -1;
}

int library_index_find (const char *path, uint64_t check_code) {
    int found = library_index_find_new(path);
    if (found >= 0 && found < game_count) {
        return found;
    }
    for (int i = 0; check_code != 0 && i < game_count; i++) {
        if (library_index_get(i)->check_code == check_code) {
            return i;
        }
    }
    return -1;
}

/** The first three letters are the same in all regions. */
static bool has_one_of (const library_game_t *game, const char *codes) {
    while (strcspn(codes, ", \t") == sizeof(game->game_code)) {
        if (strncasecmp(game->game_code, codes, 3) == 0) {
            return true;
        }
        codes += sizeof(game->game_code);
        if (*codes++ != ',') {
            break;
        }
    }
    return false;
}

int library_index_find_code (const char *codes) {
    int found = -1;
    int found_score = -1;
    for (int i = 0; i < game_count; i++) {
        const library_game_t *game = library_index_get(i);
        if (game->is_disk || !has_one_of(game, codes) || library_check_is_missing(i)) {
            continue;
        }
        // A hack has the code of the original, but no line about it.
        int score = (game->hook != 0 ? 2 : 0) + (game->best == i ? 1 : 0);
        if (score > found_score) {
            found = i;
            found_score = score;
        }
    }
    return found;
}

/** The paths of the library have no storage prefix. */
static const char *skip_prefix (const char *folder) {
    const char *prefix = strstr(folder, ":/");
    folder = prefix ? prefix + 2 : folder;
    return folder + (folder[0] == '/');
}

static uint32_t hash_name (const char *name, size_t length) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; i++) {
        hash = (hash ^ (uint8_t)tolower((unsigned char)name[i])) * 16777619u;
    }
    return hash;
}

static int compare_hashes (const void *a, const void *b) {
    uint32_t left = *(const uint32_t *)a, right = *(const uint32_t *)b;
    return (left > right) - (left < right);
}

library_folders_t library_index_find_folders (const char *folder) {
    library_folders_t folders = { .names = malloc(game_count * sizeof(uint32_t)) };
    folder = skip_prefix(folder);
    size_t length = strlen(folder);
    while (length > 0 && folder[length - 1] == '/') {
        length--;
    }
    for (int i = 0; folders.names && i < game_count; i++) {
        const char *path = library_index_text(library_index_get(i)->path);
        if (length > 0) {
            if (strncasecmp(path, folder, length) != 0 || path[length] != '/') {
                continue;
            }
            path += length + 1;
        }
        const char *end = strchr(path, '/');
        uint32_t hash = end ? hash_name(path, end - path) : 0;
        if (end && (folders.count == 0 || folders.names[folders.count - 1] != hash)) {
            folders.names[folders.count++] = hash;
        }
    }
    if (folders.count > 1) {
        qsort(folders.names, folders.count, sizeof(uint32_t), compare_hashes);
    }
    return folders;
}

bool library_folders_have (const library_folders_t *folders, const char *name) {
    uint32_t hash = hash_name(name, strlen(name));
    return folders->count > 0 && bsearch(&hash, folders->names, folders->count, sizeof(uint32_t), compare_hashes);
}

int library_index_find_in_folder (const char *folder, uint16_t *found, int count) {
    folder = skip_prefix(folder);
    size_t length = strlen(folder);
    int used = 0;
    for (int i = 0; i < game_count; i++) {
        const char *path = library_index_text(library_index_get(i)->path);
        if (strncasecmp(path, folder, length) != 0 || path[length] != '/') {
            continue;
        }
        int place = 0;
        while (place < used && library_index_get(found[place])->title != library_index_get(i)->title) {
            place++;
        }
        if (place == used && used < count) {
            memmove(&found[1], found, used * sizeof(*found));
            used++;
            place = 0;
        } else {
            place = place < used ? place : 0;
            if (library_index_get(found[place])->suggest >= library_index_get(i)->suggest) {
                continue;
            }
        }
        while (place + 1 < used && library_index_get(found[place + 1])->suggest < library_index_get(i)->suggest) {
            found[place] = found[place + 1];
            place++;
        }
        found[place] = i;
    }
    return used;
}

static int find_twins (int game) {
    const char *path = library_index_text(library_index_get(game)->path);
    const char *name = strrchr(path, '/');
    int folder_length = name ? name - path : 0;
    char version[GAME_VERSION_LENGTH];
    game_name_get_version(name ? name + 1 : path, version, sizeof(version));

    int found = TWIN_KNOWN;
    for (int i = same_title[game]; i != game; i = same_title[i]) {
        if (library_check_is_missing(i)) {
            continue;
        }
        const char *other_path = library_index_text(library_index_get(i)->path);
        const char *other_name = strrchr(other_path, '/');
        char other_version[GAME_VERSION_LENGTH];
        game_name_get_version(other_name ? other_name + 1 : other_path, other_version, sizeof(other_version));
        if (strcmp(version, other_version) == 0) {
            bool same_folder = (other_name ? other_name - other_path : 0) == folder_length && strncmp(path, other_path, folder_length) == 0;
            found |= same_folder ? TWIN_IN_FOLDER : TWIN_ELSEWHERE;
        }
    }
    return found;
}

void library_index_forget_twins (int game) {
    twins[game] = 0;
    for (int i = same_title[game]; i != game; i = same_title[i]) {
        twins[i] = 0;
    }
}

void library_index_tell_apart (int game, bool one_folder, char *note, size_t size) {
    if (game < 0) {
        return;
    }
    if (!twins[game]) {
        twins[game] = find_twins(game);
    }
    const char *path = library_index_text(library_index_get(game)->path);
    const char *name = strrchr(path, '/');
    size_t length = strlen(note);
    if ((twins[game] & TWIN_ELSEWHERE) && !one_folder && name && length < size) {
        const char *folder = name;
        while (folder > path && folder[-1] != '/') {
            folder--;
        }
        snprintf(note + length, size - length, "%s%.*s", length ? ", " : "", (int)(name - folder), folder);
        length = strlen(note);
    }
    const char *extension = strrchr(path, '.');
    if ((twins[game] & TWIN_IN_FOLDER) && extension && length < size) {
        snprintf(note + length, size - length, "%s%s", length ? ", " : "", extension);
    }
}

/* Adding games */

library_game_t *library_index_change (int game) {
    return &games[game / BLOCK_GAMES][game % BLOCK_GAMES];
}

library_facts_t *library_index_change_facts (int game) {
    return &facts[game / BLOCK_GAMES][game % BLOCK_GAMES];
}

typedef struct {
    uint32_t offset;        // For library_index_text(), 0 in an unused place
    uint16_t title_of;      // The number of a game with this title, plus 1, or 0
} library_text_t;

/** A hash table of all texts, so that equal ones have equal offsets. */
static struct {
    library_text_t *slots;
    uint32_t count;         // A power of 2
    uint32_t used;
    uint32_t next;          // Offset of the next text to add
    int next_game;          // To add its title
} table;

static library_text_t *find_slot (const char *text) {
    uint32_t hash = FNV1A_32_OFFSET_BASIS;
    for (const char *c = text; *c; c++) {
        hash = (hash ^ (uint8_t)*c) * FNV1A_32_PRIME;
    }
    uint32_t i = hash & (table.count - 1);
    while (table.slots[i].offset && strcmp(library_index_text(table.slots[i].offset), text) != 0) {
        i = (i + 1) & (table.count - 1);
    }
    return &table.slots[i];
}

static library_text_t *find_offset (uint32_t offset) {
    return find_slot(library_index_text(offset));
}

uint32_t library_index_find_text (uint32_t offset) {
    return find_offset(offset) - table.slots;
}

uint32_t library_index_text_slots (void) {
    return table.count;
}

/** Start to add the texts again, to a larger table. */
static bool make_table (uint32_t count) {
    free(table.slots);
    table.slots = calloc(count, sizeof(*table.slots));
    table.count = table.slots ? count : 0;
    table.used = table.next = 0;
    table.next_game = 0;
    return table.slots != NULL;
}

static bool is_full (void) {
    return table.used * 4 >= table.count * 3;
}

static uint32_t next_text (uint32_t offset) {
    offset += strlen(library_index_text(offset)) + 1;
    // Zeros after the last text of the file, and at the end of a block
    while (offset < file_text_size + new_text_size && !library_index_text(offset)[0]) {
        offset++;
    }
    return offset;
}

bool library_index_prepare_adding (bool *failed) {
    *failed = false;
    if (!table.slots) {
        uint32_t count = SLOTS_MIN;
        while (count < (uint32_t)all_count * 4) {
            count *= 2;
        }
        *failed = !make_table(count);
        return !*failed && all_count == 0;
    }
    uint32_t end = file_text_size + new_text_size;
    for (int i = 0; i < PREPARE_TEXTS && table.next < end; i++) {
        if (table.next) {
            if (is_full()) {
                *failed = !make_table(table.count * 2);
                return false;
            }
            library_text_t *slot = find_slot(library_index_text(table.next));
            if (!slot->offset) {
                *slot = (library_text_t) { .offset = table.next };
                table.used++;
            }
        }
        table.next = next_text(table.next);
    }
    if (table.next < end) {
        return false;
    }
    for (int i = 0; i < PREPARE_TEXTS && table.next_game < all_count; i++) {
        uint32_t title = library_index_get(table.next_game)->title;
        if (title) {
            find_offset(title)->title_of = table.next_game + 1;
        }
        table.next_game++;
    }
    return table.next_game == all_count;
}

void library_index_end_adding (void) {
    free(table.slots);
    memset(&table, 0, sizeof(table));
}

/** Twice the size, with the same texts. */
static bool grow_table (void) {
    library_text_t *old = table.slots;
    uint32_t old_count = table.count;
    table.slots = calloc(old_count * 2, sizeof(*old));
    if (!table.slots) {
        table.slots = old;
        return false;
    }
    table.count = old_count * 2;
    for (uint32_t i = 0; i < old_count; i++) {
        if (old[i].offset) {
            *find_offset(old[i].offset) = old[i];
        }
    }
    free(old);
    return true;
}

uint32_t library_index_add_text (const char *text) {
    if (!text[0]) {
        return 0;
    }
    library_text_t *slot = find_slot(text);
    if (slot->offset) {
        return slot->offset;
    }
    size_t size = strlen(text) + 1;
    if (is_full()) {
        if (!grow_table()) {
            return LIBRARY_NO_TEXT;
        }
        slot = find_slot(text);
    }
    uint32_t at = new_text_size;
    if (file_text_size + at + size + sizeof(uint32_t) > LIBRARY_TEXTS_MAX - TEXT_BLOCK) {
        return LIBRARY_NO_TEXT;
    }
    if (at % TEXT_BLOCK == 0 || at % TEXT_BLOCK + size > TEXT_BLOCK) {
        at = (at + TEXT_BLOCK - 1) / TEXT_BLOCK * TEXT_BLOCK;
        char *block = size <= TEXT_BLOCK && at / TEXT_BLOCK < TEXT_BLOCKS ? calloc(TEXT_BLOCK, 1) : NULL;
        if (!block) {
            return LIBRARY_NO_TEXT;
        }
        new_texts[at / TEXT_BLOCK] = block;
    }
    // Offset 0 is the empty text.
    at += file_text_size == 0 && at == 0;
    memcpy(&new_texts[at / TEXT_BLOCK][at % TEXT_BLOCK], text, size);
    new_text_size = at + size;
    *slot = (library_text_t) { .offset = file_text_size + at };
    table.used++;
    return slot->offset;
}

static void link_title (int game) {
    same_title[game] = game;
    twins[game] = 0;
    uint32_t title = library_index_get(game)->title;
    if (title) {
        library_text_t *slot = find_offset(title);
        if (slot->title_of) {
            int other = slot->title_of - 1;
            same_title[game] = same_title[other];
            same_title[other] = game;
            library_index_forget_twins(game);
        }
        slot->title_of = game + 1;
    }
}

void library_index_set_title (int game, uint32_t title) {
    if (library_index_get(game)->title == title) {
        return;
    }
    library_index_forget_twins(game);
    int before = game;
    while (same_title[before] != game) {
        before = same_title[before];
    }
    same_title[before] = same_title[game];
    if (library_index_get(game)->title) {
        find_offset(library_index_get(game)->title)->title_of = before == game ? 0 : before + 1;
    }
    library_index_change(game)->title = title;
    link_title(game);
}

int library_index_add (const library_game_t *game, const library_facts_t *facts_of_game) {
    if (all_count == LIBRARY_GAMES_MAX || !grow(all_count + 1)) {
        return -1;
    }
    int block = all_count / BLOCK_GAMES;
    if (!games[block]) {
        games[block] = malloc(BLOCK_GAMES * sizeof(library_game_t));
        facts[block] = malloc(BLOCK_GAMES * sizeof(library_facts_t));
        if (!games[block] || !facts[block]) {
            free(games[block]);
            free(facts[block]);
            games[block] = NULL;
            facts[block] = NULL;
            return -1;
        }
    }
    int place = find_place(game->key);
    memmove(&by_key[place + 1], &by_key[place], (all_count - place) * sizeof(*by_key));
    by_key[place] = all_count;
    *library_index_change(all_count) = *game;
    *library_index_change_facts(all_count) = *facts_of_game;
    link_title(all_count);
    return all_count++;
}

void library_index_publish (void) {
    game_count = all_count;
    revision++;
}

int library_index_get_revision (void) {
    return revision;
}

int library_index_all_count (void) {
    return all_count;
}

int library_index_get_sorted (int place) {
    return by_key[place];
}
