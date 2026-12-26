/**
 * @file look_store.c
 * @brief Test build: a rental store on a Friday night. The list is a stack of boxes.
 * @ingroup menu
 */

#ifdef FEATURE_LOOK

#include <math.h>

#include "look_internal.h"

#define SHELF_Y 428

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(0, 0, 0, 255), paper = RGBA32(246, 236, 206, 255);
static const color_t yellow = RGBA32(250, 206, 40, 255), line_red = RGBA32(214, 80, 80, 255);
static surface_t wood;

static void plank (int x0, int y0, int x1, int y1, float light) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, 1)));
    rdpq_set_prim_color(look_mix(black, RGBA32(236, 160, 88, 255), light));
    rdpq_set_env_color(look_mix(black, RGBA32(104, 48, 22, 255), light));
    rdpq_tex_upload(TILE0, &wood, &(rdpq_texparms_t) { .s.repeats = REPEAT_INFINITE, .t.repeats = REPEAT_INFINITE });
    rdpq_texture_rectangle(TILE0, x0, y0, x1, y1, x0 & 127, 0);
    look_rect(x0, y0, x1, y0 + 2, look_mix(black, RGBA32(255, 206, 140, 255), light));
    look_glass(x0, y1, x1, y1 + 8, RGBA32(0, 0, 0, 110));
}

/** A lamp above, and what it lights. */
static void lamp (float x, float y0, float y1, float half) {
    color_t bright = RGBA32(255, 214, 140, 92), none = RGBA32(255, 190, 110, 0);
    look_quad((float[]) { x, y0, x - 16, y0, x - half, y1, x, y1 }, bright, none, none, none);
    look_quad((float[]) { x, y0, x + 16, y0, x + half, y1, x, y1 }, bright, none, none, none);
}

static void background (look_screen_t screen, color_t color) {
    if (!wood.buffer) {
        wood = surface_make_linear(look_asset("wood"), FMT_I8, 128, 32);
    }
    scene3d_gradient(0, 240, RGBA32(40, 20, 44, 255), RGBA32(74, 34, 44, 255));
    scene3d_gradient(240, 480, RGBA32(74, 34, 44, 255), RGBA32(30, 14, 24, 255));
    switch (screen) {
        case LOOK_LIST:
            lamp(520, 52, 290, 120);
            look_rect(24, 58, 416, SHELF_Y, RGBA32(20, 10, 16, 255));
            break;
        case LOOK_DISCOVER:
            for (int i = 0; i < 4; i++) {
                lamp(107 + (i * 142), 54, 176, 74);
                lamp(107 + (i * 142), 212, 334, 74);
            }
            break;
        case LOOK_GAME:
            lamp(166, 0, 400, 190);
            break;
    }
    plank(0, SHELF_Y, 640, 480, 0.92f);
}

static void board (float x, float y, float w, float h, color_t color) {
    look_glass(x + 3, y + 3, x + w + 3, y + h + 3, RGBA32(0, 0, 0, 120));
    look_rect(x, y, x + w, y + h, color);
    look_rect(x, y, x + w, y + 2, look_mix(color, white, 0.5f));
    look_rect(x, y + h - 2, x + w, y + h, look_mix(color, black, 0.35f));
}

static void tab (float x, float y, float w, float h, bool on) {
    look_rect(x + 12, 0, x + 13, y, RGBA32(150, 140, 130, 255));
    look_rect(x + w - 13, 0, x + w - 12, y, RGBA32(150, 140, 130, 255));
    board(x, y, w, h, RGBA32(52, 62, 134, 255));
}

static void tab_selected (float x, float y, float w, float h) {
    board(x, y, w, h, yellow);
}

static void button (float x, float y, float w, float h, bool on) {
    board(x, y, w, h, on ? yellow : RGBA32(52, 62, 134, 255));
}

static void key (float x, float y, color_t color) {
    look_rect(x, y + 2, x + 22, y + 21, color);
}

/** A box that lies on its side: the spine, and a strip of the cover. The selected one is pulled out. */
static void row (row_look_t *r, int game, const char *name, bool on) {
    const surface_t *cover = look_cover(game);
    uint32_t hash = look_hash(name);
    color_t color = look_color(game, name);
    // Not all of them are pushed in equally far
    r->x += (hash % 7);
    r->w -= (hash >> 4) % 9;
    if (on) {
        r->x += 22 * r->out;
        r->y -= 4 * r->out;
        r->h += 8 * r->out;
        look_glass(r->x + 4, r->y + 5, r->x + r->w + 5, r->y + r->h + 5, RGBA32(0, 0, 0, 130));
    } else {
        color = look_mix(color, black, 0.24f);
    }
    if (on) {
        look_rect(r->x - 2, r->y - 2, r->x + r->w + 2, r->y + r->h + 2, white);
    }
    float x = r->x, y = r->y, right = r->x + r->w, bottom = r->y + r->h;
    look_rect(x, y, right, bottom, color);
    look_rect(x, y, right, y + 2, look_mix(color, white, on ? 0.75f : 0.45f));
    look_rect(x, bottom - 2, right, bottom, look_mix(color, black, 0.55f));
    look_rect(x, y + 2, x + 20, bottom - 2, look_mix(color, black, 0.45f));
    look_rect(x + 7, y + 5, x + 13, bottom - 5, look_mix(color, white, 0.75f));
    if (cover) {
        rdpq_set_mode_copy(false);
        rdpq_tex_blit(cover, (int)(right - 74), (int)y + 2, &(rdpq_blitparms_t) {
            .s0 = (cover->width - 72) / 2, .t0 = cover->height / 3, .width = 72, .height = (int)bottom - (int)y - 4,
        });
        r->has_art = 56;
    }
    r->color = look_luma(color) > 0.52f ? C_DARK : C_WHITE;
}

