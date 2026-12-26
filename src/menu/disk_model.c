/**
 * @file disk_model.c
 * @brief A 64DD disk in 3D, in millimeters
 * @ingroup menu
 *
 * Measured from photos. The front has a raised rail on both sides, a raised tongue at both ends and a rim at the
 * end that stays outside, with the label lower between them. It is drawn from the lowest part to the highest, so that nothing needs a depth buffer.
 */

#include <math.h>

#include "disk_model.h"
#include "utils/utils.h"

#define X               (DISK_WIDTH / 2)
#define Y               (DISK_LENGTH / 2)
#define Z               (DISK_THICKNESS / 2)
#define FLOOR_Z         (2.2f)      // Between the rails
#define RAIL_X          (42.0f)     // The flat part of a rail starts here
#define SLOPE_X         (34.0f)     // and its slope here
#define TONGUE_IN       (11.0f)      // Half of the width of the flat part, and with the slope around it
#define TONGUE_OUT      (18.0f)
#define RIM             (3.0f)
#define CORNER          (5.0f)
#define EDGE            (0.9f)
#define OVERLAP         (0.4f)      // Rounding leaves gaps between edges that only touch
#define LIFT            (0.12f)     // Of details above the surface
#define CLOSE_SCALE     (0.009f)    // From this size on, small details can be seen
#define LABEL_X         (29.5f)
#define LABEL_BOTTOM    (-15.5f)
#define LABEL_TOP       (17.0f)     // In the middle, it is lower at the sides
#define LABEL_ARCH      (4.0f)
#define LABEL_CORNER    (4.0f)
#define STRIP_X         (29.0f)     // The label on the edge
#define STRIP_BOTTOM    (-3.8f)
#define STRIP_TOP       (3.8f)

#define CORNER_POINTS   (3)
#define END_POINTS      (8)
#define OUTLINE         (4 * CORNER_POINTS + END_POINTS + 1)
#define WALL_ROWS       (4)
#define TONGUE_POINTS   (9)

static const material_t plastic = { .ambient = 0.52f, .diffuse = 0.58f, .shine = 0.20f, .sharpness = 4 };
static const vec3_t front = { 0, 0, 1 };

static surface_point_t wall[WALL_ROWS * OUTLINE];
static bool ready = false;


color_t disk_model_get_shell (bool development) {
    return development ? RGBA32(0x2C, 0x48, 0xA0, 0xFF) : RGBA32(0xAA, 0xAA, 0xAC, 0xFF);
}

static color_t shade (color_t c, float amount) {
    return RGBA32(MIN(255, (int)(c.r * amount)), MIN(255, (int)(c.g * amount)), MIN(255, (int)(c.b * amount)), 0xFF);
}

/** A line across the wall, at a point of the outline that faces nx, ny. */
static void add_wall (int i, float x, float y, float nx, float ny, float top) {
    const float section[WALL_ROWS][4] = {
        // Distance to the outline, height, and the direction outward and to the front
        { EDGE, top, 0.25f, 0.97f }, { 0, top - EDGE, 0.95f, 0.30f }, { 0, -Z + EDGE, 0.98f, -0.20f }, { EDGE, -Z, 0.35f, -0.94f },
    };
    for (int row = 0; row < WALL_ROWS; row++) {
        const float *s = section[row];
        wall[(row * OUTLINE) + i] = (surface_point_t) { { x - (nx * s[0]), y - (ny * s[0]), s[1] }, { nx * s[2], ny * s[2], s[3] } };
    }
}

/** Once around it, counterclockwise from the bottom left corner. Only the top end has the shape of the front. */
static void make_wall (void) {
    static const float end[END_POINTS][2] = {
        { -RAIL_X, Z }, { -SLOPE_X, FLOOR_Z }, { -TONGUE_OUT, FLOOR_Z }, { -TONGUE_IN, Z },
        { TONGUE_IN, Z }, { TONGUE_OUT, FLOOR_Z }, { SLOPE_X, FLOOR_Z }, { RAIL_X, Z },
    };
    int count = 0;
    for (int corner = 0; corner < 4; corner++) {
        float sx = corner == 1 || corner == 2 ? 1 : -1, sy = corner >= 2 ? 1 : -1;
        for (int i = 0; i < CORNER_POINTS; i++) {
            float a = (corner + 2 + (i / (float)(CORNER_POINTS - 1))) * (float)M_PI / 2, nx = cosf(a), ny = sinf(a);
            add_wall(count++, (sx * (X - CORNER)) + (CORNER * nx), (sy * (Y - CORNER)) + (CORNER * ny), nx, ny, Z);
        }
        for (int i = 0; i < END_POINTS && corner == 2; i++) {
            add_wall(count++, -end[i][0], Y, 0, 1, end[i][1]);
        }
    }
    for (int row = 0; row < WALL_ROWS; row++) {
        wall[(row * OUTLINE) + count] = wall[row * OUTLINE];
    }
    ready = true;
}

