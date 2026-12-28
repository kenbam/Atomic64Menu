/* When the 3D box loads its large pictures, and that the start scene loads none after it has counted the free memory. */

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "surface.h"

// Only what the headers and the drawing need. Nothing is drawn here.
typedef struct { uint8_t r, g, b, a; } color_t;
#define RGBA32(r, g, b, a) ((color_t) { (r), (g), (b), (a) })
#define color_from_packed16(c) RGBA32((c) >> 8, (c) >> 3, (c) << 2, 0xFF)
typedef struct { int style_id, width, height, align, valign, wrap, indent, line_spacing; bool disable_aa_fix; } rdpq_textparms_t;
typedef struct { int nlines; } rdpq_paragraph_t;
typedef struct { int s0, t0, width, height; float scale_x, scale_y; } rdpq_blitparms_t;
typedef int rdpq_align_t, rdpq_valign_t, rdpq_textwrap_t;
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT, VALIGN_TOP, VALIGN_CENTER, VALIGN_BOTTOM, WRAP_WORD, WRAP_ELLIPSES };
#define rdpq_attach(...) ((void)0)
#define rdpq_attach_clear(...) ((void)0)
#define rdpq_detach() ((void)0)
#define rdpq_set_mode_fill(...) ((void)0)
#define rdpq_fill_rectangle(...) ((void)0)
#define rdpq_set_mode_standard(...) ((void)0)
#define rdpq_mode_filter(...) ((void)0)
#define rdpq_tex_blit(...) ((void)0)
#define rdpq_text_printn(...) ((void)0)
#define rdpq_clear(color) ((void)(color))
#define rdpq_call_deferred(call, arg) call(arg)
#define rspq_wait() (waits++)
#define is_memory_expanded() true
static int waits;
static uint32_t now;
#undef TICKS_READ
#define TICKS_READ() now
#undef TICKS_SINCE
#define TICKS_SINCE(since) (now - (since))
#undef TICKS_FROM_MS
#define TICKS_FROM_MS(ms) (ms)
#undef surface_free
#define surface_free(surface) free_surface(surface)
#undef surface_alloc
#define surface_alloc(format, w, h) ((surface_t) { .width = (w), .height = (h) })
#define surface_make_linear(pixels, format, w, h) ((surface_t) { .width = (w), .height = (h), .buffer = (pixels) })

static int free_kb;
static uint16_t pixels[320 * 220];

/** Only the reserved memory of a large picture counts */
static void free_surface (surface_t *surface) {
    free_kb += surface->buffer == pixels ? 138 : 0;
    surface->buffer = NULL;
}

#include "menu/game_model.c"

// The memory, and the pictures it goes to
static int loads;
static bool frees_covers, small_fails, card_fails;
static component_boxart_t *loading[8];
static surface_t picture = { .width = 320, .height = 220, .stride = 640, .buffer = pixels };

bool ui_components_boxart_has_reserve (size_t more) { return (size_t)free_kb * 1024 >= more + (288 * 1024); }
bool ui_components_boxart_has_room_for_scan (size_t bytes) { return (size_t)free_kb * 1024 >= bytes + (288 * 1024); }
bool ui_components_boxart_reserve (component_boxart_t *image) {
    if (!image->reserved.buffer && free_kb >= 138) {
        free_kb -= 138;
        image->reserved.buffer = pixels;
    }
    return image->reserved.buffer != NULL;
}
bool look_has_made_room (void) { return false; }
bool look_make_room (void) { return false; }
void browser_grid_free_kept (void) {
    free_kb += frees_covers ? 400 : 0;
    frees_covers = false;
}
void look_covers_trim (void) {}
bool canvas_has_background (void) { return false; }
surface_t canvas_borrow_background (void) { return (surface_t) { 0 }; }
void canvas_return_background (surface_t lent) { abort(); }
bool ui_components_boxart_forget_oldest (void) { return false; }
void png_decoder_poll (void) {}

component_boxart_t *ui_components_boxart_init (const char *prefix, uint64_t check_code, const char *code, const char *title, file_image_type_t view) {
    component_boxart_t *image = calloc(1, sizeof(*image));
    image->path = strdup("folder/picture");
    image->is_scan = view >= IMAGE_BOX_FRONT && view <= IMAGE_BOX_RIGHT;
    image->packed.width = 320;
    image->packed.height = 220;
    image->loading = true;
    loads += image->is_scan;
    for (int i = 0; i < 8; i++) {
        if (!loading[i]) {
            loading[i] = image;
            return image;
        }
    }
    abort();
}

