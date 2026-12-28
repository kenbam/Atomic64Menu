/**
 * @file cartridge_model.c
 * @brief A Game Pak in 3D, in millimeters
 * @ingroup menu
 *
 * Measured from photos. The shape is convex, so details are drawn on top of it and nothing needs a depth buffer.
 */

#include <math.h>
#include <string.h>

#include "cartridge_model.h"
#include "utils/utils.h"

#define SEAM_X          (33.6f)     // Between the middle and the sides
#define FRONT_Z         (CARTRIDGE_DEPTH / 2)
#define LIFT            (0.12f)     // Of details above the surface
#define COLUMNS         (19)
#define ROWS            (5)
#define LABEL_X         (28.6f)
#define LABEL_BOTTOM    (6.5f)
#define LABEL_TOP       (70.6f)
#define SCAN_MM         (0.734f)    // Size of a pixel
#define SCAN_WIDTH      (158)
#define SCAN_HEIGHT     (158)       // Lower ones have the cartridge in the middle too, with less around it
#define SCAN_HEIGHT_MIN (107)
#define SCAN_BOTTOM     (132)       // Line of the bottom edge
#define CONTACTS        (25)

static const material_t plastic = { .ambient = 0.50f, .diffuse = 0.60f, .shine = 0.22f, .sharpness = 4 };
static const float scan_light = 0.955f;     // The plastic next to the label is a little darker than where cartridge_model_find_shell() looks
static const vec3_t front = { 0, 0, 1 };

/** North American games that were sold in colored plastic, some of them also in gray. A scan is used first. */
static const struct {
    uint32_t color;
    const char *codes;
} colored_games[] = {
    { 0xC02020, "NAS NCO NJA NQC NSL NSU" },   // Red
    { 0xF0B020, "NDO NJM NTQ" },   // Yellow
    { 0x281890, "NB4 NFL NHT NO7 NTF NWV" },   // Blue
    { 0x007848, "N32 NAC NBQ NY2" },   // Green
    { 0xB09040, "NP3 NZS" },   // Gold
    { 0x1C1C1E, "N2M N3T NAR NAY NCE NFG NJQ NPU NR6 NRK NRO NRW NSY NT2 NTK NW4 NWI NWQ NWX NZO" },   // Black
};

static surface_point_t half[ROWS * COLUMNS];
// The front without what is always behind the label. The lower part is as wide as the grid, so that it is one with the rest.
#define HOLE_X      (28.0f)
#define HOLE_BOTTOM (7.2f)
#define HOLE_TOP    (69.4f)
#define SEAM_COLUMN (7)
#define PANEL       (7)     // Columns between the seams, with those of the hole
static surface_point_t beside[2][(SEAM_COLUMN + 1) * 2], above[PANEL * 2], below[PANEL * 2], next_to[2][4];
static bool half_ready = false;


color_t cartridge_model_get_shell (const char game_code[4]) {
    char code[4] = { game_code[0], game_code[1], game_code[2], '\0' };
    for (size_t i = 0; code[0] == 'N' && game_code[3] == 'E' && i < sizeof(colored_games) / sizeof(colored_games[0]); i++) {
        // The spaces between the codes never match, because the code starts with an N and has 3 characters.
        if (strlen(code) == 3 && strstr(colored_games[i].codes, code)) {
            uint32_t c = colored_games[i].color;
            return RGBA32(c >> 16, (c >> 8) & 0xFF, c & 0xFF, 0xFF);
        }
    }
    return RGBA32(0x92, 0x92, 0x98, 0xFF);
}

bool cartridge_model_is_scan (const surface_t *image) {
    return image->width == SCAN_WIDTH && image->height >= SCAN_HEIGHT_MIN;
}

color_t cartridge_model_find_shell (const surface_t *scan) {
    int x = scan->width / 9, y = scan->height * 6 / 10;
    color_t c = color_from_packed16(((uint16_t *)(scan->buffer + (y * scan->stride)))[x]);
    // The scans are of clean plastic without light on it, and black would show no shape at all.
    return RGBA32(MAX(c.r, 0x1C), MAX(c.g, 0x1C), MAX(c.b, 0x1E), 0xFF);
}

/** Height of the curved top. */
static float top_at (float x) {
    float t = x / (CARTRIDGE_WIDTH / 2);
    return CARTRIDGE_HEIGHT - (11.0f * t * t);
}

static surface_point_t between (const surface_point_t *a, const surface_point_t *b, float t) {
    #define MIX(what) { a->what.x + ((b->what.x - a->what.x) * t), a->what.y + ((b->what.y - a->what.y) * t), a->what.z + ((b->what.z - a->what.z) * t) }
    return (surface_point_t) { .position = MIX(position), .normal = MIX(normal) };
    #undef MIX
}