static void circle (const pose_t *pose, float x, float y, float radius, int count, float z, color_t color) {
    vec3_t points[16];
    for (int i = 0; i < count; i++) {
        float a = i * 2.0f * (float)M_PI / count;
        points[i] = (vec3_t) { x + (radius * cosf(a)), y + (radius * sinf(a)), z };
    }
    scene3d_polygon(pose, points, count, front, color);
}

static float label_top_at (float x) {
    float t = x / LABEL_X, y = LABEL_TOP - (LABEL_ARCH * t * t), corner = fabsf(x) - (LABEL_X - LABEL_CORNER);
    return y - (corner > 0.0f ? LABEL_CORNER - sqrtf(fmaxf(0.0f, (LABEL_CORNER * LABEL_CORNER) - (corner * corner))) : 0.0f);
}

static float label_bottom_at (float x) {
    float corner = fabsf(x) - (LABEL_X - LABEL_CORNER);
    return LABEL_BOTTOM + (corner > 0.0f ? LABEL_CORNER - sqrtf(fmaxf(0.0f, (LABEL_CORNER * LABEL_CORNER) - (corner * corner))) : 0.0f);
}

void disk_model_cut_label (int width, int height, color_t shell) {
    const float mm = 2 * LABEL_X / width, line = 0.6f / mm;
    const color_t dark = shade(shell, 0.70f);
    #define FILL(color, y0, y1) rdpq_set_fill_color(color); rdpq_fill_rectangle(i, y0, i + 1, y1)
    rdpq_set_mode_fill(shell);
    for (int i = 0; i < width; i++) {
        // The edge of the recess is as high as the step to the next column
        float x = (i + 0.5f) * mm - LABEL_X, out = fminf(LABEL_X, fabsf(x) + mm);
        float top = (LABEL_TOP - label_top_at(x)) / mm, bottom = (LABEL_TOP - label_bottom_at(x)) / mm;
        float next_top = (LABEL_TOP - label_top_at(out)) / mm, next_bottom = (LABEL_TOP - label_bottom_at(out)) / mm;
        bool side = LABEL_X - fabsf(x) < 0.6f;
        int inner_top = side ? next_top : top + fmaxf(line, next_top - top), inner_bottom = side ? inner_top : bottom - fmaxf(line, bottom - next_bottom);
        FILL(shell, 0, (int)top);
        FILL(shell, (int)bottom, height);
        FILL(dark, (int)top, MAX((int)top + 1, inner_top));
        FILL(dark, MAX(0, inner_bottom), (int)bottom);
    }
    #undef FILL
}

static void draw_label (const pose_t *pose, const disk_look_t *look) {
    const float z = FLOOR_Z + LIFT;
    if (look->label) {
        scene3d_begin_images();
        scene3d_image(pose, (vec3_t[]) { { -LABEL_X, LABEL_TOP, z }, { LABEL_X, LABEL_TOP, z }, { -LABEL_X, LABEL_BOTTOM, z } },
            front, look->label, 0, 0, look->label->width, look->label->height);
        scene3d_begin_plain();
    } else {
        scene3d_rectangle(pose, -LABEL_X, LABEL_BOTTOM, LABEL_X, LABEL_TOP - LABEL_ARCH, z, RGBA32(0xD8, 0xD8, 0xD4, 0xFF));
    }
}

/** The raised part at an end. It is the same shape at the other one, turned around. */
static void draw_tongue (const pose_t *pose, float end, float length, color_t shell) {
    surface_point_t slope[2 * TONGUE_POINTS];
    vec3_t top[TONGUE_POINTS];
    for (int i = 0; i < TONGUE_POINTS; i++) {
        float a = (float)M_PI * (i - 1) / (TONGUE_POINTS - 3), c = -cosf(a), s = sinf(a);
        bool tip = i == 0 || i == TONGUE_POINTS - 1;
        if (tip) {
            c = i == 0 ? -1.0f : 1.0f;
            s = 0.0f;
        }
        for (int row = 0; row < 2; row++) {
            float r = row ? TONGUE_OUT : TONGUE_IN, start = tip ? Y - (end > 0 ? EDGE : RIM) : Y - length + TONGUE_IN;
            slope[(row * TONGUE_POINTS) + i] = (surface_point_t) {
                { end * r * c, end * (start - (r * s)), row ? FLOOR_Z + LIFT : Z }, { end * c * 0.30f, -end * s * 0.30f, 0.954f },
            };
        }
        top[i] = slope[i].position;
    }
    scene3d_grid(pose, slope, TONGUE_POINTS, 2, shell);
    scene3d_polygon(pose, top, TONGUE_POINTS, front, shell);
}

