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
#define FRONT_Z         (9.6f)
#define LIFT            (0.12f)     // Of details above the surface
#define COLUMNS         (19)
#define ROWS            (8)
#define LABEL_X         (28.6f)
#define LABEL_BOTTOM    (6.5f)
#define LABEL_TOP       (70.6f)
#define SCAN_MM         (0.734f)    // Size of a pixel
#define SCAN_BOTTOM     (132)       // Line of the bottom edge
#define CONTACTS        (25)

static const material_t plastic = { .ambient = 0.50f, .diffuse = 0.60f, .shine = 0.30f, .sharpness = 4 };
static const vec3_t front = { 0, 0, 1 };

/** North American games in colored plastic without a scan on most cards. The scan is used when there is one. */
static const struct {
    char code[4];
    uint32_t color;
} colored_games[] = {
    { "NQC", 0xC02020 }, { "NSL", 0xC02020 }, { "NSU", 0xC02020 },                          // Red
    { "NTQ", 0xF0B020 }, { "NDO", 0xF0B020 }, { "NJM", 0xF0B020 },                          // Yellow
    { "NTF", 0x281890 }, { "NWV", 0x281890 },                                               // Blue
    { "NY2", 0x007848 },                                                                    // Green
    { "NZS", 0xB09040 },                                                                    // Gold
    { "NR6", 0x1C1C1E }, { "NRK", 0x1C1C1E }, { "NRO", 0x1C1C1E }, { "NRW", 0x1C1C1E },     // Black
    { "NSY", 0x1C1C1E }, { "NT2", 0x1C1C1E }, { "NTK", 0x1C1C1E }, { "NW4", 0x1C1C1E },
    { "NWI", 0x1C1C1E }, { "NWQ", 0x1C1C1E }, { "NWX", 0x1C1C1E }, { "NZO", 0x1C1C1E },
};

static surface_point_t half[ROWS * COLUMNS];
static bool half_ready = false;


