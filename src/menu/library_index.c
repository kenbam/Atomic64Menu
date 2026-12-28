/**
 * @file library_index.c
 * @brief What is known about every game on the card, from one file
 * @ingroup menu
 *
 * The file has a header, the games sorted by key, the facts in the same order, and the texts. All numbers are big endian.
 * A newer tool can write more after the facts of each game. This menu skips it.
 */

#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu_paths.h"
#include "game_name.h"
#include "library_check.h"
#include "library_index.h"
#include "path.h"
#include "utils/hash.h"

#define INDEX_FILE      MENU_DIR "/library.idx"
#define INDEX_MAGIC     (0x4C494231)    /**< "LIB1" */
#define MAX_GAMES       (8192)
#define MAX_FACTS_SIZE  (64)
#define MAX_TEXT_SIZE   (1024 * 1024)
#define CHUNK_SIZE      (32 * 1024)
#define MAX_ERRORS      (8)             /**< When the menu starts. After that, the rest is read while it runs. */

typedef struct {
    uint32_t magic;
    uint16_t facts_size;    /**< Of one game. 0 in the files of older tools, which have none. */
    uint16_t count;
    uint32_t text_size;
    uint32_t checksum;      /**< Of everything after the header */
} header_t;

_Static_assert(sizeof(library_game_t) == 64 && sizeof(library_facts_t) == 16, "Same size as in the file");

static library_game_t *games = NULL;    // The texts follow in the same allocation
static const uint8_t *facts = NULL;     // NULL if the file has none
static size_t facts_size = 0;
static const char *texts = NULL;
static int game_count = 0;

/** Another game with the same title and version. Looked up when a list shows the game. */
enum { TWIN_KNOWN = 1, TWIN_ELSEWHERE = 2, TWIN_IN_FOLDER = 4 };
static uint8_t *twins = NULL;           // One per game, or NULL without memory
static uint16_t *same_title = NULL;     // The next game with the same title. The last one leads to the first.

static uint32_t get_checksum (const uint32_t *words, size_t count) {
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
    for (size_t i = 0; i < count; i++) {
        checksum = (checksum ^ words[i]) * FNV1A_32_PRIME;
    }
    return checksum;
}

static size_t texts_offset (const header_t *header) {
    return header->count * (sizeof(library_game_t) + header->facts_size);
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
    library_game_t *games;      // NULL until the header is there
    size_t position;            // In the file
    bool active;
} loading;

static void stop_loading (void) {
    if (loading.file) {
        fclose(loading.file);
    }
    free(loading.games);
    loading.file = NULL;
    loading.games = NULL;
    loading.active = false;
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
    bool facts_fit = header->facts_size == 0 || (header->facts_size >= sizeof(library_facts_t)
        && header->facts_size <= MAX_FACTS_SIZE && header->facts_size % sizeof(uint32_t) == 0);
    return header->magic == INDEX_MAGIC && facts_fit && header->count > 0 && header->count <= MAX_GAMES
        && header->text_size > 0 && header->text_size <= MAX_TEXT_SIZE && header->text_size % sizeof(uint32_t) == 0;
}

static bool has_code (const char *title, const library_game_t *game) {
    char code[sizeof(game->game_code) + 1] = {0};
    memcpy(code, game->game_code, sizeof(game->game_code));
    return code[0] && strstr(title, code);
}

/** A disk like "NUD-EFZE-USA" has only its code for a name. Another copy may have a real one. */
static void name_disks (void) {
    for (int i = 0; i < game_count; i++) {
        if (!games[i].is_disk || !has_code(&texts[games[i].title], &games[i])) {
            continue;
        }
        for (int k = 0; k < game_count; k++) {
            if (games[k].is_disk && memcmp(games[k].game_code, games[i].game_code, sizeof(games[i].game_code)) == 0
                && !has_code(&texts[games[k].title], &games[i])) {
                games[i].title = games[k].title;
                break;
            }
        }
    }
}

