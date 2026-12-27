/**
 * @file card_walk.c
 * @brief Goes through all folders of the card, a file at a time
 * @ingroup menu
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "card_walk.h"

char *card_walk_join (const char *folder, const char *name) {
    size_t length = strlen(folder) + strlen(name) + 2;
    char *path = malloc(length);
    if (path) {
        bool has_slash = folder[0] != '\0' && folder[strlen(folder) - 1] == '/';
        snprintf(path, length, "%s%s%s", folder, has_slash ? "" : "/", name);
    }
    return path;
}

static void close_folder (card_walk_t *walk) {
    directory_close(&walk->directory);
    free(walk->folder);
    walk->folder = NULL;
}

void card_walk_stop (card_walk_t *walk) {
    close_folder(walk);
    for (int i = 0; i < walk->count; i++) {
        free(walk->folders[i].path);
    }
    free(walk->folders);
    walk->folders = NULL;
    walk->count = walk->capacity = 0;
    walk->running = false;
}

/** Takes ownership of the folder. */
static bool push (card_walk_t *walk, char *folder, uint32_t cluster) {
    if (folder && walk->count == walk->capacity) {
        int capacity = walk->capacity ? walk->capacity * 2 : 32;
        card_walk_folder_t *folders = realloc(walk->folders, capacity * sizeof(*folders));
        if (!folders) {
            free(folder);
            return false;
        }
        walk->folders = folders;
        walk->capacity = capacity;
    }
    if (folder) {
        walk->folders[walk->count++] = (card_walk_folder_t) { folder, cluster };
    }
    return folder != NULL;
}

void card_walk_start (card_walk_t *walk, const char *storage_prefix) {
    card_walk_stop(walk);
    walk->running = push(walk, strdup(storage_prefix), 0);
    if (!walk->running) {
        walk->fails("", false);
    }
}

static card_walk_folder_t take_next_folder (card_walk_t *walk) {
    int best = walk->count - 1;
    int best_priority = -1;
    for (int i = walk->count - 1; walk->priority && i >= 0; i--) {
        int priority = walk->priority(walk->folders[i].path);
        if (priority > best_priority) {
            best_priority = priority;
            best = i;
        }
    }
    card_walk_folder_t folder = walk->folders[best];
    walk->folders[best] = walk->folders[--walk->count];
    return folder;
}

static int get_depth (const char *folder) {
    int depth = 0;
    for (const char *c = folder; *c; c++) {
        depth += *c == '/';
    }
    return depth;
}

static void visit (card_walk_t *walk) {
    char *folder = card_walk_join(walk->folder, walk->directory.name);
    if (!folder || get_depth(walk->folder) > CARD_WALK_DEPTH) {
        walk->fails(folder ? folder : walk->folder, folder != NULL);
        free(folder);
    } else if (!push(walk, folder, directory_folder_cluster(&walk->directory))) {
        walk->fails(walk->folder, false);
    }
}

bool card_walk_step (card_walk_t *walk) {
    if (!walk->folder) {
        if (walk->count == 0) {
            walk->running = false;
            return false;
        }
        card_walk_folder_t folder = take_next_folder(walk);
        walk->folder = folder.path;
        directory_result_t result = directory_open_at(&walk->directory, folder.path, folder.cluster);
        if (result != DIRECTORY_MORE) {
            walk->fails(walk->folder, walk->directory.is_damaged);
            close_folder(walk);
        }
        return false;
    }

    directory_result_t result = directory_next(&walk->directory);
    if (result != DIRECTORY_MORE) {
        if (result != DIRECTORY_COMPLETE) {
            walk->fails(walk->folder, walk->directory.is_damaged);
        }
        close_folder(walk);
        return false;
    }
    if (walk->directory.is_directory) {
        if (walk->enters(walk)) {
            visit(walk);
        }
        return false;
    }
    return walk->directory.name[0] != '.';      // Leftovers of macOS have the names of real files
}
