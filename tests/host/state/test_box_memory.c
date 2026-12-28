/* The large pictures of the 3D box in a memory that is in pieces: there is more than enough, but few pieces fit a picture. */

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
#define rspq_wait() ((void)0)
#define is_memory_expanded() true

static uint32_t now;
#undef TICKS_READ
#define TICKS_READ() now
#undef TICKS_SINCE
#define TICKS_SINCE(since) (now - (since))
#undef TICKS_FROM_MS
#define TICKS_FROM_MS(ms) (ms)

// A small memory, first fit, as malloc of the console
#define KB          (1024)
#define UNIT        (4 * KB)
#define UNITS       (2048 / 4)
static uint8_t memory[UNITS * UNIT];
static int owners[UNITS], last_owner;

static int units (size_t bytes) { return (bytes + UNIT - 1) / UNIT; }

static void *take (size_t bytes) {
    for (int i = 0, run = 0; i < UNITS; i++) {
        run = owners[i] ? 0 : run + 1;
        if (run == units(bytes)) {
            last_owner++;
            for (int k = i - run + 1; k <= i; k++) {
                owners[k] = last_owner;
            }
            return &memory[(i - run + 1) * UNIT];
        }
    }
    return NULL;
}

static void give_back (void *piece) {
    if (piece) {
        int i = ((uint8_t *)piece - memory) / UNIT;
        int owner = owners[i];
        assert(owner);
        while (i < UNITS && owners[i] == owner) {
            owners[i++] = 0;
        }
    }
}

static int free_kb (void) {
    int count = 0;
    for (int i = 0; i < UNITS; i++) {
        count += owners[i] == 0;
    }
    return count * 4;
}

static surface_t take_surface (int width, int height) {
    return (surface_t) { .width = width, .height = height, .stride = width * 2, .buffer = take(width * height * 2) };
}

static surface_t kept, lent;        // The background of the menu

static void free_surface (surface_t *surface) {
    uint8_t *start = lent.buffer, *buffer = surface->buffer;
    if (!start || surface->width == lent.width || buffer < start || buffer >= start + (lent.stride * lent.height)) {
        give_back(buffer);
    }
    *surface = (surface_t) { 0 };
}

#undef surface_free
#define surface_free(surface) free_surface(surface)
#undef surface_alloc
#define surface_alloc(format, w, h) take_surface(w, h)
#define surface_make_linear(pixels, format, w, h) ((surface_t) { .width = (w), .height = (h), .stride = (w) * 2, .buffer = (pixels) })

bool canvas_has_background (void) { return kept.buffer != NULL; }
surface_t canvas_borrow_background (void) {
    lent = kept;
    kept = (surface_t) { 0 };
    return lent;
}
void canvas_return_background (surface_t back) {
    kept = back;
    lent = (surface_t) { 0 };
}

#include "menu/game_model.c"

static component_boxart_t *loading[8];
static uint8_t *look_background;
static bool room_is_made, card_fails;
static int rooms;

bool ui_components_boxart_has_reserve (size_t more) {
    void *pieces[32];
    int count = 0, wanted = ((288 * KB) + more + (36 * KB) - 1) / (36 * KB);
    while (count < wanted && (pieces[count] = take(36 * KB))) {
        count++;
    }
    for (int i = 0; i < count; i++) {
        give_back(pieces[i]);
    }
    return count == wanted;
}

bool ui_components_boxart_reserve (component_boxart_t *image) {
    if (!image->reserved.buffer) {
        image->reserved = take_surface(image->packed.width, image->packed.height);
    }
    return image->reserved.buffer != NULL;
}

void browser_grid_free_kept (void) {}
void look_covers_trim (void) {}
bool ui_components_boxart_forget_oldest (void) { return false; }
void png_decoder_poll (void) {}
bool look_has_made_room (void) { return room_is_made; }
bool look_make_room (void) {
    rooms++;
    if (room_is_made) {
        return false;
    }
    give_back(look_background);
    look_background = NULL;
    room_is_made = true;
    return true;
}

component_boxart_t *ui_components_boxart_init (const char *prefix, uint64_t check_code, const char *code, const char *title, file_image_type_t view) {
    component_boxart_t *image = calloc(1, sizeof(*image));
    image->path = strdup("folder/picture");
    image->is_scan = view >= IMAGE_BOX_FRONT && view <= IMAGE_BOX_RIGHT;
    image->packed.width = image->is_scan ? 320 : 64;
    image->packed.height = image->is_scan ? 220 : 64;
    image->loading = true;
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
        if (image->image) {
            free_surface(image->image);
        }
        free(image->image);
        free_surface(&image->reserved);
        free(image->path);
        free(image);
    }
}

void ui_components_boxart_poll (void) {
    for (int i = 0; i < 8; i++) {
        component_boxart_t *image = loading[i];
        loading[i] = NULL;
        if (image) {
            uint8_t *place = image->reserved.buffer;
            assert(!place || owners[(place - memory) / UNIT]);     // Not free
            surface_t surface = image->reserved.buffer ? image->reserved : take_surface(image->packed.width, image->packed.height);
            image->reserved = (surface_t) { 0 };
            image->loading = false;
            if (card_fails) {
                free_surface(&surface);
            }
            if (surface.buffer) {
                image->image = malloc(sizeof(surface));
                *image->image = surface;
            }
        }
    }
}