/** The last row of the grid, cut into pieces around the label. */
static void make_frame (void) {
    const surface_point_t *rows[2] = { &half[(ROWS - 2) * COLUMNS], &half[(ROWS - 1) * COLUMNS] };
    surface_point_t panel[4][PANEL];
    for (int i = 0; i < PANEL; i++) {
        // The second and the last but one are at the sides of the hole.
        static const int columns[PANEL] = { 0, 0, 1, 2, 3, 3, 4 };
        float t = i == 1 ? (SEAM_X - HOLE_X) / (SEAM_X - 16.0f) : i == PANEL - 2 ? (HOLE_X - 16.0f) / (SEAM_X - 16.0f) : 0.0f;
        int column = SEAM_COLUMN + columns[i];
        surface_point_t high = between(&rows[0][column], &rows[0][column + 1], t), low = between(&rows[1][column], &rows[1][column + 1], t);
        float height = high.position.y - low.position.y;
        panel[0][i] = high;
        panel[1][i] = between(&high, &low, fmaxf(0.0f, high.position.y - HOLE_TOP) / height);
        panel[2][i] = between(&high, &low, (high.position.y - HOLE_BOTTOM) / height);
        panel[3][i] = low;
    }
    memcpy(above, panel[0], sizeof(above));
    memcpy(below, panel[2], sizeof(below));
    for (int row = 0; row < 2; row++) {
        for (int side = 0; side < 2; side++) {
            memcpy(&beside[side][row * (SEAM_COLUMN + 1)], &rows[row][side * (COLUMNS - 1 - SEAM_COLUMN)], sizeof(beside[0]) / 2);
            memcpy(&next_to[side][row * 2], &panel[1 + row][side * (PANEL - 2)], sizeof(next_to[0]) / 2);
        }
    }
}

/** The front half: from the seam in the middle of the top over the edge and down, from the left side to the right. */
static void make_half (void) {
    static const float section[(COLUMNS / 2) + 1][2] = {
        { 58.0f, 0.0f }, { 58.0f, 6.9f }, { 57.4f, 8.2f }, { 56.2f, 8.8f }, { 54.6f, 8.9f }, { 45.0f, 8.9f }, { SEAM_X + 0.6f, 8.9f }, { SEAM_X, FRONT_Z }, { 16.0f, FRONT_Z }, { 0.0f, FRONT_Z },
    };
    static const float edge[ROWS][2] = {
        // Distance to the top, part of the depth. After that parts of the height.
        { 0.0f, 0.0f }, { 0.0f, 0.80f }, { 0.7f, 0.96f }, { 2.2f, 1.0f }, { 0.0f, 1.0f },
    };
    for (int row = 0; row < ROWS; row++) {
        for (int i = 0; i < COLUMNS; i++) {
            const float *p = section[i < COLUMNS / 2 ? i : COLUMNS - 1 - i];
            float x = i < COLUMNS / 2 ? -p[0] : p[0];
            float top = top_at(x);
            float y = row < ROWS - 1 ? top - edge[row][0] : top * edge[row][0];
            half[(row * COLUMNS) + i].position = (vec3_t) { x * (1.0f - (0.03f * y / CARTRIDGE_HEIGHT)), y, p[1] * edge[row][1] };
        }
    }
    scene3d_find_normals(half, COLUMNS, ROWS);
    make_frame();
    half_ready = true;
}

static color_t shade (color_t c, float amount) {
    return RGBA32(MIN(255, (int)(c.r * amount)), MIN(255, (int)(c.g * amount)), MIN(255, (int)(c.b * amount)), 0xFF);
}

static void circle (const pose_t *pose, float x, float y, float radius, float z, color_t color) {
    vec3_t points[10];
    for (int i = 0; i < 10; i++) {
        float a = i * 2.0f * (float)M_PI / 10;
        points[i] = (vec3_t) { x + (radius * cosf(a)), y + (radius * sinf(a)), z };
    }
    scene3d_polygon(pose, points, 10, front, color);
}

/** Where the two halves meet. */
static void draw_seam (const pose_t *pose, color_t color) {
    const vec3_t up = { 0, 1, 0 };
    for (int i = 0; i < 12; i++) {
        float x0 = (i - 6) * 9.3f, x1 = x0 + 9.3f, y0 = top_at(x0) + 0.1f, y1 = top_at(x1) + 0.1f;
        scene3d_polygon(pose, (vec3_t[]) { { x0, y0, 0.7f }, { x1, y1, 0.7f }, { x1, y1, -0.7f }, { x0, y0, -0.7f } }, 4, up, color);
    }
}