static void panel (const area_t *a) {
    float x = a->x - 10, y = a->y - (a->h ? 12 : 22), w = a->w + 20, h = a->h ? a->h + 16 : 50;
    look_glass(x + 4, y + 5, x + w + 4, y + h + 5, RGBA32(0, 0, 0, 120));
    look_rect(x, y, x + w, y + h, paper);
    if (!a->h) {
        look_rect(x, y + 28, x + w, y + 29, line_red);
    } else {
        look_glass(x + (w / 2) - 26, y - 8, x + (w / 2) + 26, y + 8, RGBA32(255, 250, 220, 150));
    }
}

static void shelf (int y, bool on) {
    plank(0, y + 126, 640, y + 148, on ? 1.0f : 0.7f);
    look_rect(30, y + 128, 250, y + 146, on ? yellow : paper);
}

static void art (const surface_t *cover, color_t color, float x, float y, float w, float turn, float kick) {
    // It stands on the floor
    float h = cover ? w * cover->height / cover->width : w * 0.72f;
    look_glass(x - (w / 2), y - 5, x + (w / 2) + 6, y + 4, RGBA32(0, 0, 0, 110));
    look_box(cover, color, x, y - (h / 2), w, -0.30f + (turn * 1.2f), 0.05f, -0.02f - (turn * 0.1f));
}

static void tile (const surface_t *cover, color_t color, float x, float y, float lift, bool on, int index) {
    float w = (cover ? cover->width : 130) * 0.94f, h = (cover ? cover->height : 96) * 0.94f;
    if (on) {
        float s = 1.0f + (0.12f * lift);
        look_box(cover, color, x, y + 3 - (h * s / 2), w * s, -0.3f * lift, 0.05f, 0);
    } else {
        look_glass(x - (w / 2) + 5, y - 2, x + (w / 2) + 5, y + 3, RGBA32(0, 0, 0, 120));
        look_box(cover, color, x, y - (h / 2), w, (((index * 7) % 5) - 2) * 0.05f, 0, 0);
    }
}

const look_t look_store = {
    .background = background, .tab = tab, .tab_selected = tab_selected, .row = row, .button = button, .key = key, .art = art, .tile = tile, .panel = panel, .shelf = shelf,
    .tabs = { 36, 25, 0, 22 }, .tab_widths = { 74, 92, 110, 104, 106 }, .tab_gap = 20, .tab_base = 5, .tab_on = C_DARK,
    .tab_text = { F_PASSION21, C_WHITE, ALIGN_CENTER, true },
    .list = { 30, 58, 374, 370 }, .row_height = 22, .row_indent = 28, .row_base = 7, .row_overhang = 40, .row_spread = 4, .bar_stiffness = 640, .bar_damping = 33,
    .row_text = { F_PASSION21, C_WHITE, ALIGN_LEFT }, .row_selected_text = { F_PASSION21, C_WHITE, ALIGN_LEFT },
    .list_art = { 522, 246, 160 }, .list_about = { 450, 276, 156, 146 },
    .title = { F_ALFA16, C_DARK, ALIGN_LEFT, false, -4 }, .big_title = { F_PASSION30, C_DARK, ALIGN_LEFT, false, -8 },
    .fact = { F_HAND22, C_RED, ALIGN_LEFT }, .body = { F_HAND22, C_INK, ALIGN_LEFT, false, -5 }, .quiet = C_INK, .fact_gap = 0, .body_gap = 2,
    .heading = { F_ALFA16, C_DARK, ALIGN_LEFT }, .heading_colors = { C_DARK, C_DARK }, .heading_base = 143, .tile_y = 121,
    .discover_about = { 44, 396, 552, 0 },
    .game_art = { 170, 424, 268 }, .game_about = { 350, 42, 246, 224 }, .buttons = { 340, 284, 266, 35 },
    .button_text = { F_PASSION21, C_WHITE, ALIGN_CENTER, true }, .button_on = C_DARK,
    .action_text = { F_PASSION21, C_DARK, ALIGN_LEFT }, .key_base = 18,
};

#endif
