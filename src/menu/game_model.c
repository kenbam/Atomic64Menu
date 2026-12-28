/**
 * @file game_model.c
 * @brief The box and the cartridge or disk of a game as 3D objects
 * @ingroup menu
 */

#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "browser_grid.h"
#include "canvas.h"
#include "cartridge_model.h"
#include "disk_model.h"
#include "fonts.h"
#include "game_model.h"
#include "look.h"
#include "looks/look_draw.h"
#include "png_decoder.h"
#include "rom_metadata.h"
#include "ui_components.h"
#include "utils/utils.h"

#define BOX_DEPTH       (0.26f)
#define BOX_AREA        (1.72f)     // Width times height, so boxes of any shape look equally large

#define FRAMES_BYTES    (3 * 115 * 1024)    // The recorded frames of the box that wait while the scans load
#define SECOND_TRIES_MAX (10)       // For all sides

// Whole tiles of the texture memory, as the scans
#define BACK_WIDTH      (320)
#define BACK_HEIGHT     (220)
#define BACK_CHARS      (32)        // On one line of its text
#define SPINE_WIDTH     (320)
#define SPINE_HEIGHT    (44)
#define SPINE_MARK      (40)        // The corner with the logo
#define LABEL_WIDTH     (160)       // Of a disk, with the shape of the real one
#define LABEL_HEIGHT    (88)
#define STRIP_WIDTH     (200)
#define STRIP_HEIGHT    (26)
#define STRIP_MARK      (46)        // The black part of the strip

typedef enum {
    SIDE_FRONT,
    SIDE_BACK,
    SIDE_TOP,
    SIDE_BOTTOM,
    SIDE_LEFT,
    SIDE_RIGHT,
    SIDE_COUNT,
} side_t;

/** Where the image of a side starts and how it lies. From the center of the box, so that 1 is its edge. */
typedef struct {
    vec3_t corners[3];      // Top left, top right, bottom left
    vec3_t normal;
} side_shape_t;

struct game_model {
    component_boxart_t *front;
    component_boxart_t *sides[SIDE_COUNT];  // The large images, or else the small ones. The small front is `front`.
    const char *storage_prefix;     // NULL for a disk without an ID, which has no images. The next three are also for loading.
    uint64_t check_code;
    char game_code[4];              // Homebrew may start with a zero
    char *rom_title;
    char *scans;                    // The folder that the large images are for, or NULL
    char *label_scan;               // The same for the label of the cartridge
    bool has_front_scan;
    surface_t lent;                 // The kept background of the menu, for the large images. It goes back in one piece.
    void *places[SIDE_COUNT];       // Where each of them is in it
    bool made_room;                 // In the memory of the look, for the large images
    size_t missed[SIDE_COUNT];      // The size of large images that had no memory, or a read error
    component_boxart_t *second_try; // Of one of them, while the small one stays
    side_t second_side;
    int second_tries;
    uint32_t tried_at;
    bool in_start_scene;            // It counts the free memory once, so nothing large is loaded after that
    float ratio;                    // Width by height of the front, 0 until it is known
    const surface_t *measured[SIDE_COUNT];  // The image that `bars` is for
    int bars[SIDE_COUNT];           // The height of the black bars above and below
    color_t edges[SIDE_COUNT];      // Of the front, for the sides without an image
    component_boxart_t *cartridge;  // A scan of the front
    cartridge_look_t look;
    bool is_disk;
    disk_look_t disk_look;
    surface_t label;            // Of a disk
    surface_t strip;
    char code[16];              // As on the label of a disk
    surface_t back_text;        // For games without a picture of the back
    surface_t spine;
    char *title;
    char *facts;
    char *blurb;
    color_t color;
    bool has_color;
    bool drawn;
};

static const file_image_type_t large_images[SIDE_COUNT] = {
    [SIDE_FRONT] = IMAGE_BOX_FRONT, [SIDE_BACK] = IMAGE_BOX_BACK, [SIDE_TOP] = IMAGE_BOX_TOP,
    [SIDE_LEFT] = IMAGE_BOX_LEFT, [SIDE_RIGHT] = IMAGE_BOX_RIGHT,
};
static const file_image_type_t small_images[SIDE_COUNT] = {
    [SIDE_BACK] = IMAGE_BOXART_BACK, [SIDE_TOP] = IMAGE_BOXART_TOP,
    [SIDE_LEFT] = IMAGE_BOXART_LEFT, [SIDE_RIGHT] = IMAGE_BOXART_RIGHT,
};

static float reading_light = 0.0f;
static bool is_label_covered = false;
static const color_t gray = RGBA32(0x70, 0x72, 0x78, 0xFF);
static const color_t paper = RGBA32(0xE8, 0xE8, 0xE2, 0xFF);     // Also the outline of STL_INK

