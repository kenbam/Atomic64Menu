/**
 * @file look_poster.c
 * @brief Test build: huge type and flat color from the cover
 * @ingroup menu
 */

#ifdef FEATURE_LOOK

#include <math.h>

#include "look_internal.h"

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(14, 12, 18, 255);
static color_t ground;

static void slab (float x0, float y0, float x1, float y1, float lean, color_t c) {
    look_quad((float[]) { x0 + lean, y0, x1 + lean, y0, x1, y1, x0, y1 }, c, c, c, c);
}

static void background (look_screen_t screen, color_t color) {
    ground = look_fade_to(color);
    // White has to stay readable on it
    float luma = look_luma(ground);
    if (luma > 0.42f) {
        ground = look_mix(ground, black, 1.0f - (0.42f / luma));
    }
    look_rect(0, 0, 640, 480, ground);
    switch (screen) {
        case LOOK_LIST: slab(372, 0, 740, 480, 80, black); break;
        case LOOK_DISCOVER: slab(-80, 370, 700, 480, 0, black); break;
        case LOOK_GAME: slab(250, 0, 760, 480, 100, black); break;
    }
}

static void tab_selected (float x, float y, float w, float h) {
    look_rect(x, y + h, x + w, y + h + 4, white);
}

static void selection (float x, float y, float w, float h, float speed) {
    slab(-20, y - 5, x + w + 4, y + h + 5, 9 + (speed * 0.02f), white);
}

static void button (float x, float y, float w, float h, bool on) {
    slab(x, y, x + w, y + h, 8, on ? white : look_mix(ground, black, 0.45f));
}

static void key (float x, float y, color_t color) {
    slab(x - 4, y - 2, x + 24, y + 24, 4, white);
    slab(x - 2, y, x + 22, y + 22, 4, color);
}

static void art (const surface_t *cover, color_t color, float x, float y, float w, float turn, float kick) {
    if (cover) {
        look_image(cover, x + (turn * 120), y, w, w * cover->height / cover->width, 0.10f);
    }
}

static void tile (const surface_t *cover, color_t color, float x, float y, float lift, bool on, int index) {
    if (!cover) {
        return;
    }
    float s = on ? 0.94f + (0.22f * lift) : 0.94f, w = cover->width * s, h = cover->height * s;
    if (on) {
        look_rect(x - (w / 2) - 4, y - (h / 2) - 4, x + (w / 2) + 4, y + (h / 2) + 4, white);
    }
    look_image(cover, x, y, w, h, 0);
}

const look_t look_poster = {
    .background = background, .tab_selected = tab_selected, .selection = selection, .button = button, .key = key, .art = art, .tile = tile, .art_first = true,
    .tabs = { 36, 22, 0, 23 }, .tab_widths = { 50, 74, 94, 88, 88 }, .tab_gap = 16, .tab_base = 3, .tab_on = C_WHITE,
    .tab_text = { F_BARLOWB22, C_WHITE, ALIGN_CENTER, true },
    .list = { 36, 56, 356, 372 }, .row_height = 22, .row_indent = 0, .row_base = 7, .row_on = C_DARK, .row_overhang = 60, .row_spread = 6, .bar_stiffness = 900, .bar_damping = 48,
    .row_text = { F_BARLOWB22, C_WHITE, ALIGN_LEFT, true }, .row_selected_text = { F_ANTON26, C_DARK, ALIGN_LEFT, true },
    .list_art = { 540, 176, 300 }, .list_about = { 430, 300, 174, 128 },
    .title = { F_ANTON26, C_WHITE, ALIGN_LEFT, true, -12 }, .big_title = { F_ANTON60, C_WHITE, ALIGN_LEFT, true, -24 },
    .fact = { F_BARLOWB22, C_YELLOW, ALIGN_LEFT, true }, .body = { F_BARLOW17, C_WHITE, ALIGN_LEFT, false, -2 }, .quiet = C_WHITE, .fact_gap = 4, .body_gap = 8,
    .heading = { F_ANTON26, C_WHITE, ALIGN_LEFT, true }, .heading_colors = { C_WHITE, C_WHITE }, .heading_base = 26, .tile_y = 92,
    .discover_about = { 36, 398, 568, 0 },
    .game_art = { 440, 120, 420 }, .game_title = { 34, 60, 580, 214 }, .game_about = { 36, 286, 290, 140 }, .buttons = { 340, 284, 260, 35 },
    .button_text = { F_BARLOWB22, C_WHITE, ALIGN_CENTER, true }, .button_on = C_DARK,
    .action_text = { F_BARLOWB22, C_WHITE, ALIGN_LEFT, true }, .key_base = 19,
};

#endif
