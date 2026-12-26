/**
 * @file look_atomic.c
 * @brief Test build: a see-through shell that takes the color of the selected game
 * @ingroup menu
 */

#ifdef FEATURE_LOOK

#include <math.h>

#include "look_internal.h"

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(0, 0, 0, 255);
static surface_t shell, pill, pill_small, disc;
static int shell_screen = -1;
static uint16_t *palettes[3];
static int palette;
static color_t base;

/** Dark, then the plastic, then the light on its edges. */
static color_t shade (float v) {
    return v < 0.5f ? look_mix(RGBA32(base.r / 14, base.g / 14, base.b / 11, 255), base, v * 2.0f) : look_mix(base, white, (v - 0.5f) * 1.7f);
}

static void background (look_screen_t screen, color_t color) {
    static const char *names[] = { "shell_list", "shell_disc", "shell_game" };
    if (!pill.buffer) {
        pill = surface_make_linear(look_asset("pill"), FMT_IA16, 368, 25);
        pill_small = surface_make_linear(look_asset("pill_s"), FMT_IA16, 96, 22);
        disc = surface_make_linear(look_asset("disc"), FMT_IA16, 22, 22);
        for (int i = 0; i < 3; i++) {
            palettes[i] = malloc_uncached_aligned(16, 512);
        }
    }
    if (shell_screen != (int)screen) {
        if (shell.buffer) {
            rspq_wait();
            free_uncached(shell.buffer);
        }
        shell = surface_make_linear(look_asset(names[screen]), FMT_CI8, 640, 480);
        shell_screen = screen;
    }
    base = look_fade_to(color);
    palette = (palette + 1) % 3;
    for (int i = 0; i < 256; i++) {
        palettes[palette][i] = color_to_packed16(shade(i / 239.0f));
    }
    rdpq_set_mode_copy(false);
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut(palettes[palette], 0, 256);
    rdpq_tex_blit(&shell, 0, 0, NULL);
    rdpq_mode_tlut(TLUT_NONE);
}

static void tab_selected (float x, float y, float w, float h) {
    look_tint(&pill_small, x, y, w / 96.0f, 1, shade(0.34f), white);
}

static void selection (float x, float y, float w, float h, float speed) {
    // It stretches when it moves fast
    float stretch = 1.0f + fminf(0.7f, fabsf(speed) * 0.0011f);
    look_tint(&pill, x, y - ((stretch - 1.0f) * 12.0f), w / 368.0f, stretch * h / 25.0f, shade(0.42f), white);
}

static void button (float x, float y, float w, float h, bool on) {
    look_tint(&pill, x, y, w / 368.0f, h / 25.0f, on ? shade(0.42f) : black, on ? white : look_mix(base, black, 0.35f));
}

static void key (float x, float y, color_t color) {
    look_tint(&disc, x, y, 1, 1, look_mix(color, black, 0.6f), look_mix(color, white, 0.45f));
}

static void art (const surface_t *cover, color_t color, float x, float y, float w, float turn, float kick) {
    look_box(cover, color, x, y + (sinf(look_time * 1.3f) * 3.0f), w, -0.34f + (sinf(look_time * 0.8f) * 0.16f) - (turn * 1.1f), 0.12f + (kick * 0.6f), 0.02f);
}

static void tile (const surface_t *cover, color_t color, float x, float y, float lift, bool on, int index) {
    float w = cover ? cover->width : 130;
    if (on) {
        look_box(cover, color, x, y - (4 * lift), w * (0.96f + (0.08f * lift)), (0.5f * (1.0f - lift)) + (sinf(look_time * 1.6f) * 0.12f), 0.06f, 0);
    } else if (cover) {
        look_image(cover, x, y, w * 0.92f, cover->height * 0.92f, 0);
    }
}

const look_t look_atomic = {
    .background = background, .tab_selected = tab_selected, .selection = selection, .button = button, .key = key, .art = art, .tile = tile,
    .tabs = { 36, 25, 0, 22 }, .tab_widths = { 72, 86, 100, 98, 96 }, .tab_gap = 6, .tab_base = 5, .tab_on = C_DARK,
    .tab_text = { F_ROUND17, C_WHITE, ALIGN_CENTER },
    .list = { 32, 55, 366, 374 }, .row_height = 22, .row_indent = 14, .row_base = 6, .row_on = C_DARK, .bar_stiffness = 640, .bar_damping = 33,
    .row_text = { F_ROUND17, C_WHITE, ALIGN_LEFT }, .row_selected_text = { F_ROUND17, C_DARK, ALIGN_LEFT },
    .list_art = { 517, 157, 160 }, .list_about = { 432, 270, 176, 156 },
    .title = { F_ROUND24, C_WHITE, ALIGN_LEFT, false, -8 }, .big_title = { F_ROUND24, C_WHITE, ALIGN_LEFT, false, -8 },
    .fact = { F_ROUND17, C_YELLOW, ALIGN_LEFT }, .body = { F_ROUND17, C_WHITE, ALIGN_LEFT, false, -5 }, .quiet = C_DIM, .fact_gap = 6, .body_gap = 10,
    .heading = { F_ROUND24, C_WHITE, ALIGN_LEFT }, .heading_colors = { C_DIM, C_WHITE }, .heading_base = 24, .tile_y = 90,
    .discover_about = { 40, 397, 560, 0 },
    .game_art = { 158, 222, 232 }, .game_about = { 320, 36, 276, 236 }, .buttons = { 318, 284, 283, 35 },
    .button_text = { F_ROUND17, C_WHITE, ALIGN_CENTER }, .button_on = C_DARK,
    .action_text = { F_ROUND17, C_WHITE, ALIGN_LEFT }, .key_base = 17,
};

#endif
