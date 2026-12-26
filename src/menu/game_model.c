/**
 * @file game_model.c
 * @brief The box and the cartridge of a game as 3D objects
 * @ingroup menu
 */

#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fonts.h"
#include "game_model.h"
#include "ui_components.h"
#include "utils/utils.h"

#define BOX_DEPTH       (0.26f)
#define BOX_AREA        (1.72f)     // Width times height, so boxes of any shape look equally large

#define CART_X          (0.74f)     // Half of the width
#define CART_Y          (CARTRIDGE_HEIGHT / 2)
#define CART_Z          (0.12f)
#define CART_BEVEL      (0.045f)
#define LABEL_X         (0.52f)
#define LABEL_TOP       (0.40f)
#define LABEL_BOTTOM    (-0.335f)

#define BACK_WIDTH      (316)
#define BACK_HEIGHT     (224)
#define SPINE_WIDTH     (316)
#define SPINE_HEIGHT    (48)

struct game_model {
    component_boxart_t *front;
    component_boxart_t *back;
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


game_model_t *game_model_create (menu_t *menu) {
    game_model_t *model = calloc(1, sizeof(*model));
    if (!model) {
        return NULL;
    }
    const rom_info_t *rom = &menu->load.rom_info;
    model->color = gray;
    model->front = ui_components_boxart_init(menu->storage_prefix, rom->check_code, rom->game_code, rom->title, IMAGE_BOXART_FRONT);
    model->back = ui_components_boxart_init(menu->storage_prefix, rom->check_code, rom->game_code, rom->title, IMAGE_BOXART_BACK);

    const char *file = menu->load.rom_path ? path_last_get(menu->load.rom_path) : "";
    model->title = strdup(rom->metadata.name[0] ? rom->metadata.name : file);
    const char *blurb = rom->metadata.hook[0] ? rom->metadata.hook : rom->metadata.short_desc;
    model->blurb = strdup(blurb[0] ? blurb : rom->metadata.long_desc);
    if (asprintf(&model->facts, "%s%s%s", rom->metadata.author, rom->metadata.author[0] && rom->metadata.genre[0] ? "\n" : "",
        rom->metadata.genre) < 0) {
        model->facts = NULL;
    }
    if (is_memory_expanded()) {
        model->spine = surface_alloc(FMT_RGBA16, SPINE_WIDTH, SPINE_HEIGHT);
        if (!model->back) {
            model->back_text = surface_alloc(FMT_RGBA16, BACK_WIDTH, BACK_HEIGHT);
        }
    }
    return model;
}

static void free_surfaces (void *arg) {
    game_model_t *model = arg;
    surface_free(&model->back_text);
    surface_free(&model->spine);
    free(model);
}

void game_model_free (game_model_t *model) {
    if (!model) {
        return;
    }
    ui_components_boxart_free(model->front);
    ui_components_boxart_free(model->back);
    free(model->title);
    free(model->facts);
    free(model->blurb);
    // The last frame may still draw them.
    rdpq_call_deferred(free_surfaces, model);
}

/** The average of the colorful parts, not too dark or bright for plastic. */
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

static void draw_text (const char *text, int style, int x, int y, int width, int height, rdpq_align_t align, rdpq_valign_t valign) {
    if (text && text[0]) {
        rdpq_text_printn(&(rdpq_textparms_t) {
            .style_id = style, .width = width, .height = height, .align = align, .valign = valign, .wrap = WRAP_WORD,
        }, FNT_DEFAULT, x, y, text, strlen(text));
    }
}

void game_model_prepare (game_model_t *model) {
    if (!model->has_color && model->front && model->front->image) {
        model->color = find_color(model->front->image);
        model->has_color = true;
        model->drawn = false;
    }
    if (model->drawn) {
        return;
    }
    model->drawn = true;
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

color_t game_model_get_color (const game_model_t *model) {
    return model->color;
}

void game_model_get_box_size (const game_model_t *model, float *width, float *height) {
    const surface_t *front = model->front ? model->front->image : NULL;
    float ratio = front ? (float)front->width / front->height : 1.41f;
    *height = sqrtf(BOX_AREA / ratio);
    *width = *height * ratio;
}

static void rectangle (const pose_t *pose, float x0, float y0, float x1, float y1, float z, color_t color) {
    // Seen from the front, or from the back when z is negative
    if (z > 0) {
        scene3d_polygon(pose, (vec3_t[]) { { x0, y0, z }, { x1, y0, z }, { x1, y1, z }, { x0, y1, z } }, 4, (vec3_t) { 0, 0, 1 }, color);
    } else {
        scene3d_polygon(pose, (vec3_t[]) { { x1, y0, z }, { x0, y0, z }, { x0, y1, z }, { x1, y1, z } }, 4, (vec3_t) { 0, 0, -1 }, color);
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
        rectangle(pose, -x, -y, x, y, z, side);
    }
    if (!back) {
        rectangle(pose, -x, -y, x, y, -z, side);
    }

    scene3d_begin_images();
    if (front) {
        scene3d_image(pose, (vec3_t[]) { { -x, y, z }, { x, y, z }, { -x, -y, z } }, (vec3_t) { 0, 0, 1 }, front, 0, 0, front->width, front->height);
    }
    if (back) {
        int top, bottom;
        find_picture(back, &top, &bottom);
        scene3d_image(pose, (vec3_t[]) { { x, y, -z }, { -x, y, -z }, { x, -y, -z } }, (vec3_t) { 0, 0, -1 }, back, 0, top, back->width, bottom);
    }
    if (model->spine.buffer) {
        scene3d_image(pose, (vec3_t[]) { { -x, y, -z }, { x, y, -z }, { -x, y, z } }, (vec3_t) { 0, 1, 0 }, &model->spine, 0, 0, SPINE_WIDTH, SPINE_HEIGHT);
    }
}

static void draw_cartridge (game_model_t *model, const pose_t *pose) {
    // The outline, counterclockwise from the bottom left. The front is a little smaller, for the slanted edge.
    static const float outline[][2] = {
        { -CART_X, -CART_Y }, { CART_X, -CART_Y }, { CART_X, 0.30f }, { CART_X - 0.05f, 0.43f },
        { CART_X - 0.17f, CART_Y }, { -CART_X + 0.17f, CART_Y }, { -CART_X + 0.05f, 0.43f }, { -CART_X, 0.30f },
    };
    const int count = sizeof(outline) / sizeof(outline[0]);
    const float side_z = CART_Z - CART_BEVEL;
    color_t color = model->color, dark = mix(color, 0.62f), black = RGBA32(0x14, 0x14, 0x16, 0xFF);
    vec3_t front[count], back[count];

    for (int i = 0; i < count; i++) {
        float x = outline[i][0] * (1.0f - (CART_BEVEL / CART_X)), y = outline[i][1];
        y = i < 2 ? y : y * (1.0f - (CART_BEVEL / CART_Y));
        front[i] = (vec3_t) { x, y, CART_Z };
        back[count - 1 - i] = (vec3_t) { x, y, -CART_Z };
    }

    scene3d_begin_plain();
    for (int i = 0; i < count; i++) {
        int next = (i + 1) % count;
        float ax = outline[i][0], ay = outline[i][1], bx = outline[next][0], by = outline[next][1];
        float length = sqrtf(((bx - ax) * (bx - ax)) + ((by - ay) * (by - ay)));
        vec3_t normal = { (by - ay) / length, (ax - bx) / length, 0 };
        vec3_t slant = { normal.x * 0.7f, normal.y * 0.7f, 0.714f };
        scene3d_polygon(pose, (vec3_t[]) { { ax, ay, side_z }, { ax, ay, -side_z }, { bx, by, -side_z }, { bx, by, side_z } }, 4, normal, i == 0 ? black : color);
        if (i == 0) {
            continue;   // Open at the bottom
        }
        vec3_t f0 = front[i], f1 = front[next], b0 = back[count - 1 - i], b1 = back[count - 1 - next];
        scene3d_polygon(pose, (vec3_t[]) { f0, { ax, ay, side_z }, { bx, by, side_z }, f1 }, 4, slant, color);
        slant.z = -slant.z;
        scene3d_polygon(pose, (vec3_t[]) { b1, { bx, by, -side_z }, { ax, ay, -side_z }, b0 }, 4, slant, color);
    }

    // Contacts
    const float gold_y = -CART_Y - 0.001f;
    for (int i = 0; i < 12; i++) {
        float x = -0.50f + (i * 0.0875f);
        scene3d_polygon(pose, (vec3_t[]) { { x, gold_y, -0.03f }, { x + 0.05f, gold_y, -0.03f }, { x + 0.05f, gold_y, 0.03f }, { x, gold_y, 0.03f } },
            4, (vec3_t) { 0, -1, 0 }, RGBA32(0xF0, 0xC0, 0x50, 0xFF));
    }

    scene3d_polygon(pose, front, count, (vec3_t) { 0, 0, 1 }, color);
    scene3d_polygon(pose, back, count, (vec3_t) { 0, 0, -1 }, color);

    // Grooves to hold it by, and a frame around the label
    const float over = CART_Z + 0.002f;
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 6; i++) {
            float y = -0.42f + (i * 0.115f);
            float x0 = side < 0 ? -0.665f : 0.575f;
            rectangle(pose, x0, y, x0 + 0.09f, y + 0.045f, over, dark);
        }
    }
    rectangle(pose, -LABEL_X - 0.02f, LABEL_BOTTOM - 0.02f, LABEL_X + 0.02f, LABEL_TOP + 0.02f, over, dark);