/** Free pieces with something small between them: some that fit a picture, and then 12 of 100 KB that don't */
static void set_memory (int large) {
    memset(owners, 0xFF, sizeof(owners));
    for (int i = 0, unit = 0; i < large + 12; i++) {
        int size = i < large ? 140 / 4 : 100 / 4;
        memset(&owners[unit], 0, size * sizeof(int));
        unit += size + 1;
    }
    look_background = NULL;
    room_is_made = false;
    rooms = 0;
}

/** As game_model_create(), with the front and the back only */
static game_model_t *open_box (void) {
    game_model_t *model = calloc(1, sizeof(*model));
    model->storage_prefix = "sd:/";
    model->has_color = true;
    model->sides[SIDE_FRONT] = load_image(model, IMAGE_BOX_FRONT);
    model->sides[SIDE_BACK] = load_image(model, IMAGE_BOX_BACK);
    make_room_for_scans(model);
    return model;
}

static bool is_sharp (const game_model_t *model, side_t side) {
    return model->sides[side] && model->sides[side]->is_scan && model->sides[side]->image;
}

int main (void) {
    // The first frames of the box come before the pictures, and take from the front of the memory.
    set_memory(2);
    int before = free_kb();
    game_model_t *model = open_box();
    assert(!model->made_room);
    void *frames[9];
    for (int i = 0; i < 9; i++) {
        frames[i] = take(36 * KB);
        assert(frames[i]);
    }
    ui_components_boxart_poll();
    assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK));
    for (int i = 0; i < 9; i++) {
        give_back(frames[i]);
    }
    game_model_free(model);
    assert(free_kb() == before);

    // 1200 KB are free, but no piece fits. The background of the look is a large one.
    set_memory(0);
    before = free_kb();
    memset(&owners[UNITS - 150], 0, 150 * sizeof(int));
    look_background = &memory[(UNITS - 150) * UNIT];
    for (int i = UNITS - 150; i < UNITS; i++) {
        owners[i] = 100000;
    }
    model = open_box();
    assert(rooms == 1 && game_model_has_made_room(model));
    ui_components_boxart_poll();
    assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK));
    assert(game_model_take_made_room(model) && !game_model_take_made_room(model) && !game_model_has_made_room(model));
    game_model_free(model);
    assert(free_kb() == before + 600);

    // The kept background of the menu is lent, and comes back in one piece, however often. The rest of the look keeps its memory.
    set_memory(0);
    before = free_kb();
    memset(&owners[UNITS - 150], 0, 150 * sizeof(int));
    kept = take_surface(640, 480);
    assert(kept.buffer);
    void *place = kept.buffer;
    room_is_made = false;
    rooms = 0;
    for (int i = 0; i < 5; i++) {
        model = open_box();
        assert(rooms == 0 && !model->made_room && !kept.buffer);
        ui_components_boxart_poll();
        assert(is_sharp(model, SIDE_FRONT) && is_sharp(model, SIDE_BACK));
        const uint8_t *front = model->sides[SIDE_FRONT]->image->buffer, *back = model->sides[SIDE_BACK]->image->buffer;
        assert(front >= (uint8_t *)place && back >= front + (320 * 220 * 2) && back + (320 * 220 * 2) <= (uint8_t *)place + (640 * 480 * 2));
        game_model_free(model);
        assert(kept.buffer == place && free_kb() == before);
    }
    // Nothing loads into that memory after it went back, also if no side has a large picture yet.
    model = open_box();
    for (int i = 0; i < SIDE_COUNT; i++) {
        ui_components_boxart_free(model->sides[i]);
        model->sides[i] = NULL;
    }
    model->front = load_image(model, IMAGE_BOXART_FRONT);     // The start waits for this one
    model->second_try = load_image(model, IMAGE_BOX_BACK);
    use_place(model, SIDE_BACK, model->second_try);
    assert(game_model_drop_scans(model) && !model->second_try && !lent.buffer);
    game_model_free(model);
    set_memory(0);
    memset(&owners[UNITS - 150], 0, 150 * sizeof(int));
    kept = take_surface(640, 480);

    // The start scene gets that memory.
    model = open_box();
    ui_components_boxart_poll();
    assert(game_model_drop_scans(model) && !kept.buffer && free_kb() > before + 400);    // Two sides are drawn now
    game_model_free(model);
    assert(!kept.buffer && free_kb() == before + 600);

    // Nothing helps, or somebody else has the memory of the look. Nothing stays taken.
    for (int others = 0; others < 2; others++) {
        set_memory(0);
        room_is_made = others;
        model = open_box();
        assert(rooms == !others && free_kb() == 1200);
        ui_components_boxart_poll();
        assert(!is_sharp(model, SIDE_FRONT) && !is_sharp(model, SIDE_BACK));
        game_model_free(model);
        assert(free_kb() == 1200);
    }

    // Closed before they load, given up for the start, and a card that can't be read
    for (int i = 0; i < 3; i++) {
        set_memory(2);
        before = free_kb();
        model = open_box();
        assert(free_kb() < before);
        if (i == 1) {
            assert(game_model_drop_scans(model));
        } else if (i == 2) {
            card_fails = true;
            ui_components_boxart_poll();
            card_fails = false;
        }
        game_model_free(model);
        assert(free_kb() == before);
    }
    return 0;
}
