/**
 * @file look_labels.c
 * @brief Labels of cartridges in a grid, kept as pictures
 * @ingroup menu
 */

#include <string.h>

#include "look_draw.h"
#include "look_labels.h"
#include "../browser_grid.h"
#include "../ui_components.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define LABELS          (20)        // Four rows of a grid and some that come next
#define NEW_PER_FRAME   (3)
#define FREE_PER_FRAME  (4)
#define KEEP_FRAMES     (3)         // Without a grid
#define FREE_FRAMES     (3)         // Until the memory of a picture is back
#define COVER_ROOM      KiB(192)    // In one piece, or the grid lets covers go

static struct {
    surface_t picture;
    uint32_t key, used;
} labels[LABELS];

static uint32_t frame = 1, short_at = 0;
static int made = 0, without_grid = 0;
static bool gave_up = false;        // Nothing more to free, and it was not enough. Until the grid is closed.

bool look_label_show (uint32_t key, area_t area) {
    for (int i = 0; i < LABELS; i++) {
        if (labels[i].picture.buffer && labels[i].key == key) {
            labels[i].used = frame;
            canvas_picture(&labels[i].picture, area.x0, area.y0, key, true);
            return true;
        }
    }
    return false;
}

static void free_deferred (surface_t *picture) {
    canvas_call_deferred(free_uncached, picture->buffer);
    *picture = (surface_t) { 0 };
}

/** Covers that are not on the screen go first, then a label that was not on the screen in the last frames. The memory is free a frame later. */
static void free_oldest (void) {
    static uint32_t last;
    if (frame - last < FREE_FRAMES) {
        return;
    }
    last = frame;
    if (browser_grid_free_oldest() || look_cover_free_oldest() || ui_components_boxart_forget_oldest()) {
        return;
    }
    int oldest = -1;
    for (int i = 0; i < LABELS; i++) {
        if (labels[i].picture.buffer && frame - labels[i].used > 2 && (oldest < 0 || labels[i].used < labels[oldest].used)) {
            oldest = i;
        }
    }
    if (oldest >= 0) {
        free_deferred(&labels[oldest].picture);
        return;
    }
    gave_up = true;
    short_at = 0;
}

bool look_label_begin (uint32_t key, int width, int height) {
    int oldest = 0;
    for (int i = 1; i < LABELS; i++) {
        oldest = labels[i].used < labels[oldest].used ? i : oldest;
    }
    surface_t *picture = &labels[oldest].picture;
    if (!is_memory_expanded() || made >= NEW_PER_FRAME || labels[oldest].used == frame) {
        return false;
    }
    if (picture->buffer && (picture->width != width || picture->height != height)) {
        free_deferred(picture);
    }
    if (!picture->buffer) {
        size_t size = width * height * 2;
        if (memory_left() < size + COVERS_KEEP_FREE || !memory_is_free(size + COVER_ROOM)) {
            if (!gave_up) {
                short_at = frame;
                free_oldest();
            }
            return false;
        }
        *picture = surface_alloc(FMT_RGBA16, width, height);
    }
    labels[oldest].key = 0;
    if (!canvas_begin_picture(picture)) {
        return false;
    }
    labels[oldest].key = key;
    made++;
    canvas_fill(0, 0, width, height, RGBA32(0, 0, 0, 0));
    return true;
}

void look_label_end (void) {
    canvas_end_picture();
}

void look_label_keep (area_t area, uint32_t color, look_label_draw_t *draw, const look_art_t *art) {
    int width = area.x1 - area.x0, height = area.y1 - area.y0;
    uint32_t key = (look_hash(art->name) ^ ((color + art->cartridge) * 0x9E3779B1)) + (width * 0x85EBCA6B) + (height * 0xC2B2AE35);
    if (look_label_show(key, area)) {
        return;
    }
    if (!look_label_begin(key, width, height)) {
        draw(art);
        return;
    }
    look_art_t moved = *art;
    moved.x -= area.x0;
    moved.y -= area.y0;
    draw(&moved);
    look_label_end();
    look_label_show(key, area);
}

bool look_labels_need_memory (void) {
    return short_at > 0 && frame - short_at < 60;
}

void look_labels_poll (bool is_grid) {
    frame++;
    made = 0;
    without_grid = is_grid ? 0 : without_grid + 1;
    if (without_grid <= KEEP_FRAMES) {
        return;
    }
    gave_up = false;
    for (int i = 0, freed = 0; i < LABELS && freed < FREE_PER_FRAME; i++) {
        if (labels[i].picture.buffer) {
            free_deferred(&labels[i].picture);
            freed++;
        }
    }
}

void look_labels_free (void) {
    for (int i = 0; i < LABELS; i++) {
        surface_free(&labels[i].picture);
    }
    memset(labels, 0, sizeof(labels));
    short_at = 0;       // The next look may not call look_labels_poll()
    gave_up = false;
}