// The title is on the top of a wide box, and on both sides of a high one, where its start is up on the left and down on the right.
static const side_shape_t shapes[SIDE_COUNT] = {
    [SIDE_FRONT] = { { { -1, 1, 1 }, { 1, 1, 1 }, { -1, -1, 1 } }, { 0, 0, 1 } },
    [SIDE_BACK] = { { { 1, 1, -1 }, { -1, 1, -1 }, { 1, -1, -1 } }, { 0, 0, -1 } },
    [SIDE_TOP] = { { { -1, 1, -1 }, { 1, 1, -1 }, { -1, 1, 1 } }, { 0, 1, 0 } },
    [SIDE_BOTTOM] = { { { -1, -1, 1 }, { 1, -1, 1 }, { -1, -1, -1 } }, { 0, -1, 0 } },
    [SIDE_LEFT] = { { { -1, 1, 1 }, { -1, -1, 1 }, { -1, 1, -1 } }, { -1, 0, 0 } },
    [SIDE_RIGHT] = { { { 1, -1, 1 }, { 1, 1, 1 }, { 1, -1, -1 } }, { 1, 0, 0 } },
};


bool game_model_is_enabled (const menu_t *menu) {
    return menu->settings.objects_3d_enabled && is_memory_expanded();
}

static component_boxart_t *load_image (const game_model_t *model, file_image_type_t type) {
    return model->storage_prefix ?
        ui_components_boxart_init(model->storage_prefix, model->check_code, model->game_code, model->rom_title, type) : NULL;
}

/** Call it after the front was requested. The images are loaded in this order. */
static void load_sides (game_model_t *model, bool with_scans) {
    static const side_t order[] = { SIDE_BACK, SIDE_FRONT, SIDE_TOP, SIDE_LEFT, SIDE_RIGHT };
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        side_t side = order[i];
        model->sides[side] = with_scans ? load_image(model, large_images[side]) : NULL;
        // Only boxes looked at closely need all sides.
        if (!model->sides[side] && side != SIDE_FRONT && (with_scans || side == SIDE_BACK || side == SIDE_TOP)) {
            model->sides[side] = load_image(model, small_images[side]);
        }
    }
}

static size_t get_scan_size (const component_boxart_t *scan) {
    return scan->packed.width * scan->packed.height * 2;
}

static bool is_scan (const component_boxart_t *side) {
    return side && side->is_scan;
}

static void use_place (const game_model_t *model, side_t side, component_boxart_t *scan) {
    scan->reserved = surface_make_linear(model->places[side], FMT_RGBA16, scan->packed.width, scan->packed.height);
}

/** Nobody sees the kept background behind the box, and it has room for all sides. Returns false if one is not in it. */
static bool borrow_background (game_model_t *model) {
    if (!canvas_has_background()) {
        return false;
    }
    model->lent = canvas_borrow_background();
    size_t used = 0, size = model->lent.stride * model->lent.height;
    bool all = true;
    for (int i = 0; i < SIDE_COUNT; i++) {
        if (!is_scan(model->sides[i])) {
            continue;
        }
        size_t bytes = ALIGN(get_scan_size(model->sides[i]), 64);
        if (used + bytes <= size) {
            model->places[i] = (uint8_t *)model->lent.buffer + used;
            used += bytes;
            use_place(model, i, model->sides[i]);
        } else {
            all = false;
        }
    }
    return all;
}

/** Takes the memory of all large images at once, so that nothing cuts it up before they load. Keeps it only if enough is left for the rest. */
static bool reserve_scans (game_model_t *model) {
    bool has_room = true;
    for (int i = 0; i < SIDE_COUNT && has_room; i++) {
        has_room = !is_scan(model->sides[i]) || ui_components_boxart_reserve(model->sides[i]);
    }
    has_room = has_room && ui_components_boxart_has_reserve(FRAMES_BYTES);
    for (int i = 0; i < SIDE_COUNT && !has_room; i++) {
        if (is_scan(model->sides[i]) && !model->places[i]) {
            surface_free(&model->sides[i]->reserved);
        }
    }
    return has_room;
}

/** Free what is only kept for later, and at last the memory of the look, if the large images need it. Those of this model are not freed. */
static void make_room_for_scans (game_model_t *model) {
    bool has_scans = false;
    for (int i = 0; i < SIDE_COUNT; i++) {
        has_scans = has_scans || is_scan(model->sides[i]);
    }
    if (!has_scans || reserve_scans(model)) {
        return;
    }
    browser_grid_free_kept();
    look_covers_trim();
    rspq_wait();
    bool has_room = reserve_scans(model);
    while (!has_room && ui_components_boxart_forget_oldest()) {
        rspq_wait();
        has_room = reserve_scans(model);
    }
    // The covers can leave a lot of memory in pieces that are too small. The kept background is a large one.
    has_room = has_room || borrow_background(model);
    if (!has_room && !look_has_made_room() && look_make_room()) {
        model->made_room = true;
        rspq_wait();
        has_room = reserve_scans(model);
    }
    // Rather some than none. The others are tried once more when they load.
    for (int i = 0; i < SIDE_COUNT && !has_room; i++) {
        if (is_scan(model->sides[i]) && !model->places[i] && ui_components_boxart_reserve(model->sides[i]) && !ui_components_boxart_has_reserve(FRAMES_BYTES)) {
            surface_free(&model->sides[i]->reserved);
        }
    }
}

bool game_model_take_made_room (game_model_t *model) {
    bool made_room = model && model->made_room;
    if (made_room) {
        model->made_room = false;
    }
    return made_room;
}

