/**
 * @file look_draw.c
 * @brief Colors, covers and shapes for the looks
 * @ingroup menu
 */

#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../actions.h"
#include "../browser_grid.h"
#include "../bookkeeping.h"
#include "../canvas.h"
#include "../strips.h"
#include "../cover_pack.h"
#include "../library_index.h"
#include "../menu.h"
#include "../players.h"
#include "../scene3d.h"
#include "../views/views.h"
#include "cover_wait.h"
#include "look_draw.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define FRONT_LIGHT         (242)           // As scene3d has it on a box that faces the camera
#define COVERS              (16)
#define COVER_BYTES         (COVER_PACK_WIDTH * COVER_PACK_HEIGHT * 2 + 1024)
#define OTHER_BYTES         (KiB(160))      // With less, other things make room for a cover
#define FREE_BYTES_MIN      (KiB(96))       // With less, no cover is loaded
#define IN_PIECES_MIN       (KiB(256))
#define NO_COVER            (1)

typedef struct {
    int game;
    surface_t *image;       // NULL if the place is free
    bool ready;
    uint32_t used;
} cover_t;

static cover_t covers[COVERS];
static uint32_t frame = 1;
static int wanted = -1;             // The first cover that was missing in this frame
static uint16_t *colors = NULL;     // One of each game of the library, 0 if its cover was not read yet
static int color_count = 0;
static bool is_waiting = false;

void look_covers_wait (bool wait) {
    is_waiting = wait;
}

void look_step (spring_t *spring, float target, float stiffness, float damping) {
    if (!spring->started) {
        *spring = (spring_t) { .value = target, .started = true };
    }
    // Small steps, so that it moves the same at 30 and 60 fps
    for (float left = look_dt; left > 0.0f; left -= 0.004f) {
        float dt = fminf(left, 0.004f);
        spring->speed += (((target - spring->value) * stiffness) - (spring->speed * damping)) * dt;
        spring->value += spring->speed * dt;
    }
    if (fabsf(target - spring->value) < 0.004f && fabsf(spring->speed) < 0.08f) {
        spring->value = target;
        spring->speed = 0.0f;
    }
}

color_t look_mix (color_t a, color_t b, float t) {
    return RGBA32(a.r + ((b.r - a.r) * t), a.g + ((b.g - a.g) * t), a.b + ((b.b - a.b) * t), 255);
}

float look_luma (color_t c) {
    return ((c.r * 0.30f) + (c.g * 0.59f) + (c.b * 0.11f)) / 255.0f;
}

uint32_t look_hash (const char *text) {
    uint32_t hash = 2166136261u;
    while (*text) {
        hash = (hash ^ (uint8_t)*text++) * 16777619u;
    }
    return hash ^ (hash >> 13);
}

/** The color that stands out most: the fullest of 12 hues, weighted by how strong it is. */
static color_t find_color (const surface_t *image) {
    float sum[12][4] = { 0 };
    // American boxes all have the same red strip at the right
    int right = image->width > image->height ? image->width * 3 / 4 : image->width - 4;
    for (int y = 4; y < image->height - 4; y += 3) {
        const uint16_t *line = (uint16_t *)((uint8_t *)image->buffer + (y * image->stride));
        for (int x = 4; x < right; x += 3) {
            color_t c = color_from_packed16(line[x]);
            int high = MAX(c.r, MAX(c.g, c.b)), low = MIN(c.r, MIN(c.g, c.b)), range = high - low;
            if (range < 40) {
                continue;
            }
            float hue = high == c.r ? (float)(c.g - c.b) / range : high == c.g ? 2.0f + ((float)(c.b - c.r) / range) : 4.0f + ((float)(c.r - c.g) / range);
            float *bin = sum[((int)((hue + 6.25f) * 2.0f)) % 12];
            bin[0] += c.r * range;
            bin[1] += c.g * range;
            bin[2] += c.b * range;
            bin[3] += range;
        }
    }
    int best = 0;
    for (int i = 1; i < 12; i++) {
        best = sum[i][3] > sum[best][3] ? i : best;
    }
    const float *s = sum[best];
    if (s[3] < 6000.0f) {
        return RGBA32(104, 110, 128, 255);
    }
    float r = s[0] / s[3], g = s[1] / s[3], b = s[2] / s[3];
    float high = fmaxf(r, fmaxf(g, b)), low = fminf(r, fminf(g, b)) * 0.6f;
    float scale = 196.0f / (high - low);
    return RGBA32((r - low) * scale, (g - low) * scale, (b - low) * scale, 255);
}