void ui_components_boxart_free (component_boxart_t *image) {
    for (int i = 0; image && i < 8; i++) {
        loading[i] = loading[i] == image ? NULL : loading[i];
    }
    if (image) {
        free_surface(&image->reserved);
        free(image->path);
        free(image);
    }
}

/** Every picture that waits. A large one needs 138 KB, and what has to stay free. */
void ui_components_boxart_poll (void) {
    for (int i = 0; i < 8; i++) {
        if (loading[i]) {
            component_boxart_t *image = loading[i];
            loading[i] = NULL;
            image->loading = false;
            bool reserved = image->reserved.buffer;
            bool fits = image->is_scan ? !card_fails && (reserved || free_kb >= 138 + 288) : !small_fails;
            free_surface(&image->reserved);
            image->image = fits ? &picture : NULL;
            image->try_again = !fits;
            free_kb -= image->is_scan && fits ? 138 : 0;
        }
    }
}

/** As game_model_create(), with the front and the back only */
static game_model_t *open_box (void) {
    game_model_t *model = calloc(1, sizeof(*model));
    model->storage_prefix = "sd:/";
    model->has_color = true;
    model->front = load_image(model, IMAGE_BOXART_FRONT);
    model->sides[SIDE_FRONT] = load_image(model, IMAGE_BOX_FRONT);
    model->sides[SIDE_BACK] = load_image(model, IMAGE_BOX_BACK);
    make_room_for_scans(model);
    return model;
}

static void run_frames (game_model_t *model, int count) {
    for (int i = 0; i < count; i++) {
        now += 17;
        ui_components_boxart_poll();
        replace_missing_images(model, false);
        try_missed_again(model);
    }
}

static bool is_sharp (const game_model_t *model, side_t side) {
    return model->sides[side] && model->sides[side]->is_scan && model->sides[side]->image;
}

int main (void) {
    // Enough memory for the front only. The back comes when something frees memory.
    free_kb = 500;
    game_model_t *model = open_box();
    run_frames(model, 100);
    assert(is_sharp(model, SIDE_FRONT) + is_sharp(model, SIDE_BACK) == 1);
    int before = loads;
    free_kb += 400;
    run_frames(model, 60);
    assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK) && loads == before + 1);
    // For the start scene both can go, and nothing large is loaded after that.
    assert(game_model_drop_scans(model));
    assert(model->back_text.width == BACK_WIDTH);   // Nothing loads the small one there, so the back is drawn
    before = loads;
    free_kb = 5000;
    run_frames(model, 200);
    assert(!is_sharp(model, SIDE_FRONT) && !is_sharp(model, SIDE_BACK) && loads == before);
    assert(!game_model_drop_scans(model));
    game_model_free(model);

    // The start scene comes while they still wait, or after they had no memory.
    for (int frames = 0; frames < 3; frames++) {
        free_kb = 100;
        model = open_box();
        run_frames(model, frames);
        game_model_load_images(model);
        assert(model->sides[SIDE_BACK] ? model->sides[SIDE_BACK]->image != NULL : model->back_text.width == BACK_WIDTH);
        before = loads;
        free_kb = 5000;
        run_frames(model, 200);
        assert(!is_sharp(model, SIDE_FRONT) && !is_sharp(model, SIDE_BACK) && loads == before);
        game_model_free(model);
    }

    // Kept covers go first, if that is enough.
    free_kb = 200;
    frees_covers = true;
    model = open_box();
    run_frames(model, 3);
    assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK));
    game_model_free(model);

    // The box opened with enough, and its first frames took what was left. The pictures have theirs.
    free_kb = 1000;
    frees_covers = true;
    model = open_box();
    assert(frees_covers);
    free_kb = 300;
    run_frames(model, 1);
    assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK) && frees_covers);
    game_model_free(model);

    // Also when the small picture that stands in for it can't be loaded
    free_kb = 100;
    frees_covers = false;
    model = open_box();
    small_fails = true;
    run_frames(model, 5);
    small_fails = false;
    assert(!model->sides[SIDE_BACK]);
    free_kb = 5000;
    run_frames(model, 100);
    assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK));
    game_model_free(model);

    // A card that can't be read is not asked forever.
    free_kb = 100;
    model = open_box();
    run_frames(model, 3);
    before = loads;
    card_fails = true;
    free_kb = 5000;
    for (int i = 0; i < 100; i++) {
        now += 600;
        try_missed_again(model);
        ui_components_boxart_poll();
    }
    assert(loads - before == SECOND_TRIES_MAX);
    game_model_free(model);
    return 0;
}