bool game_model_has_made_room (const game_model_t *model) {
    return model->made_room;
}

/** The images can be given up later, so this comes first. */
static void find_scans (game_model_t *model) {
    const component_boxart_t *front = model->sides[SIDE_FRONT], *back = model->sides[SIDE_BACK];
    if (back && back->is_scan) {
        model->scans = strdup(back->path);
        if (!model->scans) {
            return;
        }
        *strrchr(model->scans, '/') = '\0';
        model->has_front_scan = front && front->is_scan;
    }
}

static void find_label (game_model_t *model) {
    model->label_scan = model->cartridge ? strdup(model->cartridge->path) : NULL;
    if (model->label_scan) {
        *strrchr(model->label_scan, '/') = '\0';
    }
}

static char *copy_text (const char *text) {
    return text[0] ? strdup(text) : NULL;
}

game_model_t *game_model_create (menu_t *menu, bool with_scans) {
    game_model_t *model = calloc(1, sizeof(*model));
    if (!model) {
        return NULL;
    }
    const rom_info_t *rom = &menu->load.rom_info;
    model->color = gray;
    model->storage_prefix = menu->storage_prefix;
    model->check_code = rom->check_code;
    memcpy(model->game_code, rom->game_code, sizeof(model->game_code));
    model->rom_title = strdup(rom->title);
    model->front = load_image(model, IMAGE_BOXART_FRONT);
    model->cartridge = load_image(model, IMAGE_GAMEPAK_FRONT);
    load_sides(model, with_scans);
    find_scans(model);
    find_label(model);
    make_room_for_scans(model);
    model->look.shell = cartridge_model_get_shell(rom->game_code);

    const char *file = menu->load.rom_path ? path_last_get(menu->load.rom_path) : "";
    model->title = strdup(rom->metadata.name[0] ? rom->metadata.name : file);
    const char *blurb = rom->metadata.hook[0] ? rom->metadata.hook : rom->metadata.short_desc;
    model->blurb = strdup(blurb[0] ? blurb : rom->metadata.long_desc);
    char genre[BACK_CHARS + 1];
    rom_metadata_format_list(genre, sizeof(genre), rom->metadata.genre);
    if (asprintf(&model->facts, "%s%s%s", rom->metadata.author, rom->metadata.author[0] && genre[0] ? "\n" : "", genre) < 0) {
        model->facts = NULL;
    }
    return model;
}

game_model_t *game_model_create_disk (menu_t *menu, const disk_info_t *disk, const char *title, const char *description, bool with_scans) {
    static const char *regions[] = { [DISK_REGION_DEVELOPMENT] = "DEV", [DISK_REGION_JAPANESE] = "JPN", [DISK_REGION_USA] = "USA" };
    game_model_t *model = calloc(1, sizeof(*model));
    if (!model) {
        return NULL;
    }
    model->color = gray;
    model->is_disk = true;
    model->disk_look.shell = disk_model_get_shell(disk->region == DISK_REGION_DEVELOPMENT);
    if (disk->id[0]) {
        model->storage_prefix = menu->storage_prefix;
        memcpy(model->game_code, disk->id, sizeof(model->game_code));
        model->front = load_image(model, IMAGE_BOXART_FRONT);
        load_sides(model, with_scans);
        find_scans(model);
        make_room_for_scans(model);
        snprintf(model->code, sizeof(model->code), "%.4s-%s", disk->id, regions[disk->region]);
    }
    model->title = copy_text(title);
    model->blurb = copy_text(description);
    model->facts = copy_text(model->code);
    model->label = surface_alloc(FMT_RGBA16, LABEL_WIDTH, LABEL_HEIGHT);
    model->strip = surface_alloc(FMT_RGBA16, STRIP_WIDTH, STRIP_HEIGHT);
    return model;
}

static void free_surfaces (void *arg) {
    game_model_t *model = arg;
    surface_free(&model->back_text);
    surface_free(&model->spine);
    surface_free(&model->label);
    surface_free(&model->strip);
    free(model);
}

void game_model_free (game_model_t *model) {
    if (!model) {
        return;
    }
    ui_components_boxart_free(model->front);
    ui_components_boxart_free(model->cartridge);
    for (int i = 0; i < SIDE_COUNT; i++) {
        ui_components_boxart_free(model->sides[i]);
    }
    ui_components_boxart_free(model->second_try);
    if (model->lent.buffer) {
        canvas_return_background(model->lent);
    }
    free(model->scans);
    free(model->label_scan);
    free(model->rom_title);
    free(model->title);
    free(model->facts);
    free(model->blurb);
    // The last frame may still draw them.
    rdpq_call_deferred(free_surfaces, model);
}