/** The library can become larger before look_poll() sees it. */
static uint16_t get_color (int game) {
    return game >= 0 && colors && game < color_count ? colors[game] : 0;
}

surface_t *look_cover (int game) {
    if (game < 0 || get_color(game) == NO_COVER) {
        return NULL;
    }
    for (int i = 0; i < COVERS; i++) {
        if (covers[i].image && covers[i].game == game) {
            covers[i].used = frame;
            return covers[i].ready ? covers[i].image : NULL;
        }
    }
    wanted = wanted < 0 ? game : wanted;
    return NULL;
}

bool look_covers_are_loading (void) {
    return wanted >= 0 && !cover_pack_is_unreadable();
}

bool look_cover_is_coming (int game) {
    return game >= 0 && cover_wait(game, get_color(game) != NO_COVER && !cover_pack_is_unreadable());
}

bool look_cover_free_oldest (void) {
    cover_t *oldest = NULL;
    for (int i = 0; i < COVERS; i++) {
        if (covers[i].image && covers[i].used + 2 < frame && (!oldest || covers[i].used < oldest->used)) {
            oldest = &covers[i];
        }
    }
    if (!oldest) {
        return false;
    }
    browser_grid_cover_free(oldest->image);
    oldest->image = NULL;
    return true;
}

static void load_cover (int game) {
    cover_t *slot = &covers[0];
    for (int i = 0; i < COVERS && slot->image; i++) {
        if (!covers[i].image || covers[i].used < slot->used) {
            slot = &covers[i];
        }
    }
    if (slot->image) {
        if (slot->used == frame) {
            return;
        }
        browser_grid_cover_free(slot->image);
        slot->image = NULL;
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    if (heap.total - heap.used + look_rows_memory() < COVERS_KEEP_FREE) {
        if (look_cover_free_oldest()) {
            return;
        }
        if (!memory_is_free(COVER_BYTES + OTHER_BYTES)) {
            if (ui_components_boxart_forget_oldest()) {
                return;
            }
            view_load_rom_free_prepared();
            // A list needs all of its covers. If the memory is only free in small pieces, waiting doesn't help, and a cover fits in one of them.
            bool is_in_pieces = heap.total - heap.used > IN_PIECES_MIN && memory_is_free(COVER_BYTES);
            if (!memory_is_free(COVER_BYTES + FREE_BYTES_MIN) && !is_in_pieces) {
                return;
            }
        }
    }
    // The read goes on while the next frame is drawn.
    *slot = (cover_t) { .game = game, .used = frame, .image = cover_pack_load(library_index_text(library_index_get(game)->path)) };
    if (!slot->image && colors && cover_pack_is_missing()) {
        colors[game] = NO_COVER;
    }
}

static int favorites[FAVORITES_COUNT];
static int favorite_count = 0;      // How many of them were looked up

static void find_favorite (const menu_t *menu, int i) {
    const bookkeeping_item_t *item = &menu->bookkeeping.favorite_items[i];
    favorites[i] = item->bookkeeping_type != BOOKKEEPING_TYPE_EMPTY && item->primary_path ? library_index_find(path_get(item->primary_path), 0) : -1;
}

/** One of them in each frame, as the library can change too. All of them after a change, so that it is seen at once. */
static void find_favorites (const menu_t *menu) {
    static int at = 0;
    static uint32_t changes = 0;
    if (changes != menu->bookkeeping.favorite_changes) {
        changes = menu->bookkeeping.favorite_changes;
        for (int i = 0; i < FAVORITES_COUNT; i++) {
            find_favorite(menu, i);
        }
        favorite_count = FAVORITES_COUNT;
        return;
    }
    find_favorite(menu, at);
    favorite_count = MAX(favorite_count, at + 1);
    at = (at + 1) % FAVORITES_COUNT;
}

bool look_is_favorite (int game) {
    for (int i = 0; game >= 0 && i < favorite_count; i++) {
        if (favorites[i] == game) {
            return true;
        }
    }
    return false;
}

static int play_count = 0;

int look_play_count (void) {
    return play_count;
}

static void count_plays (const playtime_db_t *playtime) {
    static uint32_t entries = 0;
    static int player = 0;
    if (entries == playtime->count && player == players_current()) {
        return;
    }
    entries = playtime->count;
    player = players_current();
    play_count = 0;
    for (uint32_t i = 0; i < entries; i++) {
        play_count += playtime->entries[i].play_count;
    }
}

void look_poll (menu_t *menu) {
    if (!look_active) {
        return;
    }
    look_rows_poll(!menu_is_tab(menu->mode));
    if (actions_any(menu)) {
        look_take_slip();
    }
    find_favorites(menu);
    count_plays(&menu->playtime);
    cover_pack_open(menu->storage_prefix);
    if (color_count != library_index_count()) {
        // The numbers of the games are different now.
        rspq_wait();
        look_covers_free();
    }
    if (!colors) {
        color_count = library_index_count();
        colors = calloc(color_count + 1, sizeof(*colors));
    }
    bool has_new = false;
    for (int i = 0; i < COVERS; i++) {
        if (covers[i].image && !covers[i].ready) {
            has_new = true;
            cover_pack_wait(covers[i].image);
            covers[i].ready = true;
            look_learn_color(covers[i].game, covers[i].image);
        }
    }
    cover_wait_step(wanted >= 0 && !has_new && !is_waiting, look_dt);
    if (wanted >= 0 && !is_waiting) {
        load_cover(wanted);
    }
    wanted = -1;
    is_waiting = false;
    frame++;
    look_text_free(false);
}

void look_covers_free (void) {
    for (int i = 0; i < COVERS; i++) {
        if (covers[i].image) {
            cover_pack_wait(covers[i].image);
            surface_free(covers[i].image);
            free(covers[i].image);
        }
        covers[i] = (cover_t) { 0 };
    }
    free(colors);
    colors = NULL;
    wanted = -1;
}

void look_covers_trim (void) {
    for (int i = 0; i < COVERS; i++) {
        if (covers[i].image && covers[i].used + 2 < frame) {
            browser_grid_cover_free(covers[i].image);
            covers[i] = (cover_t) { 0 };
        }
    }
}

bool look_has_cover_color (int game) {
    return get_color(game) > NO_COVER;
}

color_t look_color (int game, const char *name) {
    static const color_t plain[] = {
        { 118, 74, 190, 255 }, { 44, 128, 196, 255 }, { 46, 148, 96, 255 }, { 206, 96, 40, 255 }, { 190, 48, 70, 255 }, { 96, 104, 124, 255 },
    };
    uint16_t color = get_color(game);
    if (color > NO_COVER) {
        return color_from_packed16(color);
    }
    return game >= 0 && color == 0 ? RGBA32(96, 100, 116, 255) : plain[look_hash(name) % 6];
}

color_t look_learn_color (int game, const surface_t *front) {
    uint16_t known = get_color(game);
    if (known > NO_COVER) {
        return color_from_packed16(known);
    }
    color_t color = find_color(front);
    if (game >= 0 && colors && game < color_count) {
        colors[game] = color_to_packed16(color);
    }
    return color;
}

area_t look_area (float x, float y, float w, float h) {
    return (area_t) { floorf(x + 0.5f), floorf(y + 0.5f), floorf(x + w + 0.5f), floorf(y + h + 0.5f) };
}

void look_rect (area_t a, color_t color) {
    canvas_fill(a.x0, a.y0, a.x1, a.y1, color);
}

void look_fill (int x0, int y0, int x1, int y1, color_t color, const area_t *clip) {
    area_t area = { x0, y0, x1, y1 };
    if (area_intersect(&area, clip)) {
        rdpq_set_fill_color(color);
        rdpq_fill_rectangle(area.x0, area.y0, area.x1, area.y1);
    }
}

void look_glass (area_t a, color_t color) {
    canvas_blend(a.x0, a.y0, a.x1, a.y1, color);
}

void look_shadow (area_t a, area_t over, int alpha) {
    const color_t color = RGBA32(0, 0, 0, alpha);
    look_glass((area_t) { over.x1, a.y0, a.x1, a.y1 }, color);
    look_glass((area_t) { a.x0, over.y1, over.x1, a.y1 }, color);
}

typedef struct {
    float corners[8];
    color_t colors[4];
} quad_t;

static void draw_quad (const void *data, const area_t *clip) {
    const quad_t *quad = data;
    float v[4][6];
    bool opaque = true;
    for (int i = 0; i < 4; i++) {
        color_t c = quad->colors[i];
        v[i][0] = quad->corners[i * 2];
        v[i][1] = quad->corners[(i * 2) + 1];
        v[i][2] = c.r / 255.0f;
        v[i][3] = c.g / 255.0f;
        v[i][4] = c.b / 255.0f;
        v[i][5] = c.a / 255.0f;
        opaque = opaque && c.a == 255;
    }
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_dithering(DITHER_BAYER_BAYER);
    if (!opaque) {
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    }
    rdpq_triangle(&TRIFMT_SHADE, v[0], v[1], v[2]);
    rdpq_triangle(&TRIFMT_SHADE, v[0], v[2], v[3]);
}

void look_quad (const float corners[8], const color_t colors4[4]) {
    quad_t quad;
    memcpy(quad.corners, corners, sizeof(quad.corners));
    memcpy(quad.colors, colors4, sizeof(quad.colors));
    float x0 = corners[0], x1 = x0, y0 = corners[1], y1 = y0;
    for (int i = 1; i < 4; i++) {
        x0 = fminf(x0, corners[i * 2]);
        x1 = fmaxf(x1, corners[i * 2]);
        y0 = fminf(y0, corners[(i * 2) + 1]);
        y1 = fmaxf(y1, corners[(i * 2) + 1]);
    }
    canvas_custom((area_t) { floorf(x0), floorf(y0), ceilf(x1), ceilf(y1) }, draw_quad, &quad, sizeof(quad));
}

typedef struct {
    int16_t y0, y1;
    color_t top, bottom;
} gradient_t;

static void draw_gradient (const void *data, const area_t *clip) {
    const gradient_t *it = data;
    scene3d_gradient_part(it->y0, it->y1, it->top, it->bottom, clip);
}

void look_gradient (area_t area, color_t top, color_t bottom) {
    gradient_t it = { area.y0, area.y1, top, bottom };
    canvas_custom(area, draw_gradient, &it, sizeof(it));
}

typedef struct {
    surface_t image;
    area_t area;
    area_t covered;         // Part of the picture, empty if nothing is
    color_t dark, light;
    bool repeat, is_light;
} tint_t;

/** Like rdpq_tex_blit(), pixel by pixel. Strips behind the covered part are only drawn next to it. */
static void blit_around (const tint_t *it, const area_t *clip) {
    const surface_t *image = &it->image;
    const area_t *a = &it->area, *c = &it->covered;
    const float scale_x = (float)(a->x1 - a->x0) / image->width, scale_y = (float)(a->y1 - a->y0) / image->height;
    int rows = 4096 / (((TEX_FORMAT_PIX2BYTES(surface_get_format(image), image->width)) + 7) & ~7);
    for (int t0 = 0, t1; t0 < image->height; t0 = t1) {
        // The filter needs a row above and below
        int from = MAX(t0 - 1, 0), to = MIN(from + rows, image->height);
        t1 = to == image->height ? to : to - 1;
        float y0 = a->y0 + (t0 * scale_y), y1 = a->y0 + (t1 * scale_y), x1 = a->x0 + (image->width * scale_x);
        const area_t parts[2] = { { a->x0, clip->y0, c->x0, clip->y1 }, { c->x1, clip->y0, a->x1, clip->y1 } };
        bool is_behind = y0 >= c->y0 && y1 <= c->y1;
        rdpq_tex_upload_sub(TILE0, image, NULL, 0, from, image->width, to);
        for (int i = 0; i < (is_behind ? 2 : 1); i++) {
            area_t part = *clip;
            if (is_behind && !area_intersect(&part, &parts[i])) {
                continue;
            }
            rdpq_set_scissor(part.x0, part.y0, part.x1, part.y1);
            const float corners[4][5] = {
                { a->x0, y0, 0, t0, 1.0f }, { x1, y0, image->width, t0, 1.0f }, { x1, y1, image->width, t1, 1.0f }, { a->x0, y1, 0, t1, 1.0f },
            };
            rdpq_triangle(&TRIFMT_TEX, corners[0], corners[1], corners[2]);
            rdpq_triangle(&TRIFMT_TEX, corners[0], corners[2], corners[3]);
        }
        rdpq_set_scissor(clip->x0, clip->y0, clip->x1, clip->y1);
    }
}

static void draw_tint (const void *data, const area_t *clip) {
    const tint_t *it = data;
    const area_t *a = &it->area;
    rdpq_set_mode_standard();
    if (it->is_light) {
        rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_dithering(DITHER_BAYER_BAYER);
    } else {
        tex_format_t format = surface_get_format(&it->image);
        bool has_alpha = format == FMT_IA4 || format == FMT_IA8 || format == FMT_IA16;
        rdpq_mode_combiner(has_alpha ? RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, TEX0)) : RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, 1)));
        if (has_alpha) {
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        }
        rdpq_set_env_color(it->dark);
    }
    rdpq_mode_filter(it->repeat ? FILTER_POINT : FILTER_BILINEAR);
    rdpq_set_prim_color(it->light);
    if (it->repeat) {
        // The picture has to fit in the texture memory, with a power of two as its size.
        rdpq_tex_upload(TILE0, &it->image, &(rdpq_texparms_t) { .s.repeats = REPEAT_INFINITE, .t.repeats = REPEAT_INFINITE });
        rdpq_texture_rectangle(TILE0, a->x0, a->y0, a->x1, a->y1, 0, 0);
    } else if (it->covered.x1 > it->covered.x0) {
        blit_around(it, clip);
    } else {
        rdpq_tex_blit(&it->image, a->x0, a->y0, &(rdpq_blitparms_t) {
            .scale_x = (float)(a->x1 - a->x0) / it->image.width, .scale_y = (float)(a->y1 - a->y0) / it->image.height, .filtering = true,
        });
    }
}

