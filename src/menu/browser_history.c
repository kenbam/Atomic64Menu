/**
 * @file browser_history.c
 * @brief Folders that were shown before, so that going back does not read the card
 * @ingroup menu
 */

#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "browser_grid.h"
#include "browser_history.h"
#include "folder_list.h"

#define MAX_SCREENS         (8)
#define MAX_BYTES           (256 * 1024)
#define MAX_BYTES_4MB       (64 * 1024)
#define ALLOCATION_BYTES    (16)

typedef struct {
    char *path;     /**< NULL when free */
    browser_screen_t screen;
    size_t bytes;
    uint32_t added;
} kept_screen_t;

static kept_screen_t kept[MAX_SCREENS];
static uint32_t added_count = 0;

void browser_screen_free (browser_screen_t *screen) {
    browser_grid_forget(screen->list);
    for (int32_t i = 0; i < screen->entries; i++) {
        free(screen->list[i].name);
        free(screen->list[i].path);
    }
    free(screen->list);
    *screen = (browser_screen_t) { 0 };
}

static size_t screen_bytes (const browser_screen_t *screen) {
    // A list grows by doubling, so half of it can be empty.
    size_t bytes = screen->entries * 2 * sizeof(entry_t);
    for (int32_t i = 0; i < screen->entries; i++) {
        bytes += strlen(screen->list[i].name) + ALLOCATION_BYTES;
    }
    return bytes;
}

static void drop (kept_screen_t *slot) {
    browser_screen_free(&slot->screen);
    free(slot->path);
    *slot = (kept_screen_t) { 0 };
}

static bool is_above (const char *parent, const char *path) {
    return strncmp(parent, path, strlen(parent)) == 0;
}

/** The folders on the way back from `path` go last. */
static kept_screen_t *find_victim (const char *path) {
    kept_screen_t *victim = NULL;
    for (int i = 0; i < MAX_SCREENS; i++) {
        kept_screen_t *slot = &kept[i];
        if (!slot->path) {
            continue;
        }
        bool above = is_above(slot->path, path);
        bool victim_above = victim && is_above(victim->path, path);
        if (!victim || (victim_above && !above) || (above == victim_above && slot->added < victim->added)) {
            victim = slot;
        }
    }
    return victim;
}

void browser_history_put (const char *path, browser_screen_t screen) {
    browser_screen_t old;
    if (browser_history_take(path, &old)) {
        browser_screen_free(&old);
    }

    size_t budget = is_memory_expanded() ? MAX_BYTES : MAX_BYTES_4MB;
    size_t bytes = screen_bytes(&screen);
    char *key = (bytes <= budget) ? strdup(path) : NULL;
    if (!key) {
        browser_screen_free(&screen);
        return;
    }

    while (true) {
        size_t total = bytes;
        kept_screen_t *slot = NULL;
        for (int i = 0; i < MAX_SCREENS; i++) {
            total += kept[i].bytes;
            if (!kept[i].path) {
                slot = &kept[i];
            }
        }
        if (slot && total <= budget) {
            *slot = (kept_screen_t) { .path = key, .screen = screen, .bytes = bytes, .added = ++added_count };
            return;
        }
        drop(find_victim(path));
    }
}

bool browser_history_has (const char *path) {
    for (int i = 0; i < MAX_SCREENS; i++) {
        if (kept[i].path && strcmp(kept[i].path, path) == 0) {
            return true;
        }
    }
    return false;
}

bool browser_history_take (const char *path, browser_screen_t *screen) {
    for (int i = 0; i < MAX_SCREENS; i++) {
        if (kept[i].path && strcmp(kept[i].path, path) == 0) {
            *screen = kept[i].screen;
            free(kept[i].path);
            kept[i] = (kept_screen_t) { 0 };
            return true;
        }
    }
    return false;
}

void browser_history_clear (void) {
    folder_list_forget();
    for (int i = 0; i < MAX_SCREENS; i++) {
        if (kept[i].path) {
            drop(&kept[i]);
        }
    }
}