static void draw_rail (const pose_t *pose, int side, color_t shell) {
    static const float section[4][3] = {
        // Distance to the middle, height, and how much it leans
        { SLOPE_X, FLOOR_Z, 0.05f }, { 36.2f, 2.8f, 0.28f }, { 39.8f, 4.5f, 0.28f }, { RAIL_X, Z, 0.05f },
    };
    surface_point_t slope[2 * 4];
    for (int i = 0; i < 4; i++) {
        const float *s = section[side > 0 ? i : 3 - i];
        for (int row = 0; row < 2; row++) {
            slope[(row * 4) + i] = (surface_point_t) { { side * s[0], row ? -Y + RIM : Y - EDGE, s[1] }, { -side * s[2], 0, sqrtf(1.0f - (s[2] * s[2])) } };
        }
    }
    scene3d_grid(pose, slope, 4, 2, shell);

    const float in = RAIL_X - OVERLAP;
    vec3_t top[2 + (2 * CORNER_POINTS)] = { { side * in, side * (Y - EDGE), Z }, { side * in, -side * (Y - EDGE), Z } };
    // The two corners on this side, which follow each other in the wall
    const int first = side > 0 ? CORNER_POINTS : (3 * CORNER_POINTS) + END_POINTS;
    for (int i = 0; i < 2 * CORNER_POINTS; i++) {
        int k = (first + i) % (OUTLINE - 1);
        top[2 + i] = wall[k].position;
    }
    scene3d_polygon(pose, top, 2 + (2 * CORNER_POINTS), front, shell);
}

static void draw_rim (const pose_t *pose, color_t shell) {
    const float y = -Y + RIM;
    for (int side = -1; side <= 1; side += 2) {
        const float in = side * TONGUE_IN, out = side * RAIL_X, low_in = side * TONGUE_OUT, low_out = side * SLOPE_X;
        vec3_t p[4] = { { MIN(in, out), y, Z }, { MAX(in, out), y, Z }, { MAX(low_in, low_out), y + 2.0f, FLOOR_Z }, { MIN(low_in, low_out), y + 2.0f, FLOOR_Z } };
        scene3d_polygon(pose, p, 4, (vec3_t) { 0, 0.58f, 0.81f }, shell);
    }
    scene3d_rectangle(pose, -RAIL_X, -Y + EDGE, RAIL_X, y, Z, shell);
}

static void draw_front (const pose_t *pose, const disk_look_t *look, bool close) {
    color_t dark = shade(look->shell, 0.72f);
    // It goes on below the parts around it, see OVERLAP
    scene3d_rectangle(pose, -X + CORNER, -Y + EDGE, X - CORNER, Y - (EDGE / 2), FLOOR_Z, look->shell);
    draw_label(pose, look);
    draw_tongue(pose, 1, 25.0f, look->shell);
    draw_tongue(pose, -1, 22.0f, look->shell);
    if (close) {
        // The arrow shows which way it goes in
        const float z = Z + LIFT;
        const vec3_t a = { -7.0f, Y - 12.0f, z }, b = { 0, Y - 6.0f, z }, c = { 7.0f, Y - 12.0f, z };
        scene3d_line(pose, a, b, 0.7f, front, dark);
        scene3d_line(pose, b, c, 0.7f, front, dark);
        scene3d_line(pose, c, a, 0.7f, front, shade(look->shell, 1.18f));
        for (int i = 0; i < 4; i++) {
            circle(pose, -6.0f + (i * 4.0f), -Y + 10.0f, 0.9f, 4, z, dark);
        }
    }
    draw_rail(pose, -1, look->shell);
    draw_rail(pose, 1, look->shell);
    draw_rim(pose, look->shell);
}