    // The back: a plate and two screws
    rectangle(pose, -0.42f, -0.20f, 0.42f, 0.30f, -over, dark);
    for (int side = -1; side <= 1; side += 2) {
        float x = side * 0.56f;
        rectangle(pose, x - 0.035f, -0.035f, x + 0.035f, 0.035f, -over, black);
        rectangle(pose, x - 0.02f, -0.02f, x + 0.02f, 0.02f, -over, RGBA32(0xA0, 0xA0, 0xA8, 0xFF));
    }

    const surface_t *label = model->front ? model->front->image : NULL;
    if (!label) {
        rectangle(pose, -LABEL_X, LABEL_BOTTOM, LABEL_X, LABEL_TOP, over, RGBA32(0xD8, 0xD8, 0xD0, 0xFF));
        return;
    }
    // Upright covers lose a part at the bottom
    float ratio = (2 * LABEL_X) / (LABEL_TOP - LABEL_BOTTOM);
    int width = label->width, height = MIN(label->height, (int)(width / ratio));
    width = MIN(width, (int)(height * ratio));
    int s0 = (label->width - width) / 2, t0 = (label->height - height) / 4;
    scene3d_begin_images();
    scene3d_image(pose, (vec3_t[]) { { -LABEL_X, LABEL_TOP, over }, { LABEL_X, LABEL_TOP, over }, { -LABEL_X, LABEL_BOTTOM, over } },
        (vec3_t) { 0, 0, 1 }, label, s0, t0, s0 + width, t0 + height);
}

void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose) {
    if (kind == GAME_MODEL_BOX) {
        draw_box(model, pose);
    } else {
        draw_cartridge(model, pose);
    }
}
