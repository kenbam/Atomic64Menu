/**
 * @file look_cartridge.c
 * @brief The cartridges of the systems that run in an emulator
 * @ingroup menu
 */

#include "look_draw.h"
#include "utils/utils.h"

#define COUNT(plates)   ((int)(sizeof(plates) / sizeof(plates[0])))

/* In hundredths of the width and the height */

static const look_plate_t nes[] = {
    { PLATE_BODY, 1, 3, 99, 97, 0, 0 }, { PLATE_BODY, 3, 1, 97, 99, 0, 0 },
    { PLATE_RIB, 6, 7, 27, 8, 11, 7 }, { PLATE_RIB, 56, 86, 70, 89, 0, 0 }, { PLATE_RIB, 59, 89, 67, 92, 0, 0 }, { PLATE_RIB, 61, 92, 65, 95, 0, 0 },
    { PLATE_LABEL, 33, 5, 93, 80, 0, 0 },
};
static const look_plate_t snes[] = {
    { PLATE_BODY, 1, 23, 99, 96, 0, 0 }, { PLATE_BODY, 3, 20, 97, 99, 0, 0 }, { PLATE_BODY, 15, 4, 85, 30, 0, 0 }, { PLATE_BODY, 17, 1, 83, 30, 0, 0 },
    { PLATE_RIB, 4, 32, 12, 33, 7, 9 }, { PLATE_RIB, 88, 32, 96, 33, 7, 9 }, { PLATE_RIB, 22, 89, 78, 90, 0, 0 },
    { PLATE_LABEL, 16, 12, 84, 83, 0, 0 },
};
static const look_plate_t game_boy[] = {
    { PLATE_BODY, 1, 3, 88, 97, 0, 0 }, { PLATE_BODY, 3, 1, 88, 99, 0, 0 }, { PLATE_BODY, 80, 9, 98, 97, 0, 0 }, { PLATE_BODY, 80, 9, 96, 99, 0, 0 },
    { PLATE_RIB, 16, 8, 80, 15, 0, 0 }, { PLATE_RIB, 19, 6, 77, 17, 0, 0 }, { PLATE_RIB, 43, 90, 57, 92, 0, 0 }, { PLATE_RIB, 46, 92, 54, 94, 0, 0 }, { PLATE_RIB, 48, 94, 52, 96, 0, 0 },
    { PLATE_LABEL, 13, 24, 87, 86, 0, 0 },
};
static const look_plate_t master_system[] = {
    { PLATE_BODY, 1, 4, 99, 96, 0, 0 }, { PLATE_BODY, 3, 1, 97, 99, 0, 0 },
    { PLATE_RIB, 30, 78, 70, 79, 4, 5 },
    { PLATE_LABEL, 9, 9, 91, 70, 0, 0 },
};
static const look_plate_t game_gear[] = {
    { PLATE_BODY, 1, 6, 99, 94, 0, 0 }, { PLATE_BODY, 3, 3, 97, 97, 0, 0 }, { PLATE_BODY, 6, 1, 94, 99, 0, 0 },
    { PLATE_RIB, 30, 80, 70, 81, 4, 5 },
    { PLATE_LABEL, 10, 10, 90, 76, 0, 0 },
};

static const look_shape_t shapes[] = {
    [LOOK_CARTRIDGE_NES] = { nes, COUNT(nes), 98 / 92.0f, { 143, 141, 139, 255 }, { 181, 44, 28, 255 } },
    [LOOK_CARTRIDGE_SNES] = { snes, COUNT(snes), 92 / 132.0f, { 180, 177, 190, 255 }, { 95, 80, 168, 255 } },
    [LOOK_CARTRIDGE_GAME_BOY] = { game_boy, COUNT(game_boy), 96 / 84.0f, { 163, 163, 166, 255 }, { 85, 105, 42, 255 } },
    [LOOK_CARTRIDGE_GAME_BOY_COLOR] = { game_boy, COUNT(game_boy), 96 / 84.0f, { 122, 99, 176, 255 }, { 27, 116, 128, 255 } },
    [LOOK_CARTRIDGE_MASTER_SYSTEM] = { master_system, COUNT(master_system), 88 / 132.0f, { 43, 43, 51, 255 }, { 29, 86, 176, 255 } },
    [LOOK_CARTRIDGE_GAME_GEAR] = { game_gear, COUNT(game_gear), 92 / 98.0f, { 51, 51, 59, 255 }, { 26, 114, 87, 255 } },
};

const look_shape_t *look_cartridge_shape (look_cartridge_t cartridge) {
    return &shapes[cartridge];
}

float look_cartridge_height (look_cartridge_t cartridge) {
    return shapes[cartridge].height;
}

area_t look_draw_cartridge (look_cartridge_t cartridge, float x, float bottom, float w, color_t shell, color_t label) {
    const look_shape_t *shape = &shapes[cartridge];
    float h = w * shape->height, left = x - (w / 2), top = bottom - h;
    color_t body = shell.a ? shell : shape->body;
    color_t edge = look_mix(body, shell.a ? RGBA32(255, 255, 255, 255) : RGBA32(0, 0, 0, 255), 0.6f);
    color_t rib = look_mix(body, look_luma(body) > 0.3f ? RGBA32(0, 0, 0, 255) : RGBA32(255, 255, 255, 255), 0.3f);
    area_t inside = { 0 };
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < shape->count; i++) {
            const look_plate_t *p = &shape->plates[i];
            if (pass == 0 && p->kind != PLATE_BODY) {
                break;
            }
            for (int j = 0; j < MAX(1, p->repeat); j++) {
                float y = p->y0 + (j * p->step);
                area_t area = look_area(left + (w * p->x0 / 100), top + (h * y / 100), w * (p->x1 - p->x0) / 100, fmaxf(1.0f, h * (p->y1 - p->y0) / 100));
                if (pass == 0) {
                    look_rect((area_t) { area.x0 - 1, area.y0 - 1, area.x1 + 1, area.y1 + 1 }, edge);
                } else {
                    look_rect(area, p->kind == PLATE_BODY ? body : p->kind == PLATE_RIB ? rib : label);
                }
                inside = area;
            }
        }
    }
    // The label is the last one.
    int strip = MAX(5, (int)(h / 18));
    look_rect((area_t) { inside.x0, inside.y0, inside.x1, inside.y0 + strip }, shape->strip);
    inside.y0 += strip;
    return inside;
}
