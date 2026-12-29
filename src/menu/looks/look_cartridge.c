/**
 * @file look_cartridge.c
 * @brief The cartridges of the systems that run in an emulator
 * @ingroup menu
 */

#include <math.h>

#include "../cover_pack.h"
#include "look_draw.h"
#include "utils/utils.h"

#define COUNT(plates)   ((int)(sizeof(plates) / sizeof(plates[0])))

/* In hundredths of the width and the height */

static const look_plate_t nes[] = {
    { PLATE_BODY, 1, 4, 99, 96, 0, 0 }, { PLATE_BODY, 2, 2, 98, 98, 0, 0 }, { PLATE_BODY, 4, 1, 96, 99, 0, 0 },
    { PLATE_RIB, 5, 7, 24, 8, 11, 7 }, { PLATE_ARROW, 56, 86, 70, 95, 0, 0 },
    { PLATE_LABEL, 28, 5, 98, 80, 0, 0 },
};
static const look_plate_t snes[] = {
    { PLATE_BODY, 1, 24, 99, 95, 0, 0 }, { PLATE_BODY, 2, 22, 98, 98, 0, 0 }, { PLATE_BODY, 4, 20, 96, 99, 0, 0 },
    { PLATE_BODY, 15, 5, 85, 30, 0, 0 }, { PLATE_BODY, 16, 3, 84, 30, 0, 0 }, { PLATE_BODY, 18, 1, 82, 30, 0, 0 },
    { PLATE_RIB, 4, 32, 12, 33, 7, 9 }, { PLATE_RIB, 88, 32, 96, 33, 7, 9 }, { PLATE_RIB, 22, 89, 78, 90, 0, 0 },
    { PLATE_LABEL, 16, 12, 84, 83, 0, 0 },
};
static const look_plate_t game_boy[] = {
    { PLATE_BODY, 1, 4, 88, 96, 0, 0 }, { PLATE_BODY, 2, 2, 88, 98, 0, 0 }, { PLATE_BODY, 4, 1, 88, 99, 0, 0 },
    { PLATE_BODY, 80, 9, 98, 96, 0, 0 }, { PLATE_BODY, 80, 9, 97, 98, 0, 0 }, { PLATE_BODY, 80, 9, 95, 99, 0, 0 },
    { PLATE_RIB, 16, 8, 80, 15, 0, 0 }, { PLATE_RIB, 19, 6, 77, 17, 0, 0 }, { PLATE_ARROW, 43, 90, 57, 96, 0, 0 },
    { PLATE_LABEL, 13, 24, 87, 86, 0, 0 },
};
static const look_plate_t master_system[] = {
    { PLATE_BODY, 1, 5, 99, 95, 0, 0 }, { PLATE_BODY, 2, 2, 98, 98, 0, 0 }, { PLATE_BODY, 4, 1, 96, 99, 0, 0 },
    { PLATE_RIB, 30, 78, 70, 79, 4, 5 },
    { PLATE_LABEL, 9, 9, 91, 70, 0, 0 },
};
static const look_plate_t game_gear[] = {
    { PLATE_BODY, 1, 7, 99, 93, 0, 0 }, { PLATE_BODY, 2, 4, 98, 96, 0, 0 }, { PLATE_BODY, 4, 2, 96, 98, 0, 0 }, { PLATE_BODY, 7, 1, 93, 99, 0, 0 },
    { PLATE_RIB, 30, 80, 70, 81, 4, 5 },
    { PLATE_LABEL, 10, 10, 90, 76, 0, 0 },
};
static const look_plate_t genesis[] = {
    { PLATE_BODY, 1, 20, 99, 96, 0, 0 }, { PLATE_BODY, 2, 14, 98, 98, 0, 0 }, { PLATE_BODY, 4, 9, 96, 99, 0, 0 },
    { PLATE_BODY, 7, 5, 93, 99, 0, 0 }, { PLATE_BODY, 11, 2, 89, 99, 0, 0 }, { PLATE_BODY, 16, 1, 84, 99, 0, 0 },
    { PLATE_RIB, 4, 48, 11, 49, 8, 6 }, { PLATE_RIB, 89, 48, 96, 49, 8, 6 },
    { PLATE_LABEL, 15, 9, 85, 82, 0, 0 },
};

