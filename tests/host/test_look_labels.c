/* Labels of the grid when the memory is short. How they are drawn is not tested. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "surface.h"

#define LOOK_DRAW_H__
#define LOOK_TABLE_H__
#define CANVAS_H__
#define UI_COMPONENTS_H__
#define BROWSER_GRID_H__

typedef struct { int x0, y0, x1, y1; } area_t;
typedef struct { const char *name; int cartridge; float x, y; } look_art_t;

#define COVERS_KEEP_FREE                        (768 * 1024)
#define RGBA32(r, g, b, a)                      (0)
#define canvas_fill(...)                        ((void)0)
#define canvas_picture(...)                     ((void)0)
#define canvas_begin_picture(picture)           (true)
#define canvas_end_picture()                    ((void)0)
#define canvas_call_deferred(function, arg)     function(arg)
#define free_uncached                           free

static size_t left;
static int covers, freed;       // Of the other pages

bool is_memory_expanded (void) { return true; }
size_t memory_left (void) { return left; }
bool memory_is_free (size_t bytes) { return left >= bytes; }
uint32_t look_hash (const char *text) { return text[0]; }
bool look_labels_need_memory (void);

static bool browser_grid_free_oldest (void) {
    if (covers == 0) {
        return false;
    }
    covers--;
    freed++;
    left += 24 * 1024;
    return true;
}

static bool look_cover_free_oldest (void) { return false; }
static bool ui_components_boxart_forget_oldest (void) { return false; }

#include "menu/looks/look_labels.c"

/** A grid with one label. Returns whether its picture was made. */
static bool run (int frames) {
    bool is_made = false;
    for (int i = 0; i < frames; i++) {
        look_labels_poll(true);
        if (!look_label_show(1, (area_t) { 0 }) && look_label_begin(1, 100, 60)) {
            look_label_end();
            is_made = true;
        }
    }
    return is_made;
}

static void close_grid (void) {
    for (int i = 0; i < 20; i++) {
        look_labels_poll(false);
    }
}

int main (void) {
    // Only as many covers go as needed.
    left = 740 * 1024;
    covers = 20;
    assert(run(60) && freed > 0 && freed < 5 && !gave_up);
    close_grid();

    // Another look can come right after a shortage. Its grid has to load ahead.
    left = 100 * 1024;
    covers = 20;
    assert(!run(1) && look_labels_need_memory());
    look_labels_free();
    assert(!look_labels_need_memory());

    // The memory is never enough: after the last cover the grid loads ahead again, and what it loads stays.
    covers = 5;
    assert(!run(30) && covers == 0);
    assert(!look_labels_need_memory());
    covers = 10;
    for (int i = 0; i < 300; i++) {
        assert(!run(1) && covers == 10 && !look_labels_need_memory());
    }

    // The next grid tries again.
    close_grid();
    left = 760 * 1024;
    assert(run(60) && covers < 10);
    look_labels_free();
    return 0;
}