color_t cartridge_model_get_shell (const char game_code[4]) {
    for (size_t i = 0; game_code[3] == 'E' && i < sizeof(colored_games) / sizeof(colored_games[0]); i++) {
        if (memcmp(colored_games[i].code, game_code, 3) == 0) {
            uint32_t c = colored_games[i].color;
            return RGBA32(c >> 16, (c >> 8) & 0xFF, c & 0xFF, 0xFF);
        }
    }
    return RGBA32(0x92, 0x92, 0x98, 0xFF);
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

/** The front half: from the seam in the middle of the top over the edge and down, from the left side to the right. */
static void make_half (void) {
    static const float section[(COLUMNS / 2) + 1][2] = {
        { 58.0f, 0.0f }, { 58.0f, 4.6f }, { 57.4f, 6.9f }, { 55.8f, 8.4f }, { 53.0f, 9.1f },
        { 44.0f, 9.2f }, { SEAM_X + 0.6f, 9.2f }, { SEAM_X, FRONT_Z }, { 16.0f, FRONT_Z }, { 0.0f, FRONT_Z },
    };
    static const float edge[ROWS][2] = {
        // Distance to the top, part of the depth. After that parts of the height.
        { 0.0f, 0.0f }, { 0.0f, 0.70f }, { 0.35f, 0.86f }, { 1.2f, 0.96f }, { 2.8f, 1.0f }, { 0.66f, 1.0f }, { 0.33f, 1.0f }, { 0.0f, 1.0f },
    };
    for (int row = 0; row < ROWS; row++) {
        for (int i = 0; i < COLUMNS; i++) {
            const float *p = section[i < COLUMNS / 2 ? i : COLUMNS - 1 - i];
            float x = i < COLUMNS / 2 ? -p[0] : p[0];
            float top = top_at(x);
            float y = row < 5 ? top - edge[row][0] : top * edge[row][0];
            half[(row * COLUMNS) + i].position = (vec3_t) { x * (1.0f - (0.03f * y / CARTRIDGE_HEIGHT)), y, p[1] * edge[row][1] };
        }
    }
    scene3d_find_normals(half, COLUMNS, ROWS);
    half_ready = true;
}

static color_t shade (color_t c, float amount) {
    return RGBA32(MIN(255, (int)(c.r * amount)), MIN(255, (int)(c.g * amount)), MIN(255, (int)(c.b * amount)), 0xFF);
}

static void rectangle (const pose_t *pose, float x0, float y0, float x1, float y1, float z, color_t color) {
    scene3d_polygon(pose, (vec3_t[]) { { x0, y0, z }, { x1, y0, z }, { x1, y1, z }, { x0, y1, z } }, 4, front, color);
}

static void circle (const pose_t *pose, float x, float y, float radius, float z, color_t color) {
    vec3_t points[10];
    for (int i = 0; i < 10; i++) {
        float a = i * 2.0f * (float)M_PI / 10;
        points[i] = (vec3_t) { x + (radius * cosf(a)), y + (radius * sinf(a)), z };
    }
    scene3d_polygon(pose, points, 10, front, color);
}

/** What the front and the back have in common. */
static void draw_half (const pose_t *pose, color_t shell) {
    color_t dark = shade(shell, 0.42f), soft = shade(shell, 0.84f), bright = shade(shell, 1.18f);
    scene3d_grid(pose, half, COLUMNS, ROWS, shell);

    for (int i = 0; i < COLUMNS - 1; i++) {
        // Where the two halves meet
        vec3_t a = half[i].position, b = half[i + 1].position;
        if (b.x > a.x + 0.1f) {
            scene3d_polygon(pose, (vec3_t[]) { { a.x, a.y + 0.05f, 0.45f }, { b.x, b.y + 0.05f, 0.45f }, { b.x, b.y + 0.05f, 0 }, { a.x, a.y + 0.05f, 0 } },
                4, (vec3_t) { 0, 1, 0 }, dark);
        }
    }

    for (int side = -1; side <= 1; side += 2) {
        float x = side * SEAM_X, top = top_at(x), low = x * 1.0f, high = x * 0.971f;
        // The groove beside the middle part, with light on its far edge
        scene3d_line(pose, (vec3_t) { low, 0, FRONT_Z + LIFT }, (vec3_t) { high, top - 2.4f, FRONT_Z + LIFT }, 0.9f, front, dark);
        scene3d_line(pose, (vec3_t) { low + 0.8f, 0, FRONT_Z + LIFT }, (vec3_t) { high + 0.8f, top - 2.4f, FRONT_Z + LIFT }, 0.5f, front, bright);
        scene3d_line(pose, (vec3_t) { high, top + 0.1f, 7.0f }, (vec3_t) { high, top + 0.1f, 0 }, 0.9f, (vec3_t) { 0, 1, 0 }, dark);
        scene3d_line(pose, (vec3_t) { high, top - 2.4f, FRONT_Z + LIFT }, (vec3_t) { high, top + 0.1f, 7.0f }, 0.9f, (vec3_t) { 0, 0.7f, 0.7f }, dark);

        // The flat grip at the bottom corner
        float in = side * 48.5f, out = side * 56.0f, z = 9.2f + LIFT;
        rectangle(pose, MIN(in, out), 0, MAX(in, out), 21.0f, z, soft);
        scene3d_line(pose, (vec3_t) { in, 0, z }, (vec3_t) { in, 18.5f, z }, 0.7f, front, dark);
        scene3d_line(pose, (vec3_t) { in, 18.5f, z }, (vec3_t) { in + (side * 2.0f), 21.0f, z }, 0.7f, front, dark);
        scene3d_line(pose, (vec3_t) { in + (side * 2.0f), 21.0f, z }, (vec3_t) { out, 21.0f, z }, 0.7f, front, dark);
    }
}

static void draw_bottom (const pose_t *pose, color_t shell) {
    const vec3_t down = { 0, -1, 0 };
    #define FLOOR(x0, z0, x1, z1, y, color) scene3d_polygon(pose, \
        (vec3_t[]) { { x0, y, z0 }, { x1, y, z0 }, { x1, y, z1 }, { x0, y, z1 } }, 4, down, color)
    vec3_t outline[12] = {
        { -58, 0, -4.6f }, { -55.8f, 0, -8.4f }, { -53, 0, -9.2f }, { 53, 0, -9.2f }, { 55.8f, 0, -8.4f }, { 58, 0, -4.6f },
        { 58, 0, 4.6f }, { 55.8f, 0, 8.4f }, { 53, 0, 9.2f }, { -53, 0, 9.2f }, { -55.8f, 0, 8.4f }, { -58, 0, 4.6f },
    };
    scene3d_polygon(pose, outline, 12, down, shade(shell, 0.9f));
    FLOOR(-SEAM_X + 1.0f, -7.4f, SEAM_X - 1.0f, 7.4f, -0.1f, RGBA32(0x12, 0x12, 0x14, 0xFF));
    // The board, with its contacts on both sides
    FLOOR(-30.0f, -0.9f, 30.0f, 0.9f, -0.2f, RGBA32(0x18, 0x60, 0x38, 0xFF));
    for (int i = 0; i < CONTACTS; i++) {
        float x = -28.8f + (i * 2.35f);
        FLOOR(x, 0.9f, x + 1.5f, 3.4f, -0.2f, RGBA32(0xE8, 0xB0, 0x48, 0xFF));
        FLOOR(x, -3.4f, x + 1.5f, -0.9f, -0.2f, RGBA32(0xE8, 0xB0, 0x48, 0xFF));
    }
    for (int side = -1; side <= 1; side += 2) {
        float x = side * 46.0f;
        FLOOR(x - 5.0f, -4.0f, x + 5.0f, 4.0f, -0.1f, shade(shell, 0.4f));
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
        scene3d_image(pose, (vec3_t[]) { { -x, top, z }, { x, top, z }, { -x, bottom, z } }, front, look->scan, s0, t0, s1, t1);
        return;
    }
    color_t dark = shade(look->shell, 0.55f);
    rectangle(pose, -LABEL_X - 0.8f, LABEL_BOTTOM - 0.8f, LABEL_X + 0.8f, LABEL_TOP + 0.8f, z, dark);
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

static void draw_back (const pose_t *pose, color_t shell) {
    const float z = FRONT_Z + LIFT;
    color_t dark = shade(shell, 0.62f), ink = RGBA32(0xC8, 0xC8, 0xD0, 0xFF);
    // The label with the small print
    rectangle(pose, -38.5f, 14.0f, 38.5f, 51.5f, z, RGBA32(0x50, 0x52, 0x5C, 0xFF));
    rectangle(pose, -36.0f, 45.0f, -30.5f, 49.5f, z, ink);
    rectangle(pose, -28.5f, 47.6f, -10.0f, 49.5f, z, ink);
    rectangle(pose, -28.5f, 45.0f, -12.0f, 46.8f, z, ink);
    for (int i = 0; i < 9; i++) {
        float y = 40.5f - (i * 2.8f) - (i / 3 * 0.8f);
        rectangle(pose, -36.0f, y, 34.0f - ((i * 23) % 31), y + 0.9f, z, RGBA32(0x94, 0x95, 0xA0, 0xFF));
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
        rectangle(pose, (side * 46.0f) - 4.5f, 0, (side * 46.0f) + 4.5f, 8.5f, z, shade(shell, 0.5f));
    }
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
    scene3d_set_material(&plastic);
    scene3d_begin_plain();
    draw_bottom(pose, look->shell);
    draw_half(&back, look->shell);
    draw_back(&back, look->shell);
    draw_half(pose, look->shell);
    draw_label(pose, look);
}