/** Seen from behind, with the metal shutter over the opening. */
static void draw_back (const pose_t *pose, color_t shell, bool close) {
    const float z = Z + LIFT;
    const color_t dark = shade(shell, 0.72f), metal = RGBA32(0x6A, 0x6A, 0x6E, 0xFF), print = RGBA32(0x44, 0x44, 0x48, 0xFF);
    vec3_t plate[4 * CORNER_POINTS];
    for (int i = 0; i < 4 * CORNER_POINTS; i++) {
        // Clockwise from the front is counterclockwise from here
        int k = (4 * CORNER_POINTS) - 1 - i;
        k += k >= 3 * CORNER_POINTS ? END_POINTS : 0;
        vec3_t p = wall[((WALL_ROWS - 1) * OUTLINE) + k].position;
        plate[i] = (vec3_t) { -p.x, p.y, Z };
    }
    scene3d_polygon(pose, plate, 4 * CORNER_POINTS, front, shell);

    // The shutter slides to the left in a shallow recess
    scene3d_rectangle(pose, -44.0f, Y - 56.0f, 9.0f, Y - EDGE, z, shade(shell, 0.93f));
    scene3d_line(pose, (vec3_t) { -44.0f, Y - 56.0f, z }, (vec3_t) { -44.0f, Y - EDGE, z }, 0.6f, front, dark);
    scene3d_line(pose, (vec3_t) { -44.0f, Y - 56.0f, z }, (vec3_t) { -18.0f, Y - 56.0f, z }, 0.6f, front, dark);
    const float low = Y - 62.0f, bend = Y - 21.0f, high = Y - 15.0f;
    scene3d_polygon(pose, (vec3_t[]) { { -18.6f, low - 0.6f, z }, { 9.6f, low - 0.6f, z }, { 9.6f, bend, z }, { -18.6f, bend, z } }, 4, front, dark);
    scene3d_polygon(pose, (vec3_t[]) { { -18, low, z }, { 9, low, z }, { 9, bend, z }, { -18, bend, z } }, 4, front, metal);
    scene3d_polygon(pose, (vec3_t[]) { { -18, bend, z }, { 9, bend, z }, { 13, high, z }, { -14, high, z } }, 4, front, metal);
    scene3d_polygon(pose, (vec3_t[]) { { -14, high, z }, { 13, high, z }, { 13, Y, z }, { -14, Y, z } }, 4, front, metal);

    const float left = -38.0f, right = 38.0f, bottom = -Y + 6.0f, top = -Y + 31.0f, cut = 2.0f;
    scene3d_polygon(pose, (vec3_t[]) {
        { left + cut, bottom, z }, { right - cut, bottom, z }, { right, bottom + cut, z }, { right, top - cut, z },
        { right - cut, top, z }, { left + cut, top, z }, { left, top - cut, z }, { left, bottom + cut, z },
    }, 8, front, print);
    for (int side = -1; side <= 1; side += 2) {
        circle(pose, side * 45.0f, 24.0f, 1.9f, 8, z, RGBA32(0x20, 0x20, 0x22, 0xFF));
    }
    if (!close) {
        return;
    }
    // Do not touch, and keep magnets away
    for (int i = 0; i < 2; i++) {
        float y = low + 12.5f + (i * 21.5f);
        circle(pose, -4.5f, y, 10.2f, 16, z, print);
        circle(pose, -4.5f, y, 8.4f, 16, z, metal);
        scene3d_line(pose, (vec3_t) { -10.8f, y + 6.3f, z }, (vec3_t) { 1.8f, y - 6.3f, z }, 1.8f, front, print);
    }
    // The small print
    const color_t ink = RGBA32(0xC4, 0xC4, 0xCA, 0xFF);
    scene3d_rectangle(pose, -20.0f, -Y + 25.4f, 0.0f, -Y + 28.6f, z, ink);
    for (int i = 0; i < 4; i++) {
        float y = -Y + 21.0f - (i * 3.6f);
        scene3d_rectangle(pose, -34.0f, y, -1.0f - ((i * 17) % 11), y + 1.1f, z, ink);
        scene3d_rectangle(pose, 4.0f, y, 34.0f - ((i * 13) % 15), y + 1.1f, z, ink);
    }
}