/** What the front and the back have in common. */
static void draw_half (const pose_t *pose, color_t shell, bool has_hole) {
    color_t dark = shade(shell, 0.62f), soft = shade(shell, 0.86f), bright = shade(shell, 1.14f);
    if (has_hole) {
        scene3d_grid(pose, half, COLUMNS, ROWS - 1, shell);
        scene3d_grid(pose, above, PANEL, 2, shell);
        scene3d_grid(pose, below, PANEL, 2, shell);
        for (int side = 0; side < 2; side++) {
            scene3d_grid(pose, beside[side], SEAM_COLUMN + 1, 2, shell);
            scene3d_grid(pose, next_to[side], 2, 2, shell);
        }
    } else {
        scene3d_grid(pose, half, COLUMNS, ROWS, shell);
    }

    for (int side = -1; side <= 1; side += 2) {
        float x = side * SEAM_X, top = top_at(x), low = x, high = x * 0.971f;
        // The step to the middle part: a soft shadow with a darker line in it, and light on the edge
        const struct { float x, width; color_t color; } groove[] = { { 0, 2.2f, soft }, { 0, 0.7f, dark }, { 1.3f, 0.5f, bright } };
        for (int i = 0; i < 3; i++) {
            float dx = groove[i].x, width = groove[i].width;
            scene3d_line(pose, (vec3_t) { low + dx, 0, FRONT_Z + LIFT }, (vec3_t) { high + dx, top - 2.4f, FRONT_Z + LIFT }, width, front, groove[i].color);
            if (dx > 0.0f) {
                continue;
            }
            scene3d_line(pose, (vec3_t) { high + dx, top - 2.4f, FRONT_Z + LIFT }, (vec3_t) { high + dx, top + 0.1f, 7.0f }, width, (vec3_t) { 0, 0.7f, 0.7f }, groove[i].color);
            scene3d_line(pose, (vec3_t) { high + dx, top + 0.1f, 7.0f }, (vec3_t) { high + dx, top + 0.1f, 0 }, width, (vec3_t) { 0, 1, 0 }, groove[i].color);
        }

        // The flat grip at the bottom corner
        float in = side * 48.5f, out = side * 56.0f, z = 8.9f + LIFT;
        scene3d_rectangle(pose, MIN(in, out), 0, MAX(in, out), 21.0f, z, shade(shell, 0.92f));
        scene3d_line(pose, (vec3_t) { in, 0, z }, (vec3_t) { in, 18.5f, z }, 0.8f, front, dark);
        scene3d_line(pose, (vec3_t) { in, 18.5f, z }, (vec3_t) { in + (side * 2.0f), 21.0f, z }, 0.8f, front, dark);
        scene3d_line(pose, (vec3_t) { in + (side * 2.0f), 21.0f, z }, (vec3_t) { out, 21.0f, z }, 0.8f, front, dark);
    }
}

static void draw_bottom (const pose_t *pose, color_t shell, bool close) {
    const vec3_t down = { 0, -1, 0 };
    #define FLOOR(x0, z0, x1, z1, y, color) scene3d_polygon(pose, \
        (vec3_t[]) { { x0, y, z0 }, { x1, y, z0 }, { x1, y, z1 }, { x0, y, z1 } }, 4, down, color)
    // It has the same edge as the two halves
    const surface_point_t *last = &half[(ROWS - 1) * COLUMNS];
    surface_point_t plate[2 * COLUMNS];
    for (int i = 0; i < COLUMNS; i++) {
        vec3_t p = last[i].position;
        plate[i] = (surface_point_t) { { p.x, 0, p.z }, down };
        plate[COLUMNS + i] = (surface_point_t) { { p.x, 0, -p.z }, down };
    }
    scene3d_grid(pose, plate, COLUMNS, 2, shade(shell, 0.9f));

    // The opening, with a slope around it
    FLOOR(-SEAM_X, -7.8f, SEAM_X, 7.8f, -0.1f, shade(shell, 0.62f));
    FLOOR(-SEAM_X + 1.2f, -6.6f, SEAM_X - 1.2f, 6.6f, -0.2f, RGBA32(0x16, 0x16, 0x18, 0xFF));
    // The board, with its contacts on both sides
    const color_t gold = RGBA32(0xD0, 0xA0, 0x48, 0xFF), between = RGBA32(0x7C, 0x66, 0x34, 0xFF);
    for (int side = -1; side <= 1; side += 2) {
        FLOOR(-29.4f, MIN(side * 0.8f, side * 2.8f), 29.4f, MAX(side * 0.8f, side * 2.8f), -0.3f, between);
        for (int i = 0; close && i < CONTACTS; i++) {
            float x = -28.9f + (i * 2.35f);
            FLOOR(x, MIN(side * 0.8f, side * 2.8f), x + 1.5f, MAX(side * 0.8f, side * 2.8f), -0.4f, gold);
        }
    }
    FLOOR(-30.4f, -0.8f, 30.4f, 0.8f, -0.4f, RGBA32(0x1C, 0x58, 0x36, 0xFF));
    for (int side = -1; side <= 1; side += 2) {
        float x = side * 46.0f;
        FLOOR(x - 5.0f, -4.0f, x + 5.0f, 4.0f, -0.1f, shade(shell, 0.62f));
        FLOOR(x - 4.2f, -3.2f, x + 4.2f, 3.2f, -0.2f, shade(shell, 0.34f));
    }
    #undef FLOOR
}