/** The average of the colorful parts, not too dark or bright. */
static color_t find_color (const surface_t *image) {
    float sum[3] = { 1.0f, 1.0f, 1.0f };
    for (int y = 2; y < image->height; y += 4) {
        const uint16_t *line = (uint16_t *)(image->buffer + (y * image->stride));
        for (int x = 2; x < image->width; x += 4) {
            color_t c = color_from_packed16(line[x]);
            int high = MAX(c.r, MAX(c.g, c.b)), low = MIN(c.r, MIN(c.g, c.b));
            float weight = (high - low) * (high - low);
            sum[0] += c.r * weight;
            sum[1] += c.g * weight;
            sum[2] += c.b * weight;
        }
    }
    float high = MAX(sum[0], MAX(sum[1], sum[2])), low = MIN(sum[0], MIN(sum[1], sum[2]));
    // Mixed colors average to brown. Stretching the difference brings the strongest one back.
    float range = high - low;
    if (range < high * 0.08f) {
        return gray;
    }
    #define CHANNEL(i) (uint8_t)(58.0f + (132.0f * (sum[i] - low) / range))
    return RGBA32(CHANNEL(0), CHANNEL(1), CHANNEL(2), 0xFF);
    #undef CHANNEL
}

static color_t find_average (const surface_t *image, int x0, int y0, int x1, int y1) {
    int sum[3] = { 0 }, count = 0;
    for (int y = y0; y < y1; y++) {
        const uint16_t *line = (uint16_t *)(image->buffer + (y * image->stride));
        for (int x = x0; x < x1; x++, count++) {
            color_t c = color_from_packed16(line[x]);
            sum[0] += c.r;
            sum[1] += c.g;
            sum[2] += c.b;
        }
    }
    count = MAX(count, 1);
    return RGBA32(sum[0] / count, sum[1] / count, sum[2] / count, 0xFF);
}

/** A side continues with the color of the edge of the front. The outermost pixels are often not clean. */
static void find_edges (game_model_t *model, const surface_t *image, int bar) {
    int right = image->width - 2, top = bar + 2, bottom = image->height - bar - 2;
    model->edges[SIDE_LEFT] = find_average(image, 2, top, 5, bottom);
    model->edges[SIDE_RIGHT] = find_average(image, right - 3, top, right, bottom);
    model->edges[SIDE_TOP] = find_average(image, 2, top, right, top + 3);
    model->edges[SIDE_BOTTOM] = find_average(image, 2, bottom - 3, right, bottom);
}

/** Small images often have black bars above and below, to make them square. Those of a strip, as the top of a box, are the largest. */
static int find_bars (const surface_t *image, bool is_strip) {
    bool dark = image->width == image->height;
    int bar = dark ? -1 : 0, most = is_strip ? image->height * 9 / 20 : image->height / 4;
    while (dark && ++bar < most) {
        const uint16_t *first = (uint16_t *)(image->buffer + (bar * image->stride));
        const uint16_t *last = (uint16_t *)(image->buffer + ((image->height - 1 - bar) * image->stride));
        for (int x = 0; x < image->width && dark; x += 3) {
            color_t a = color_from_packed16(first[x]), b = color_from_packed16(last[x]);
            dark = MAX(a.r, MAX(a.g, a.b)) < 40 && MAX(b.r, MAX(b.g, b.b)) < 40;
        }
    }
    return bar < most ? bar : 0;    // Or the image itself is black
}

static const surface_t *get_image (const component_boxart_t *image) {
    return image ? image->image : NULL;
}

static float get_ratio (game_model_t *model) {
    const surface_t *front = get_image(model->front);
    front = front ? front : get_image(model->sides[SIDE_FRONT]);
    front = front ? front : get_image(model->sides[SIDE_BACK]);
    if (model->ratio == 0.0f && front) {
        model->ratio = (float)front->width / (front->height - (2 * find_bars(front, false)));
        model->drawn = false;   // The spine is different on a high box
    }
    return model->ratio > 0.0f ? model->ratio : 1.41f;
}

static color_t mix (color_t c, float amount) {
    return RGBA32((int)(c.r * amount), (int)(c.g * amount), (int)(c.b * amount), 0xFF);
}

static void draw_wrapped (const char *text, int style, int x, int y, int width, int height, rdpq_align_t align, rdpq_valign_t valign, rdpq_textwrap_t wrap) {
    if (text && text[0]) {
        char *escaped = ui_components_text_escape(text);
        text = escaped ? escaped : text;
        rdpq_set_mode_standard();       // See render() in canvas.c
        rdpq_text_printn(&(rdpq_textparms_t) {
            .style_id = style, .width = width, .height = height, .align = align, .valign = valign, .wrap = wrap,
        }, FNT_DEFAULT, x, y, text, strlen(text));
        free(escaped);
    }
}

static void draw_text (const char *text, int style, int x, int y, int width, int height, rdpq_align_t align, rdpq_valign_t valign) {
    draw_wrapped(text, style, x, y, width, height, align, valign, WRAP_WORD);
}

