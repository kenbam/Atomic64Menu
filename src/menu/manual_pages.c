/**
 * @file manual_pages.c
 * @brief Remembers the page on which a manual was closed
 * @ingroup menu
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "manual_pages.h"
#include "utils/fs.h"
#include "utils/ini_file.h"

#define MANUALS_MAX (32)
#define GROUP       "manuals"

typedef struct {
    char *manual;
    int page;
} place_t;

static char *file_path;
static place_t places[MANUALS_MAX];     // The manual that was read last comes first
static int count;
static bool loaded;
static bool load_failed;                // The file is there but could not be read, so it must not be replaced

void manual_pages_init (const char *path) {
    for (int i = 0; i < count; i++) {
        free(places[i].manual);
    }
    count = 0;
    free(file_path);
    file_path = strdup(path);
    loaded = false;
}

static void load (void) {
    if (loaded || !file_path) {
        return;
    }
    loaded = true;

    mini_t *ini = ini_load(file_path);
    load_failed = !ini && !file_is_missing(file_path);
    for (int i = 0; ini && i < MANUALS_MAX; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%d_path", i);
        const char *manual = mini_get_string(ini, GROUP, key, "");
        snprintf(key, sizeof(key), "%d_page", i);
        int page = mini_get_int(ini, GROUP, key, 0);
        char *copy = manual[0] ? strdup(manual) : NULL;
        if (copy) {
            places[count++] = (place_t) { copy, page };
        }
    }
    mini_free(ini);
}

static void save (void) {
    if (!file_path || load_failed) {
        return;
    }
    mini_t *ini = mini_create(file_path);
    for (int i = 0; i < count; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%d_path", i);
        mini_set_string(ini, GROUP, key, places[i].manual);
        snprintf(key, sizeof(key), "%d_page", i);
        mini_set_int(ini, GROUP, key, places[i].page);
    }
    ini_save(ini);
    mini_free(ini);
}

static int find (const char *manual) {
    load();
    int i = 0;
    while (i < count && strcmp(places[i].manual, manual) != 0) {
        i++;
    }
    return i;
}

int manual_pages_get (const char *manual, int fallback) {
    int i = find(manual);
    return i < count ? places[i].page : fallback;
}

void manual_pages_set (const char *manual, int page) {
    int old = find(manual);
    if (old < count && places[old].page == page) {
        return;
    }
    place_t place = { old < count ? places[old].manual : strdup(manual), page };
    if (!place.manual) {
        return;
    }
    if (old == MANUALS_MAX) {
        old--;
        free(places[old].manual);
    } else if (old == count) {
        count++;
    }
    memmove(&places[1], &places[0], old * sizeof(place_t));
    places[0] = place;
    save();
}