static void draw_label (const pose_t *pose, const cartridge_look_t *look) {
    const float z = FRONT_Z + LIFT;
    if (look->scan) {
        // With a little of the plastic around it, which has the edge of the recess
        int s0 = 38, s1 = 121, t0 = 35, t1 = 126;
        float x = (s1 - s0) * SCAN_MM / 2, top = (SCAN_BOTTOM - t0) * SCAN_MM, bottom = (SCAN_BOTTOM - t1) * SCAN_MM;
        scene3d_begin_images();
        int up = (SCAN_HEIGHT - look->scan->height) / 2;
        scene3d_image(pose, (vec3_t[]) { { -x, top, z }, { x, top, z }, { -x, bottom, z } }, front, look->scan, s0, t0 - up, s1, t1 - up);
        return;
    }
    color_t dark = shade(look->shell, 0.55f);
    scene3d_rectangle(pose, -LABEL_X - 0.8f, LABEL_BOTTOM - 0.8f, LABEL_X + 0.8f, LABEL_TOP + 0.8f, z, dark);
    if (look->cover) {
        // Boxes are wide and labels are not. Without the strip at the right of the box, a little narrower.
        const surface_t *c = look->cover;
        bool wide = c->width > c->height;
        int s0 = wide ? c->width * 4 / 100 : 0, s1 = wide ? c->width * 84 / 100 : c->width;
        scene3d_begin_images();
        scene3d_image(pose, (vec3_t[]) { { -LABEL_X, LABEL_TOP, z }, { LABEL_X, LABEL_TOP, z }, { -LABEL_X, LABEL_BOTTOM, z } },
            front, c, s0, 0, s1, wide ? c->height : c->height * 85 / 100);
        scene3d_begin_plain();
    }
    // Round corners
    const float r = 3.4f;
    for (int i = 0; i < 4; i++) {
        float sx = i & 1 ? 1 : -1, sy = i & 2 ? 1 : -1;
        float x = sx * (LABEL_X + 0.1f), y = sy > 0 ? LABEL_TOP + 0.1f : LABEL_BOTTOM - 0.1f;
        vec3_t corner = { x, y, z }, points[5];
        for (int k = 0; k < 5; k++) {
            float a = k * (float)M_PI / 8;
            points[k] = (vec3_t) { x - (sx * r * (1.0f - sinf(a))), y - (sy * r * (1.0f - cosf(a))), z };
        }
        for (int k = 0; k < 4; k++) {
            bool swap = sx * sy > 0;
            scene3d_polygon(pose, (vec3_t[]) { corner, points[swap ? k : k + 1], points[swap ? k + 1 : k] }, 3, front, dark);
        }
    }
}