/** The picture of the box, or black print on a light label with a mark as the real ones have. */
static void draw_disk_labels (game_model_t *model) {
    const color_t black = RGBA32(0x14, 0x14, 0x18, 0xFF);
    const surface_t *front = model->front ? model->front->image : NULL;
    if (model->label.buffer) {
        rdpq_attach(&model->label, NULL);
    }
    if (model->label.buffer && front) {
        // Boxes are higher than the label. Their name is mostly above the middle.
        int height = MIN(front->height, front->width * LABEL_HEIGHT / LABEL_WIDTH);
        rdpq_set_mode_standard();
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_tex_blit(front, 0, 0, &(rdpq_blitparms_t) {
            .t0 = (front->height - height) * 35 / 100, .height = height,
            .scale_x = (float)LABEL_WIDTH / front->width, .scale_y = (float)LABEL_HEIGHT / height,
        });
    } else if (model->label.buffer) {
        const int row = LABEL_HEIGHT - 26;
        rdpq_clear(paper);
        rdpq_set_mode_fill(black);
        rdpq_fill_rectangle(LABEL_WIDTH - 54, row, LABEL_WIDTH - 8, row + 20);
        draw_text(model->title, STL_INK, 4, 8, LABEL_WIDTH - 8, row - 10, ALIGN_CENTER, VALIGN_CENTER);
        draw_text(model->code, STL_INK, 8, row, LABEL_WIDTH - 66, 20, ALIGN_LEFT, VALIGN_CENTER);
        draw_text("64DD", STL_DEFAULT, LABEL_WIDTH - 54, row, 46, 20, ALIGN_CENTER, VALIGN_CENTER);
    }
    if (model->label.buffer) {
        disk_model_cut_label(LABEL_WIDTH, LABEL_HEIGHT, model->disk_look.shell);
        rdpq_detach();
        model->disk_look.label = &model->label;
    }
    if (model->strip.buffer) {
        rdpq_attach(&model->strip, NULL);
        rdpq_clear(paper);
        rdpq_set_mode_fill(black);
        rdpq_fill_rectangle(0, 0, STRIP_MARK, STRIP_HEIGHT);
        draw_text("64DD", STL_DEFAULT, 0, 0, STRIP_MARK, STRIP_HEIGHT, ALIGN_CENTER, VALIGN_CENTER);
        draw_wrapped(model->title, STL_INK, STRIP_MARK + 6, 0, STRIP_WIDTH - STRIP_MARK - 10, STRIP_HEIGHT, ALIGN_LEFT, VALIGN_CENTER, WRAP_ELLIPSES);
        rdpq_detach();
        model->disk_look.edge = &model->strip;
    }
}

/** As on the real boxes: the title, and a corner in the color of the strip on the front with the logo on white. */
static void draw_spine (game_model_t *model) {
    const surface_t *front = model->front ? model->front->image : NULL;
    bool is_wide = get_ratio(model) > 1.0f;
    int mark = is_wide ? SPINE_WIDTH - SPINE_MARK : 0;
    rdpq_attach(&model->spine, NULL);
    rdpq_clear(is_wide ? mix(model->color, 0.75f) : paper);
    draw_text(model->title, is_wide ? STL_DEFAULT : STL_INK, is_wide ? 8 : SPINE_MARK + 8, 0,
        SPINE_WIDTH - (front ? SPINE_MARK : 0) - 16, SPINE_HEIGHT, ALIGN_CENTER, VALIGN_CENTER);
    if (front) {
        rdpq_set_mode_fill(is_wide ? model->edges[SIDE_RIGHT] : model->color);
        rdpq_fill_rectangle(mark, 0, mark + SPINE_MARK, SPINE_HEIGHT);
        rdpq_set_mode_fill(paper);
        rdpq_fill_rectangle(mark + 5, 7, mark + SPINE_MARK - 5, SPINE_HEIGHT - 7);
        draw_text("64", STL_INK, mark + 5, 7, SPINE_MARK - 10, SPINE_HEIGHT - 14, ALIGN_CENTER, VALIGN_CENTER);
    }
    rdpq_detach();
}

/** Draws a side that has no image. Tried again later if there is no memory. */
static void add_drawing (game_model_t *model, surface_t *drawing, int width, int height) {
    if (!drawing->buffer) {
        *drawing = surface_alloc(FMT_RGBA16, width, height);
        model->drawn = model->drawn && !drawing->buffer;
    }
}

/** A large image needs much memory, and any image can have a read error. Nothing loads after the last call, so what isn't there is drawn. */
static void replace_missing_images (game_model_t *model, bool is_last) {
    for (int i = 0; i < SIDE_COUNT; i++) {
        component_boxart_t *side = model->sides[i];
        if (side && !side->image && (!side->loading || is_last)) {
            if (side->is_scan && side->try_again) {
                model->missed[i] = get_scan_size(side);
            }
            model->sides[i] = side->is_scan && i != SIDE_FRONT && !is_last ? load_image(model, small_images[i]) : NULL;
            ui_components_boxart_free(side);
        }
    }
    if (!model->sides[SIDE_BACK]) {
        add_drawing(model, &model->back_text, BACK_WIDTH, BACK_HEIGHT);
    }
    if (model->front && model->front->loading) {
        return;     // The shape is not known yet
    }
    bool is_wide = get_ratio(model) > 1.0f;
    bool has_title = is_wide ? model->sides[SIDE_TOP] != NULL : model->sides[SIDE_LEFT] || model->sides[SIDE_RIGHT];
    bool has_front = get_image(model->front) || model->sides[SIDE_FRONT];
    if (!has_title || !has_front) {
        add_drawing(model, &model->spine, SPINE_WIDTH, SPINE_HEIGHT);
    }
}