static const look_shape_t shapes[] = {
    [CARTRIDGE_NES] = { nes, COUNT(nes), 98 / 92.0f, { 143, 141, 139, 255 }, { 181, 44, 28, 255 } },
    [CARTRIDGE_SNES] = { snes, COUNT(snes), 92 / 132.0f, { 180, 177, 190, 255 }, { 95, 80, 168, 255 } },
    [CARTRIDGE_GAME_BOY] = { game_boy, COUNT(game_boy), 96 / 84.0f, { 163, 163, 166, 255 }, { 85, 105, 42, 255 } },
    [CARTRIDGE_GAME_BOY_COLOR] = { game_boy, COUNT(game_boy), 96 / 84.0f, { 122, 99, 176, 255 }, { 27, 116, 128, 255 } },
    [CARTRIDGE_MASTER_SYSTEM] = { master_system, COUNT(master_system), 88 / 132.0f, { 43, 43, 51, 255 }, { 29, 86, 176, 255 } },
    [CARTRIDGE_GAME_GEAR] = { game_gear, COUNT(game_gear), 92 / 98.0f, { 51, 51, 59, 255 }, { 26, 114, 87, 255 } },
    [CARTRIDGE_GENESIS] = { genesis, COUNT(genesis), 92 / 132.0f, { 40, 40, 44, 255 }, { 196, 32, 44, 255 } },
};

const look_shape_t *look_cartridge_shape (cartridge_t cartridge) {
    return &shapes[cartridge];
}

float look_cartridge_height (cartridge_t cartridge) {
    return shapes[cartridge].height;
}

float look_cartridge_grid_width (cartridge_t cartridge) {
    return fminf(COVER_PACK_WIDTH - 2, (COVER_PACK_HEIGHT - 2) / shapes[cartridge].height);
}

typedef struct {
    cartridge_t cartridge;
    float left, top, w;
    color_t shell, label;
} drawing_t;

static area_t get_plate (const drawing_t *it, const look_plate_t *p, int repeat) {
    float h = it->w * shapes[it->cartridge].height, y = p->y0 + (repeat * p->step);
    return look_area(it->left + (it->w * p->x0 / 100), it->top + (h * y / 100), it->w * (p->x1 - p->x0) / 100, fmaxf(1.0f, h * (p->y1 - p->y0) / 100));
}

/** The upper part of the label has the color of the system. */
static int get_strip (const drawing_t *it) {
    return MAX(5, (int)(it->w * shapes[it->cartridge].height / 18));
}

static void draw_plates (const void *data, const area_t *clip) {
    const drawing_t *it = data;
    const look_shape_t *shape = &shapes[it->cartridge];
    const color_t black = RGBA32(0, 0, 0, 255), white = RGBA32(255, 255, 255, 255);
    color_t body = it->shell.a ? it->shell : shape->body, edge = look_mix(body, it->shell.a ? white : black, 0.6f), rib = look_mix(body, look_luma(body) > 0.3f ? black : white, 0.3f);
    rdpq_set_mode_fill(edge);
    for (int i = 0; i < shape->count && shape->plates[i].kind == PLATE_BODY; i++) {
        area_t a = get_plate(it, &shape->plates[i], 0);
        look_fill(a.x0 - 1, a.y0 - 1, a.x1 + 1, a.y1 + 1, edge, clip);
    }
    for (int i = 0; i < shape->count; i++) {
        const look_plate_t *p = &shape->plates[i];
        for (int j = 0; j < MAX(1, p->repeat); j++) {
            area_t a = get_plate(it, p, j);
            int rows = p->kind == PLATE_ARROW ? a.y1 - a.y0 : 0;
            for (int row = 0; row < rows; row++) {
                int in = (a.x1 - a.x0) * row / (2 * rows);
                look_fill(a.x0 + in, a.y0 + row, a.x1 - in, a.y0 + row + 1, rib, clip);
            }
            if (p->kind == PLATE_LABEL) {
                look_fill(a.x0, a.y0, a.x1, a.y1, it->label, clip);
                look_fill(a.x0, a.y0, a.x1, a.y0 + get_strip(it), shape->strip, clip);
            } else if (!rows) {
                look_fill(a.x0, a.y0, a.x1, a.y1, p->kind == PLATE_BODY ? body : rib, clip);
            }
        }
    }
}

static area_t get_area (float left, float top, float w, float h) {
    return look_area(floorf(left) - 1, floorf(top) - 1, ceilf(w) + 3, ceilf(h) + 3);
}

area_t look_cartridge_area (const look_art_t *art) {
    float h = art->w * look_cartridge_height(art->cartridge);
    return get_area(art->x - (art->w / 2), art->y - h, art->w, h);
}

area_t look_draw_cartridge (cartridge_t cartridge, float x, float bottom, float w, color_t shell, color_t label) {
    const look_shape_t *shape = &shapes[cartridge];
    float h = w * shape->height;
    drawing_t it = { cartridge, x - (w / 2), bottom - h, w, shell, label };
    canvas_custom(get_area(it.left, it.top, w, h), draw_plates, &it, sizeof(it));      // With a command for each plate, a grid would be too much to compare.
    area_t inside = get_plate(&it, &shape->plates[shape->count - 1], 0);                // The label is the last one.
    inside.y0 += get_strip(&it);
    return inside;
}