static void draw_back (const pose_t *pose, color_t shell, bool close) {
    const float z = FRONT_Z + LIFT;
    color_t dark = shade(shell, 0.74f), ink = RGBA32(0xC8, 0xC8, 0xD0, 0xFF);
    // The label with the small print
    scene3d_rectangle(pose, -38.5f, 14.0f, 38.5f, 51.5f, z, RGBA32(0x50, 0x52, 0x5C, 0xFF));
    scene3d_rectangle(pose, -36.0f, 45.0f, -30.5f, 49.5f, z, ink);
    scene3d_rectangle(pose, -28.5f, 47.6f, -10.0f, 49.5f, z, ink);
    scene3d_rectangle(pose, -28.5f, 45.0f, -12.0f, 46.8f, z, ink);
    for (int i = 0; close && i < 9; i++) {
        float y = 40.5f - (i * 2.8f) - (i / 3 * 0.8f);
        scene3d_rectangle(pose, -36.0f, y, 34.0f - ((i * 23) % 31), y + 0.9f, z, RGBA32(0x94, 0x95, 0xA0, 0xFF));
    }
    // The raised oval for the name of the maker, and two screws
    for (int i = 0; i < 16; i++) {
        vec3_t p[2];
        for (int k = 0; k < 2; k++) {
            float a = ((i + k) % 16 + 0.5f) * (float)M_PI / 8;
            p[k] = (vec3_t) { (cosf(a) > 0 ? 11.0f : -11.0f) + (3.4f * cosf(a)), 63.0f + (3.4f * sinf(a)), z };
        }
        scene3d_line(pose, p[0], p[1], 0.7f, front, dark);
    }
    for (int side = -1; side <= 1; side += 2) {
        circle(pose, side * 32.6f, 65.0f, 2.6f, z, shade(shell, 0.4f));
        circle(pose, side * 32.6f, 65.0f, 1.6f, z, RGBA32(0xA8, 0x98, 0x88, 0xFF));
        scene3d_rectangle(pose, (side * 46.0f) - 4.5f, 0, (side * 46.0f) + 4.5f, 8.5f, z, shade(shell, 0.5f));
    }
}

/** The reflection is dark and only shows the lower part, so a block with a label is enough. */
static void draw_reflection (const pose_t *pose, const pose_t *back, color_t shell) {
    const float x = 58.0f, z = 8.9f, top = 45.0f;
    const color_t label = shade(shell, 0.45f);
    scene3d_polygon(pose, (vec3_t[]) { { -x, 0, -z }, { x, 0, -z }, { x, 0, z }, { -x, 0, z } }, 4, (vec3_t) { 0, -1, 0 }, shell);
    for (int side = -1; side <= 1; side += 2) {
        scene3d_polygon(pose, (vec3_t[]) { { side * x, 0, side * z }, { side * x, 0, -side * z }, { side * x, top, -side * z }, { side * x, top, side * z } },
            4, (vec3_t) { side, 0, 0 }, shell);
    }
    scene3d_rectangle(back, -x, 0, x, top, z, shell);
    scene3d_rectangle(back, -38.5f, 14.0f, 38.5f, top, z, label);
    scene3d_rectangle(pose, -x, 0, x, top, z, shell);
    scene3d_rectangle(pose, -LABEL_X, LABEL_BOTTOM, LABEL_X, top, z, label);
}

/** Without the edges and the back, nothing of the back half is on the screen. */
static bool is_edge_visible (const pose_t *pose) {
    const float x = CARTRIDGE_WIDTH / 2;
    return scene3d_get_facing(pose, (vec3_t) { -x, 0, 0 }, (vec3_t) { -1, 0, 0 }) > 0.0f || scene3d_get_facing(pose, (vec3_t) { x, 0, 0 }, (vec3_t) { 1, 0, 0 }) > 0.0f ||
        scene3d_get_facing(pose, (vec3_t) { 0, top_at(x), 0 }, (vec3_t) { 0, 1, 0 }) > 0.0f;
}

void cartridge_model_draw (const pose_t *pose, const cartridge_look_t *look) {
    if (!half_ready) {
        make_half();
    }
    pose_t back = *pose;
    for (int i = 0; i < 3; i++) {
        back.rotation[i][0] = -back.rotation[i][0];
        back.rotation[i][2] = -back.rotation[i][2];
    }
    material_t material = plastic;
    material.ambient += look->reading_light * (scan_light - scene3d_get_light(front, &plastic));
    material.shine *= 1.0f - look->reading_light;
    scene3d_set_material(&material);
    scene3d_begin_plain();
    if (scene3d_is_mirrored()) {
        draw_reflection(pose, &back, look->shell);
        return;
    }
    // Fine details flicker when they are seen from the side.
    float facing = scene3d_get_facing(pose, (vec3_t) { 0, 0, 0 }, (vec3_t) { 0, -1, 0 });
    if (facing > 0.0f) {
        draw_bottom(pose, look->shell, facing > 0.35f);
    }
    facing = scene3d_get_facing(&back, (vec3_t) { 0, 0, FRONT_Z }, front);
    if (facing > 0.0f || is_edge_visible(pose)) {
        draw_half(&back, look->shell, false);
    }
    if (facing > 0.0f) {
        draw_back(&back, look->shell, facing > 0.35f);
    }
    facing = scene3d_get_facing(pose, (vec3_t) { 0, 0, FRONT_Z }, front);
    draw_half(pose, look->shell, facing > 0.35f);     // From the side one could look under the label
    draw_seam(pose, shade(look->shell, 0.62f));
    if (!look->is_label_covered && facing > 0.0f) {
        draw_label(pose, look);
    }
}