/** Something may have freed memory since the box opened. One image at a time. */
static void try_missed_again (game_model_t *model) {
    component_boxart_t *image = model->second_try;
    if (image && !image->loading) {
        side_t side = model->second_side;
        if (image->image) {
            ui_components_boxart_free(model->sides[side]);
            model->sides[side] = image;
        } else {
            model->missed[side] = image->try_again ? get_scan_size(image) : 0;
            ui_components_boxart_free(image);
        }
        model->second_try = NULL;
        model->tried_at = TICKS_READ();
    }
    if (model->in_start_scene || model->second_try || model->second_tries == SECOND_TRIES_MAX || (uint32_t)TICKS_SINCE(model->tried_at) < (uint32_t)TICKS_FROM_MS(500)) {
        return;
    }
    model->tried_at = TICKS_READ();
    for (int i = 0; i < SIDE_COUNT; i++) {
        if (model->missed[i] && (model->places[i] || ui_components_boxart_has_room_for_scan(model->missed[i]))) {
            model->missed[i] = 0;
            model->second_tries++;
            model->second_side = i;
            model->second_try = load_image(model, large_images[i]);
            if (is_scan(model->second_try) && model->places[i]) {
                use_place(model, i, model->second_try);
            } else if (is_scan(model->second_try)) {
                ui_components_boxart_reserve(model->second_try);
            }
            return;
        }
    }
}

void game_model_load_images (game_model_t *model) {
    uint32_t start = TICKS_READ();
    while (((model->front && model->front->loading) || (model->cartridge && model->cartridge->loading)) &&
        TICKS_SINCE(start) < TICKS_FROM_MS(60)) {
        ui_components_boxart_poll();
        png_decoder_poll();
    }
    // The start scene has no memory to spare for more large images, and counts what is free after this.
    ui_components_boxart_free(model->second_try);
    model->second_try = NULL;
    model->in_start_scene = true;
    replace_missing_images(model, true);
}

bool game_model_drop_scans (game_model_t *model) {
    bool dropped = model->second_try || model->lent.buffer;
    ui_components_boxart_free(model->second_try);       // It may still load into the memory that goes back
    model->second_try = NULL;
    for (int i = 0; i < SIDE_COUNT; i++) {
        component_boxart_t *side = model->sides[i];
        if (side && side->is_scan) {
            model->sides[i] = NULL;     // Nothing loads the small one during the start, so it is drawn
            ui_components_boxart_free(side);
            dropped = true;
        }
    }
    if (dropped) {
        rspq_wait();
        if (model->lent.buffer) {
            surface_free(&model->lent);
            memset(model->places, 0, sizeof(model->places));
            canvas_return_background(model->lent);      // Empty: the scene gets the memory
        }
        game_model_load_images(model);
    }
    return dropped;
}

void game_model_prepare (game_model_t *model) {
    replace_missing_images(model, false);
    try_missed_again(model);
    if (!model->has_color && model->front && model->front->image) {
        model->color = find_color(model->front->image);
        find_edges(model, model->front->image, find_bars(model->front->image, false));
        model->has_color = true;
        model->drawn = false;
    }
    if (!model->look.scan && model->cartridge && model->cartridge->image && cartridge_model_is_scan(model->cartridge->image)) {
        model->look.scan = model->cartridge->image;
        model->look.shell = cartridge_model_find_shell(model->look.scan);
    }
    model->look.cover = model->front ? model->front->image : NULL;
    if (model->drawn) {
        return;
    }
    model->drawn = true;
    draw_disk_labels(model);
    if (model->spine.buffer) {
        draw_spine(model);
    }
    if (model->back_text.buffer) {
        rdpq_attach(&model->back_text, NULL);
        rdpq_clear(mix(model->color, 0.45f));
        rdpq_set_mode_fill(mix(model->color, 0.95f));
        rdpq_fill_rectangle(0, 0, BACK_WIDTH, 48);
        draw_text(model->title, STL_DEFAULT, 10, 0, BACK_WIDTH - 20, 48, ALIGN_LEFT, VALIGN_CENTER);
        draw_text(model->blurb, STL_DEFAULT, 10, 56, BACK_WIDTH - 20, 118, ALIGN_LEFT, VALIGN_TOP);
        draw_text(model->facts, STL_YELLOW, 10, 176, BACK_WIDTH - 20, 44, ALIGN_LEFT, VALIGN_BOTTOM);
        rdpq_detach();
    }
}

game_model_kind_t game_model_get_content (const game_model_t *model) {
    return model->is_disk ? GAME_MODEL_DISK : GAME_MODEL_CARTRIDGE;
}

color_t game_model_get_color (const game_model_t *model) {
    return model->color;
}

void game_model_get_box_size (game_model_t *model, float *width, float *height) {
    float ratio = get_ratio(model);
    *height = sqrtf(BOX_AREA / ratio);
    *width = *height * ratio;
}

/** Games without a cover have their name on the front. */
static void draw_title (const game_model_t *model, const pose_t *pose, float x, float z) {
    if (model->spine.buffer) {
        float y = x * SPINE_HEIGHT / SPINE_WIDTH;
        scene3d_image(pose, (vec3_t[]) { { -x, y, z }, { x, y, z }, { -x, -y, z } }, (vec3_t) { 0, 0, 1 },
            &model->spine, 0, 0, SPINE_WIDTH, SPINE_HEIGHT);
    }
}