static void link_titles (void) {
    twins = calloc(game_count, 1);
    same_title = malloc(game_count * sizeof(*same_title));
    // Hash table: the first game of each bucket, then the next one with another title.
    uint16_t *first = malloc(game_count * sizeof(*first));
    uint16_t *next = malloc(game_count * sizeof(*next));
    if (!twins || !same_title || !first || !next) {
        free(twins);
        twins = NULL;
    } else {
        memset(first, 0xFF, game_count * sizeof(*first));
        for (int i = 0; i < game_count; i++) {
            uint16_t *link = &first[games[i].title % game_count];
            while (*link != LIBRARY_NO_GAME && games[*link].title != games[i].title) {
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
}

/** Use the games if all of them are good. */
static void finish_loading (size_t size) {
    const header_t *header = &loading.header;
    bool valid = get_checksum((const uint32_t *)loading.games, size / sizeof(uint32_t)) == header->checksum
        && ((const char *)loading.games)[size - 1] == '\0';
    for (uint32_t i = 0; valid && i < header->count; i++) {
        valid = game_is_valid(&loading.games[i], header);
    }
    const uint8_t *loaded_facts = header->facts_size ? (const uint8_t *)&loading.games[header->count] : NULL;
    for (uint32_t i = 0; valid && loaded_facts && i < header->count; i++) {
        valid = facts_are_valid((const library_facts_t *)&loaded_facts[i * header->facts_size], header);
    }
    if (valid) {
        games = loading.games;
        game_count = header->count;
        facts = loaded_facts;
        facts_size = header->facts_size;
        texts = (const char *)games + texts_offset(header);
        loading.games = NULL;
        name_disks();
        link_titles();
    }
    stop_loading();
}

bool library_index_continue (void) {
    if (!loading.active) {
        return true;
    }
    if (!loading.games) {
        if (!read_part(&loading.header, sizeof(loading.header))) {
            return false;
        }
        if (loading.active) {
            loading.games = header_is_valid(&loading.header)
                ? malloc(texts_offset(&loading.header) + loading.header.text_size) : NULL;
            if (!loading.games) {
                stop_loading();
            }
        }
        return true;
    }
    size_t size = texts_offset(&loading.header) + loading.header.text_size;
    size_t done = loading.position - sizeof(loading.header);
    size_t part = size - done < CHUNK_SIZE ? size - done : CHUNK_SIZE;
    if (!read_part((uint8_t *)loading.games + done, part)) {
        return false;
    }
    if (loading.active && done + part == size) {
        finish_loading(size);
    }
    return true;
}

void library_index_load (const char *storage_prefix) {
    stop_loading();
    free(games);
    free(twins);
    free(same_title);
    games = NULL;
    facts = NULL;
    twins = NULL;
    same_title = NULL;
    game_count = 0;

    snprintf(loading.path, sizeof(loading.path), "%s%s", storage_prefix, INDEX_FILE);
    loading.position = 0;
    loading.active = true;
    int errors = 0;
    while (loading.active && errors < MAX_ERRORS) {
        errors += library_index_continue() ? 0 : 1;
    }
}

bool library_index_is_loading (void) {
    return loading.active;
}

int library_index_count (void) {
    return game_count;
}

const library_game_t *library_index_get (int game) {
    return &games[game];
}

const library_facts_t *library_index_get_facts (int game) {
    return facts ? (const library_facts_t *)&facts[game * facts_size] : NULL;
}

const char *library_index_text (uint32_t offset) {
    return &texts[offset];
}

void library_index_get_path (int game, const char *storage_prefix, char *path, size_t size) {
    // Random games need the paths of the whole library in one frame, so no snprintf.
    strlcpy(path, storage_prefix, size);
    strlcat(path, library_index_text(games[game].path), size);
}

int library_index_find (const char *path, uint64_t check_code) {
    uint64_t key = path_make_key(path);
    int first = 0;
    int end = game_count;
    while (first < end) {
        int middle = (first + end) / 2;
        if (games[middle].key < key) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    if (first < game_count && games[first].key == key) {
        return first;
    }
    for (int i = 0; check_code != 0 && i < game_count; i++) {
        if (games[i].check_code == check_code) {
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
        const library_game_t *game = &games[i];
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
        const char *path = texts + games[i].path;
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
        const char *path = texts + games[i].path;
        if (strncasecmp(path, folder, length) != 0 || path[length] != '/') {
            continue;
        }
        int place = 0;
        while (place < used && games[found[place]].title != games[i].title) {
            place++;
        }
        if (place == used && used < count) {
            memmove(&found[1], found, used * sizeof(*found));
            used++;
            place = 0;
        } else {
            place = place < used ? place : 0;
            if (games[found[place]].suggest >= games[i].suggest) {
                continue;
            }
        }
        while (place + 1 < used && games[found[place + 1]].suggest < games[i].suggest) {
            found[place] = found[place + 1];
            place++;
        }
        found[place] = i;
    }
    return used;
}

static int find_twins (int game) {
    const char *path = library_index_text(games[game].path);
    const char *name = strrchr(path, '/');
    int folder_length = name ? name - path : 0;
    char version[GAME_VERSION_LENGTH];
    game_name_get_version(name ? name + 1 : path, version, sizeof(version));

    int found = TWIN_KNOWN;
    for (int i = same_title[game]; i != game; i = same_title[i]) {
        if (library_check_is_missing(i)) {
            continue;
        }
        const char *other_path = library_index_text(games[i].path);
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
    if (twins) {
        twins[game] = 0;
        for (int i = same_title[game]; i != game; i = same_title[i]) {
            twins[i] = 0;
        }
    }
}

void library_index_tell_apart (int game, bool one_folder, char *note, size_t size) {
    if (game < 0 || !twins) {
        return;
    }
    if (!twins[game]) {
        twins[game] = find_twins(game);
    }
    const char *path = library_index_text(games[game].path);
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