static void add_tint (const surface_t *image, area_t area, area_t covered, bool repeat, bool is_light, color_t dark, color_t light) {
    if (image) {
        tint_t it;
        memset(&it, 0, sizeof(it));
        it.image = *image;
        it.area = area;
        it.covered = covered;
        it.dark = dark;
        it.light = light;
        it.repeat = repeat;
        it.is_light = is_light;
        canvas_custom(area, draw_tint, &it, sizeof(it));
    } else if (!is_light) {
        look_rect(area, look_mix(dark, light, 0.5f));
    }
}

void look_tint (const surface_t *image, area_t area, bool repeat, color_t dark, color_t light) {
    add_tint(image, area, (area_t) { 0 }, repeat, false, dark, light);
}

void look_tint_around (const surface_t *image, area_t area, area_t covered, color_t dark, color_t light) {
    add_tint(image, area, covered, false, false, dark, light);
}

void look_light (const surface_t *image, area_t area, color_t color) {
    add_tint(image, area, (area_t) { 0 }, false, true, color, color);
}

typedef struct {
    surface_t cover;
    uint32_t pixels;        // Another cover can get the memory of one that was freed
    color_t color;
    float x, y, width, yaw, pitch, roll;
} draw_box_t;

static void draw_box (const void *data, const area_t *clip) {
    const draw_box_t *it = data;
    if (it->cover.buffer && it->yaw == 0 && it->pitch == 0 && it->roll == 0 && strips_can_draw(&it->cover)) {
        float half_w = it->width / 2, half_h = half_w * it->cover.height / it->cover.width;
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (0, 0, 0, 1)));
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_set_prim_color(RGBA32(FRONT_LIGHT, FRONT_LIGHT, FRONT_LIGHT, 255));
        strips_draw(&it->cover, it->x - half_w, it->y - half_h, it->x + half_w, it->y + half_h);
        return;
    }
    const surface_t *image = it->cover.buffer ? &it->cover : NULL;
    float w = image ? image->width : 138, h = image ? image->height : 100;
    float hx = it->width / 480.0f, hy = hx * h / w, hz = hx * 0.17f;
    scene3d_set_camera(0.0f, display_get_width() / 2, display_get_height() / 2);
    pose_t pose = scene3d_pose(it->yaw, it->pitch, it->roll, scene3d_from_screen(it->x, it->y), 1.0f);
    scene3d_set_material(&(material_t) { .ambient = 0.46f, .diffuse = 0.62f, .shine = 0.12f, .sharpness = 5 });
    scene3d_begin_plain();
    color_t side = look_mix(it->color, RGBA32(0, 0, 0, 255), 0.18f);
    #define SIDE(nx, ny, nz, ...) scene3d_polygon(&pose, (vec3_t[]) { __VA_ARGS__ }, 4, (vec3_t) { nx, ny, nz }, side)
    SIDE(-1, 0, 0, { -hx, hy, -hz }, { -hx, -hy, -hz }, { -hx, -hy, hz }, { -hx, hy, hz });
    SIDE(1, 0, 0, { hx, hy, hz }, { hx, -hy, hz }, { hx, -hy, -hz }, { hx, hy, -hz });
    SIDE(0, 1, 0, { -hx, hy, -hz }, { -hx, hy, hz }, { hx, hy, hz }, { hx, hy, -hz });
    SIDE(0, -1, 0, { -hx, -hy, hz }, { -hx, -hy, -hz }, { hx, -hy, -hz }, { hx, -hy, hz });
    if (image) {
        scene3d_begin_images();
        scene3d_image(&pose, (vec3_t[]) { { -hx, hy, hz }, { hx, hy, hz }, { -hx, -hy, hz } }, (vec3_t) { 0, 0, 1 }, image, 0, 0, w, h);
    } else {
        SIDE(0, 0, 1, { -hx, hy, hz }, { -hx, -hy, hz }, { hx, -hy, hz }, { hx, hy, hz });
    }
    #undef SIDE
}

void look_box (const surface_t *cover, color_t color, float x, float y, float width, float yaw, float pitch, float roll) {
    draw_box_t it;
    memset(&it, 0, sizeof(it));
    float height = width * 0.72f;
    if (cover) {
        it.cover = *cover;
        const uint16_t *middle = UncachedAddr((uint8_t *)cover->buffer + ((cover->height / 2) * cover->stride));
        // Each line starts at an even address, but not always at a multiple of 4.
        for (int i = 8; i < 30 && i < cover->width; i++) {
            it.pixels = (it.pixels * 31) + middle[i];
        }
        height = width * cover->height / cover->width;
    }
    it.color = color;
    it.x = x;
    it.y = y;
    it.width = width;
    it.yaw = yaw;
    it.pitch = pitch;
    it.roll = roll;
    // Large enough for any turn
    float half_w = (width * 0.62f) + (height * 0.5f * fabsf(roll)) + 6, half_h = (height * 0.62f) + (width * 0.5f * fabsf(roll)) + 6;
    canvas_custom((area_t) { x - half_w, y - half_h, x + half_w, y + half_h }, draw_box, &it, sizeof(it));
}