/** The side to take the image from when this one has none. */
static side_t get_opposite (side_t side) {
    switch (side) {
        case SIDE_LEFT: return SIDE_RIGHT;
        case SIDE_RIGHT: return SIDE_LEFT;
        case SIDE_BOTTOM: return SIDE_TOP;
        default: return side;
    }
}

static const surface_t *get_side (const game_model_t *model, side_t side, bool is_wide) {
    const component_boxart_t *own = model->sides[side];
    const surface_t *scan = get_image(own ? own : model->sides[get_opposite(side)]);
    if (scan) {
        return scan;
    }
    switch (side) {
        case SIDE_FRONT: return get_image(model->front);
        case SIDE_BACK: return model->back_text.buffer ? &model->back_text : NULL;
        case SIDE_TOP: return is_wide && model->spine.buffer ? &model->spine : NULL;
        case SIDE_LEFT:
        case SIDE_RIGHT: return !is_wide && model->spine.buffer ? &model->spine : NULL;
        default: return NULL;
    }
}

/** Half of it, from the center to the corner. */
static vec3_t get_size (game_model_t *model) {
    float width, height;
    game_model_get_box_size(model, &width, &height);
    return (vec3_t) { width / 2, height / 2, BOX_DEPTH / 2 };
}

/** Where its image is: top left, top right, bottom left, bottom right. */
static void get_corners (const game_model_t *model, side_t side, vec3_t size, vec3_t c[4]) {
    for (int i = 0; i < 3; i++) {
        vec3_t corner = shapes[side].corners[i];
        c[i] = (vec3_t) { corner.x * size.x, corner.y * size.y, corner.z * size.z };
    }
    c[3] = (vec3_t) { c[1].x + c[2].x - c[0].x, c[1].y + c[2].y - c[0].y, c[1].z + c[2].z - c[0].z };
    if ((side == SIDE_LEFT || side == SIDE_RIGHT) && !model->sides[side] && get_image(model->sides[get_opposite(side)])) {
        // The left side starts at the top of the box, and the right one at the bottom. Turned, the image is upright on both.
        vec3_t first = c[0], second = c[1];
        c[0] = c[3];
        c[3] = first;
        c[1] = c[2];
        c[2] = second;
    }
}

static int get_bar (game_model_t *model, side_t side, const surface_t *image) {
    if (model->measured[side] != image) {
        model->measured[side] = image;
        model->bars[side] = find_bars(image, side >= SIDE_TOP);
    }
    return model->bars[side];
}

static void draw_box (game_model_t *model, const pose_t *pose) {
    vec3_t size = get_size(model);
    vec3_t corners[SIDE_COUNT][4];
    const surface_t *images[SIDE_COUNT];
    for (int i = 0; i < SIDE_COUNT; i++) {
        images[i] = get_side(model, i, size.x > size.y);
        get_corners(model, i, size, corners[i]);
    }

    scene3d_begin_plain();
    for (int i = 0; i < SIDE_COUNT; i++) {
        if (!images[i]) {
            const vec3_t *c = corners[i];
            bool has_edge = model->has_color && i >= SIDE_TOP;
            scene3d_polygon(pose, (vec3_t[]) { c[0], c[2], c[3], c[1] }, 4, shapes[i].normal, has_edge ? model->edges[i] : mix(model->color, 0.75f));
        }
    }
    scene3d_begin_images();
    for (int i = 0; i < SIDE_COUNT; i++) {
        if (images[i]) {
            int bar = get_bar(model, i, images[i]);
            scene3d_image(pose, corners[i], shapes[i].normal, images[i], 0, bar, images[i]->width, images[i]->height - bar);
        }
    }
    if (!images[SIDE_FRONT]) {
        draw_title(model, pose, size.x, size.z);
    }
}

void game_model_set_reading_light (float amount) {
    reading_light = amount;
}

void game_model_set_label_covered (bool covered) {
    is_label_covered = covered;
}

bool game_model_has_box_art (const game_model_t *model) {
    return model->front || model->scans;
}

const char *game_model_get_scans (const game_model_t *model, bool *has_front) {
    *has_front = model->has_front_scan;
    return model->scans;
}

const char *game_model_get_label (const game_model_t *model) {
    return model->label_scan;
}

/** Straight in front, and nothing to turn to. */
static game_model_side_t get_front (float width, float height, float depth) {
    return (game_model_side_t) {
        .right = { 1, 0, 0 }, .down = { 0, -1, 0 }, .normal = { 0, 0, 1 }, .width = width, .height = height,
        .whole_width = width, .whole_height = height, .distance = depth / 2,
    };
}