/** Where the two halves meet. */
static void draw_seam (const pose_t *pose, color_t color) {
    for (int i = 0; i < OUTLINE - 1; i++) {
        const surface_point_t *a = &wall[OUTLINE + i], *b = a + 1;
        if (i == (3 * CORNER_POINTS) - 1) {
            b += END_POINTS;    // The end is straight here
            i += END_POINTS;
        }
        vec3_t n = { (a->normal.x + b->normal.x) / 2, (a->normal.y + b->normal.y) / 2, 0 };
        float ax = a->position.x + (a->normal.x * LIFT), ay = a->position.y + (a->normal.y * LIFT);
        float bx = b->position.x + (b->normal.x * LIFT), by = b->position.y + (b->normal.y * LIFT);
        scene3d_polygon(pose, (vec3_t[]) { { ax, ay, -1.5f }, { bx, by, -1.5f }, { bx, by, -1.0f }, { ax, ay, -1.0f } }, 4, n, color);
    }
}

/** On the edge that stays outside of the drive. */
static void draw_strip (const pose_t *pose, const disk_look_t *look) {
    const vec3_t down = { 0, -1, 0 };
    const float y = -Y - LIFT, b = 0.35f;
    #define STRIP(grow, y, color) scene3d_polygon(pose, (vec3_t[]) { { -STRIP_X - (grow), y, STRIP_BOTTOM - (grow) }, { STRIP_X + (grow), y, STRIP_BOTTOM - (grow) }, \
        { STRIP_X + (grow), y, STRIP_TOP + (grow) }, { -STRIP_X - (grow), y, STRIP_TOP + (grow) } }, 4, down, color)
    STRIP(b, y, shade(look->shell, 0.70f));
    if (look->edge) {
        scene3d_begin_images();
        scene3d_image(pose, (vec3_t[]) { { -STRIP_X, y - LIFT, STRIP_TOP }, { STRIP_X, y - LIFT, STRIP_TOP }, { -STRIP_X, y - LIFT, STRIP_BOTTOM } },
            down, look->edge, 0, 0, look->edge->width, look->edge->height);
        scene3d_begin_plain();
    } else {
        STRIP(0, y - LIFT, RGBA32(0xD8, 0xD8, 0xD4, 0xFF));
    }
    #undef STRIP
}

/** The reflection is dark, so a block with its largest parts is enough. */
static void draw_reflection (const pose_t *pose, const pose_t *back, color_t shell) {
    scene3d_polygon(pose, (vec3_t[]) { { -X, -Y, -Z }, { X, -Y, -Z }, { X, -Y, Z }, { -X, -Y, Z } }, 4, (vec3_t) { 0, -1, 0 }, shell);
    for (int side = -1; side <= 1; side += 2) {
        scene3d_polygon(pose, (vec3_t[]) { { side * X, -Y, side * Z }, { side * X, -Y, -side * Z }, { side * X, 0, -side * Z }, { side * X, 0, side * Z } },
            4, (vec3_t) { side, 0, 0 }, shell);
    }
    scene3d_rectangle(back, -X, -Y, X, 0, Z, shell);
    scene3d_rectangle(back, -38.0f, -Y + 6.0f, 38.0f, -Y + 31.0f, Z, shade(shell, 0.45f));
    scene3d_rectangle(pose, -X, -Y, X, 0, Z, shell);
}

void disk_model_draw (const pose_t *pose, const disk_look_t *look) {
    if (!ready) {
        make_wall();
    }
    pose_t back = *pose;
    for (int i = 0; i < 3; i++) {
        back.rotation[i][0] = -back.rotation[i][0];
        back.rotation[i][2] = -back.rotation[i][2];
    }
    scene3d_set_material(&plastic);
    scene3d_begin_plain();
    if (scene3d_is_mirrored()) {
        draw_reflection(pose, &back, look->shell);
        return;
    }
    // Fine details flicker when they are seen from the side.
    const float close = pose->scale > CLOSE_SCALE ? 0.3f : 2.0f;
    float facing = scene3d_get_facing(pose, (vec3_t) { 0, 0, Z }, front);
    bool behind = facing <= 0.0f;
    if (!behind) {
        draw_front(pose, look, facing > close);
    } else {
        facing = scene3d_get_facing(&back, (vec3_t) { 0, 0, Z }, front);
        if (facing > 0.0f) {
            draw_back(&back, look->shell, facing > close);
        }
    }
    // One of its narrow edges is always out of sight
    scene3d_grid(pose, &wall[behind ? OUTLINE : 0], OUTLINE, WALL_ROWS - 1, look->shell);
    draw_seam(pose, shade(look->shell, 0.62f));
    if (scene3d_get_facing(pose, (vec3_t) { 0, -Y, 0 }, (vec3_t) { 0, -1, 0 }) > 0.0f) {
        draw_strip(pose, look);
    }
}
