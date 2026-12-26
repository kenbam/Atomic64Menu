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

#include "cartridge_model.h"
#include "disk_model.h"
#include "fonts.h"
#include "game_model.h"
#include "png_decoder.h"
#include "ui_components.h"
#include "utils/utils.h"

#define BOX_DEPTH       (0.26f)
#define BOX_AREA        (1.72f)     // Width times height, so boxes of any shape look equally large

#define BACK_WIDTH      (316)
#define BACK_HEIGHT     (224)
#define SPINE_WIDTH     (316)
#define SPINE_HEIGHT    (48)
#define LABEL_WIDTH     (160)       // Of a disk, with the shape of the real one
#define LABEL_HEIGHT    (88)
#define STRIP_WIDTH     (200)
#define STRIP_HEIGHT    (26)
#define STRIP_MARK      (46)        // The black part of the strip

struct game_model {
    component_boxart_t *front;
    component_boxart_t *back;
    component_boxart_t *cartridge;  // A scan of the front
    int back_top, back_bottom;      // The part of the back without black bars, 0 until it is known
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

static const color_t gray = RGBA32(0x70, 0x72, 0x78, 0xFF);


bool game_model_is_enabled (const menu_t *menu) {
    return menu->settings.objects_3d_enabled && is_memory_expanded();
}

static void make_surfaces (game_model_t *model) {
    model->spine = surface_alloc(FMT_RGBA16, SPINE_WIDTH, SPINE_HEIGHT);
    if (!model->back) {
        model->back_text = surface_alloc(FMT_RGBA16, BACK_WIDTH, BACK_HEIGHT);
    }
}

static char *copy_text (const char *text) {
    return text[0] ? strdup(text) : NULL;
}

game_model_t *game_model_create (menu_t *menu) {
    game_model_t *model = calloc(1, sizeof(*model));
    if (!model) {
        return NULL;
    }
    const rom_info_t *rom = &menu->load.rom_info;
    model->color = gray;
    model->front = ui_components_boxart_init(menu->storage_prefix, rom->check_code, rom->game_code, rom->title, IMAGE_BOXART_FRONT);
    // They are loaded in this order, and the back is needed last.
    model->cartridge = ui_components_boxart_init(menu->storage_prefix, rom->check_code, rom->game_code, rom->title, IMAGE_GAMEPAK_FRONT);
    model->back = ui_components_boxart_init(menu->storage_prefix, rom->check_code, rom->game_code, rom->title, IMAGE_BOXART_BACK);
    model->look.shell = cartridge_model_get_shell(rom->game_code);

    const char *file = menu->load.rom_path ? path_last_get(menu->load.rom_path) : "";
    model->title = strdup(rom->metadata.name[0] ? rom->metadata.name : file);
    const char *blurb = rom->metadata.hook[0] ? rom->metadata.hook : rom->metadata.short_desc;
    model->blurb = strdup(blurb[0] ? blurb : rom->metadata.long_desc);
    if (asprintf(&model->facts, "%s%s%s", rom->metadata.author, rom->metadata.author[0] && rom->metadata.genre[0] ? "\n" : "",
        rom->metadata.genre) < 0) {
        model->facts = NULL;
    }
    make_surfaces(model);
    return model;
}

game_model_t *game_model_create_disk (menu_t *menu, const disk_info_t *disk, const char *title, const char *description) {
    static const char *regions[] = { [DISK_REGION_DEVELOPMENT] = "DEV", [DISK_REGION_JAPANESE] = "JPN", [DISK_REGION_USA] = "USA" };
    game_model_t *model = calloc(1, sizeof(*model));
    if (!model) {
        return NULL;
    }
    model->color = gray;
    model->is_disk = true;
    model->disk_look.shell = disk_model_get_shell(disk->region == DISK_REGION_DEVELOPMENT);
    if (disk->id[0]) {
        model->front = ui_components_boxart_init(menu->storage_prefix, 0, disk->id, NULL, IMAGE_BOXART_FRONT);
        model->back = ui_components_boxart_init(menu->storage_prefix, 0, disk->id, NULL, IMAGE_BOXART_BACK);
        snprintf(model->code, sizeof(model->code), "%.4s-%s", disk->id, regions[disk->region]);
    }
    model->title = copy_text(title);
    model->blurb = copy_text(description);
    model->facts = copy_text(model->code);
    model->label = surface_alloc(FMT_RGBA16, LABEL_WIDTH, LABEL_HEIGHT);
    model->strip = surface_alloc(FMT_RGBA16, STRIP_WIDTH, STRIP_HEIGHT);
    make_surfaces(model);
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
    ui_components_boxart_free(model->back);
    ui_components_boxart_free(model->cartridge);
    free(model->title);
    free(model->facts);
    free(model->blurb);
    // The last frame may still draw them.
    rdpq_call_deferred(free_surfaces, model);
}

void game_model_load_images (game_model_t *model) {
    uint32_t start = TICKS_READ();
    while (((model->front && model->front->loading) || (model->cartridge && model->cartridge->loading)) &&
        TICKS_SINCE(start) < TICKS_FROM_MS(60)) {
        ui_components_boxart_poll();
        png_decoder_poll();
    }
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

/** Scans of the back often have black bars above and below. */
static void find_picture (const surface_t *image, int *top, int *bottom) {
    bool dark = true;
    int bar = -1;
    while (dark && ++bar < image->height / 4) {
        const uint16_t *first = (uint16_t *)(image->buffer + (bar * image->stride));
        const uint16_t *last = (uint16_t *)(image->buffer + ((image->height - 1 - bar) * image->stride));
        for (int x = 0; x < image->width && dark; x += 3) {
            color_t a = color_from_packed16(first[x]), b = color_from_packed16(last[x]);
            dark = MAX(a.r, MAX(a.g, a.b)) < 40 && MAX(b.r, MAX(b.g, b.b)) < 40;
        }
    }
    *top = MAX(bar, 0);
    *bottom = image->height - *top;
}

static color_t mix (color_t c, float amount) {
    return RGBA32((int)(c.r * amount), (int)(c.g * amount), (int)(c.b * amount), 0xFF);
}

static void draw_wrapped (const char *text, int style, int x, int y, int width, int height, rdpq_align_t align, rdpq_valign_t valign, rdpq_textwrap_t wrap) {
    if (text && text[0]) {
        char *escaped = ui_components_text_escape(text);
        text = escaped ? escaped : text;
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
    const color_t paper = RGBA32(0xE8, 0xE8, 0xE2, 0xFF), black = RGBA32(0x14, 0x14, 0x18, 0xFF);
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

void game_model_prepare (game_model_t *model) {
    if (!model->has_color && model->front && model->front->image) {
        model->color = find_color(model->front->image);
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
        rdpq_attach(&model->spine, NULL);
        rdpq_clear(mix(model->color, 0.75f));
        draw_text(model->title, STL_DEFAULT, 6, 0, SPINE_WIDTH - 12, SPINE_HEIGHT, ALIGN_CENTER, VALIGN_CENTER);
        rdpq_detach();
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

void game_model_get_box_size (const game_model_t *model, float *width, float *height) {
    const surface_t *front = model->front ? model->front->image : NULL;
    float ratio = front ? (float)front->width / front->height : 1.41f;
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

static void draw_box (game_model_t *model, const pose_t *pose) {
    const surface_t *front = model->front ? model->front->image : NULL;
    const surface_t *back = model->back ? model->back->image : model->back_text.buffer ? &model->back_text : NULL;
    float x, y, z = BOX_DEPTH / 2;
    game_model_get_box_size(model, &x, &y);
    x /= 2;
    y /= 2;
    color_t side = mix(model->color, 0.75f);

    scene3d_begin_plain();
    scene3d_polygon(pose, (vec3_t[]) { { x, -y, z }, { x, -y, -z }, { x, y, -z }, { x, y, z } }, 4, (vec3_t) { 1, 0, 0 }, side);
    scene3d_polygon(pose, (vec3_t[]) { { -x, -y, -z }, { -x, -y, z }, { -x, y, z }, { -x, y, -z } }, 4, (vec3_t) { -1, 0, 0 }, side);
    scene3d_polygon(pose, (vec3_t[]) { { -x, -y, -z }, { x, -y, -z }, { x, -y, z }, { -x, -y, z } }, 4, (vec3_t) { 0, -1, 0 }, side);
    if (!model->spine.buffer) {
        scene3d_polygon(pose, (vec3_t[]) { { -x, y, z }, { x, y, z }, { x, y, -z }, { -x, y, -z } }, 4, (vec3_t) { 0, 1, 0 }, side);
    }
    if (!front) {
        scene3d_rectangle(pose, -x, -y, x, y, z, side);
    }
    if (!back) {
        scene3d_rectangle(pose, -x, -y, x, y, -z, side);
    }

    scene3d_begin_images();
    if (front) {
        scene3d_image(pose, (vec3_t[]) { { -x, y, z }, { x, y, z }, { -x, -y, z } }, (vec3_t) { 0, 0, 1 }, front, 0, 0, front->width, front->height);
    }
    if (!front) {
        draw_title(model, pose, x, z);
    }
    if (back) {
        if (model->back_bottom == 0) {
            find_picture(back, &model->back_top, &model->back_bottom);
        }
        scene3d_image(pose, (vec3_t[]) { { x, y, -z }, { -x, y, -z }, { x, -y, -z } }, (vec3_t) { 0, 0, -1 }, back, 0, model->back_top, back->width, model->back_bottom);
    }
    if (model->spine.buffer) {
        scene3d_image(pose, (vec3_t[]) { { -x, y, -z }, { x, y, -z }, { -x, y, z } }, (vec3_t) { 0, 1, 0 }, &model->spine, 0, 0, SPINE_WIDTH, SPINE_HEIGHT);
    }
}

void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose) {
    if (kind == GAME_MODEL_BOX) {
        scene3d_set_material(&scene3d_glossy);
        draw_box(model, pose);
    } else if (kind == GAME_MODEL_DISK) {
        pose_t real_size = *pose;
        real_size.scale *= DISK_SCALE;
        disk_model_draw(&real_size, &model->disk_look);
    } else {
        pose_t real_size = *pose;
        real_size.scale *= CARTRIDGE_SCALE;
        // The middle of the cartridge is at the position
        vec3_t *p = &real_size.position;
        p->x -= pose->rotation[0][1] * CARTRIDGE_HEIGHT / 2 * real_size.scale;
        p->y -= pose->rotation[1][1] * CARTRIDGE_HEIGHT / 2 * real_size.scale;
        p->z -= pose->rotation[2][1] * CARTRIDGE_HEIGHT / 2 * real_size.scale;
        cartridge_model_draw(&real_size, &model->look);
    }
}