static game_model_side_t get_label (void) {
    game_model_side_t side = get_front(CARTRIDGE_WIDTH * CARTRIDGE_SCALE, CARTRIDGE_HEIGHT * CARTRIDGE_SCALE, CARTRIDGE_DEPTH * CARTRIDGE_SCALE);
    side.width = CARTRIDGE_LABEL_WIDTH * CARTRIDGE_SCALE;
    side.height = CARTRIDGE_LABEL_HEIGHT * CARTRIDGE_SCALE;
    side.up = (CARTRIDGE_LABEL_MIDDLE - (CARTRIDGE_HEIGHT / 2)) * CARTRIDGE_SCALE;
    side.border_x = CARTRIDGE_LABEL_BORDER_X * CARTRIDGE_SCALE;
    side.border_y = CARTRIDGE_LABEL_BORDER_Y * CARTRIDGE_SCALE;
    side.corner_x = CARTRIDGE_LABEL_CORNER_X * CARTRIDGE_SCALE;
    side.corner_y = CARTRIDGE_LABEL_CORNER_Y * CARTRIDGE_SCALE;
    return side;
}

static float length_of (vec3_t a) {
    return fabsf(a.x) + fabsf(a.y) + fabsf(a.z);    // Along one axis
}

bool game_model_get_side (game_model_t *model, game_model_kind_t kind, game_model_place_t place, game_model_side_t *found) {
    static const side_t sides[] = {
        [GAME_MODEL_FRONT] = SIDE_FRONT, [GAME_MODEL_RIGHT] = SIDE_RIGHT, [GAME_MODEL_BACK] = SIDE_BACK,
        [GAME_MODEL_LEFT] = SIDE_LEFT, [GAME_MODEL_TOP] = SIDE_TOP,
    };
    if (kind != GAME_MODEL_BOX) {
        *found = kind == GAME_MODEL_DISK ? get_front(DISK_WIDTH * DISK_SCALE, DISK_LENGTH * DISK_SCALE, DISK_THICKNESS * DISK_SCALE)
            : get_label();
        return place == GAME_MODEL_FRONT;
    }
    side_t side = sides[place];
    vec3_t size = get_size(model), c[4];
    const surface_t *image = get_side(model, side, size.x > size.y);
    if (side != SIDE_FRONT && (!image || image == &model->spine || (side == SIDE_RIGHT && image == get_image(model->sides[SIDE_LEFT])))) {
        return false;
    }
    get_corners(model, side, size, c);
    vec3_t right = { c[1].x - c[0].x, c[1].y - c[0].y, c[1].z - c[0].z }, down = { c[2].x - c[0].x, c[2].y - c[0].y, c[2].z - c[0].z };
    vec3_t normal = shapes[side].normal;
    float width = length_of(right), height = length_of(down);
    *found = (game_model_side_t) {
        .right = { right.x / width, right.y / width, right.z / width }, .down = { down.x / height, down.y / height, down.z / height },
        .normal = normal, .width = width, .height = height, .whole_width = width, .whole_height = height,
        .distance = fabsf((normal.x * size.x) + (normal.y * size.y) + (normal.z * size.z)),
        .image = image, .bar = image ? get_bar(model, side, image) : 0,
    };
    return true;
}

/** The middle of the cartridge is at the position. */
static pose_t get_cartridge_pose (const pose_t *pose) {
    pose_t real_size = *pose;
    real_size.scale *= CARTRIDGE_SCALE;
    vec3_t *p = &real_size.position;
    p->x -= pose->rotation[0][1] * CARTRIDGE_HEIGHT / 2 * real_size.scale;
    p->y -= pose->rotation[1][1] * CARTRIDGE_HEIGHT / 2 * real_size.scale;
    p->z -= pose->rotation[2][1] * CARTRIDGE_HEIGHT / 2 * real_size.scale;
    return real_size;
}

const surface_t *game_model_get_label_image (const game_model_t *model) {
    return model->look.scan ? model->look.scan : model->look.cover;
}

bool game_model_get_covered (game_model_t *model, game_model_kind_t kind, const pose_t *pose, area_t *covered) {
    float side = pose->rotation[2][2] > 0.0f ? 1.0f : -1.0f;
    if (kind == GAME_MODEL_BOX) {
        vec3_t size = get_size(model);
        return scene3d_get_covered(pose, size.x, -size.y, size.y, size.z * side, covered);
    }
    pose_t real_size = get_cartridge_pose(pose);
    return kind == GAME_MODEL_CARTRIDGE && scene3d_get_covered(&real_size, CARTRIDGE_FLAT_X, 0.0f, CARTRIDGE_FLAT_TOP, CARTRIDGE_FLAT_Z * side, covered);
}

void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose) {
    if (kind == GAME_MODEL_BOX) {
        material_t light = scene3d_glossy;
        light.ambient += (1.0f - light.ambient) * reading_light;
        light.diffuse *= 1.0f - reading_light;
        light.shine *= 1.0f - reading_light;
        scene3d_set_material(&light);
        draw_box(model, pose);
    } else if (kind == GAME_MODEL_DISK) {
        pose_t real_size = *pose;
        real_size.scale *= DISK_SCALE;
        disk_model_draw(&real_size, &model->disk_look);
    } else {
        pose_t real_size = get_cartridge_pose(pose);
        model->look.reading_light = reading_light;
        model->look.is_label_covered = is_label_covered;
        cartridge_model_draw(&real_size, &model->look);
    }
}
