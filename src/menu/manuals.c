/**
 * @file manuals.c
 * @brief Which games have a manual
 * @ingroup menu
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "menu_paths.h"
#include "manual_file.h"
#include "manuals.h"
#include "utils/fs.h"
#include "utils/hash.h"

#define FOLDER          MENU_DIR "/manuals"
#define CODE_LENGTH     (4)
#define FILES_MAX       (4096)

typedef struct {
    char code[CODE_LENGTH];     // Zeros if the name is the one of the game's file
    uint32_t name;              // Hash of the name without the extension
    char *file;
} manual_t;

static char *folder;
static manual_t *manuals;
static int count, capacity;
static bool loaded;

/** Lower case, up to the length. */
static uint32_t hash_name (const char *name, size_t length) {
    uint32_t hash = FNV1A_32_OFFSET_BASIS;
    for (size_t i = 0; i < length; i++) {
        uint8_t c = name[i];
        hash = (hash ^ (c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c)) * FNV1A_32_PRIME;
    }
    return hash;
}

static void forget (void) {
    for (int i = 0; i < count; i++) {
        free(manuals[i].file);
    }
    free(manuals);
    manuals = NULL;
    count = capacity = 0;
    loaded = false;
}

static void add (void *arg, const char *name, int64_t size, bool is_directory) {
    size_t length = strlen(name);
    size_t extension = strlen(MANUAL_EXTENSION);
    if (is_directory || name[0] == '.' || length <= extension || strcasecmp(name + length - extension, MANUAL_EXTENSION) != 0) {
        return;
    }
    if (count == capacity) {
        int larger = capacity ? capacity * 2 : 64;
        manual_t *list = larger <= FILES_MAX ? realloc(manuals, larger * sizeof(*list)) : NULL;
        if (!list) {
            return;
        }
        manuals = list;
        capacity = larger;
    }
    length -= extension;
    manual_t manual = { .name = hash_name(name, length), .file = strdup(name) };
    if (!manual.file) {
        return;
    }
    if (length > CODE_LENGTH + 2 && name[length - 1] == ')' && name[length - CODE_LENGTH - 2] == '(') {
        memcpy(manual.code, &name[length - CODE_LENGTH - 1], CODE_LENGTH);
    }
    manuals[count++] = manual;
}

static void load (void) {
    if (!loaded && folder) {
        forget();
        loaded = directory_read(folder, add, NULL) != DIRECTORY_ERROR;
    }
}

void manuals_init (const char *storage_prefix) {
    path_t *path = path_init(storage_prefix, FOLDER);
    free(folder);
    folder = path ? strdup(path_get(path)) : NULL;
    path_free(path);
    forget();
    load();
}

void manuals_forget (void) {
    loaded = false;
}

/** The menu shows the box art of these regions too, in this order. */
static int rank_region (char region, char wanted) {
    static const char order[] = "EPJUA";
    const char *found = strchr(order, region);
    return region == wanted ? 0 : (found && *found ? 1 + (found - order) : (int)sizeof(order));
}

static const manual_t *find (const char *rom_path, const char game_code[4]) {
    if (count == 0) {
        return NULL;
    }
    const char *slash = strrchr(rom_path, '/');
    const char *name = slash ? slash + 1 : rom_path;
    const char *dot = strrchr(name, '.');
    uint32_t hash = hash_name(name, dot ? (size_t)(dot - name) : strlen(name));
    bool is_homebrew = game_code[1] == 'E' && game_code[2] == 'D';

    const manual_t *best = NULL;
    int best_rank = 0;
    for (int i = 0; i < count; i++) {
        const manual_t *manual = &manuals[i];
        if (manual->name == hash) {
            return manual;
        }
        if (manual->code[0] && !is_homebrew && memcmp(manual->code, game_code, CODE_LENGTH - 1) == 0) {
            int rank = rank_region(manual->code[3], game_code[3]);
            if (!best || rank < best_rank) {
                best = manual;
                best_rank = rank;
            }
        }
    }
    return best;
}

path_t *manuals_find (const char *rom_path, const char game_code[4]) {
    load();
    const manual_t *manual = find(rom_path, game_code);
    path_t *path = manual ? path_create(folder) : NULL;
    if (path) {
        path_push(path, manual->file);
    }
    return path;
}
