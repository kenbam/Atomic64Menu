/**
 * @file console_model.c
 * @brief The Nintendo 64 in 3D, in millimeters, seen from the front and above
 * @ingroup menu
 *
 * Measured from photos. The surfaces are nearly flat and end in narrow edges with their own normals.
 */

#include <math.h>
#include <stdlib.h>

#include "console_model.h"
#include "utils/utils.h"

#define BACK_Z          (-95.0f)
#define FRONT_Z         (88.0f)
#define BACK_CORNER     (22.0f)
#define FRONT_CORNER    (15.0f)
#define EDGE            (2.2f)      // Width of the edge around the top
#define SLOT_X          (58.8f)
#define SLOT_BACK       (-49.0f)
#define SLOT_FRONT      (-26.0f)
#define FACE_X          (98.0f)
#define FACE_Z          (86.0f)     // The top sticks out over the front
#define SEAM_Y          (22.0f)     // Between the upper and the lower half
#define FOOT_X          (105.0f)
#define FOOT_Z          (72.0f)
#define FOOT_RADIUS     (23.5f)
#define FLAP_DEPTH      (7.0f)
#define LIFT            (0.35f)     // Of details above the surface

#define COLUMNS         (21)
#define BACK_ROWS       (7)
#define FRONT_ROWS      (13)
#define SLOT_COLUMN     (6)         // First and last column of the slot, counted from either side
#define EDGE_ROWS       (5)
#define BACK_EDGE       (19)
#define FRONT_EDGE      (31)
#define FACE_COLUMNS    (15)
#define FOOT_COLUMNS    (17)
#define FOOT_ROWS       (6)
#define OVAL            (17)

typedef struct {
    surface_point_t back[BACK_ROWS * COLUMNS];
    surface_point_t front[FRONT_ROWS * COLUMNS];
    surface_point_t back_edge[EDGE_ROWS * BACK_EDGE];
    surface_point_t front_edge[EDGE_ROWS * FRONT_EDGE];
    surface_point_t foot[FOOT_ROWS * FOOT_COLUMNS];
} shape_t;

// Matte, and nearly the same brightness everywhere. Only the edges catch the light.
static const material_t plastic = { .ambient = 0.62f, .diffuse = 0.40f, .shine = 0.05f, .sharpness = 3 };
static const material_t edge_plastic = { .ambient = 0.62f, .diffuse = 0.46f, .shine = 0.20f, .sharpness = 4 };
static const color_t charcoal = RGBA32(0x42, 0x42, 0x45, 0xFF);
// The top is a little brighter at the back, under the lamp.
static const color_t top_back = RGBA32(0x52, 0x52, 0x56, 0xFF);
static const color_t top_middle = RGBA32(0x4B, 0x4B, 0x4F, 0xFF);
static const color_t top_front = RGBA32(0x3B, 0x3B, 0x3E, 0xFF);
static const color_t side_color = RGBA32(0x37, 0x37, 0x3A, 0xFF);
static const color_t gap_color = RGBA32(0x17, 0x17, 0x19, 0xFF);
static const color_t rubber_color = RGBA32(0x20, 0x20, 0x22, 0xFF);
static const color_t light_gray = RGBA32(0xB4, 0xB4, 0xB8, 0xFF);
static const vec3_t up = { 0, 1, 0 };
static const vec3_t ahead = { 0, 0, 1 };

static shape_t *shape = NULL;
// Nothing of the console moves but the flaps, so the rest is computed once.
static rspq_block_t *back_drawing = NULL;
static rspq_block_t *front_drawing = NULL;


static float smooth (float t) {
    t = fminf(1.0f, fmaxf(0.0f, t));
    return t * t * (3.0f - (2.0f * t));
}

/** Half of the width of the top, without the round corners. */
static float width_at (float z) {
    return 115.0f + (3.0f * (z - BACK_Z) / (FRONT_Z - BACK_Z));
}

/** Half of the width of the top without its edge. */
static float inner_width_at (float z) {
    float r = BACK_CORNER, d = BACK_Z + BACK_CORNER - z;
    if (d <= 0.0f) {
        r = FRONT_CORNER;
        d = z - (FRONT_Z - FRONT_CORNER);
    }
    r -= EDGE;
    return width_at(z) - EDGE - (d > 0.0f ? r - sqrtf(fmaxf(0.0f, (r * r) - (d * d))) : 0.0f);
}

/** The dip around the slot is wider at the back. */
static float valley_at (float z) {
    return 65.0f + (17.0f * smooth((SLOT_FRONT - z) / 75.0f));
}

static float height_at (float x, float z) {
    x = fabsf(x);
    float t = (z - BACK_Z) / (FRONT_Z - BACK_Z);
    float y = 60.0f + (3.0f * sinf((float)M_PI * t)) - (12.0f * smooth((t - 0.30f) / 0.70f));
    // The wave of the front
    y += 15.0f * smooth((86.0f - x) / 78.0f) * smooth((z + 6.0f) / 84.0f);
    float valley = valley_at(z);
    if (x < valley && z < 4.0f) {
        float s = x / valley, near = smooth((z - BACK_Z) / 46.0f), end = smooth((4.0f - z) / 32.0f);
        y -= end * (((1.6f + (2.6f * near)) * fminf(1.0f, (valley - x) / 5.0f)) + (4.0f * (1.0f - (s * s))));
    }
    return y;
}

static vec3_t normal_at (float x, float z) {
    const float d = 0.6f;
    float dx = (height_at(x + d, z) - height_at(x - d, z)) / (2 * d), dz = (height_at(x, z + d) - height_at(x, z - d)) / (2 * d);
    float scale = 1.0f / sqrtf((dx * dx) + 1.0f + (dz * dz));
    return (vec3_t) { -dx * scale, scale, -dz * scale };
}

static vec3_t on_top (float x, float z) {
    return (vec3_t) { x, height_at(x, z) + LIFT, z };
}

static void make_top (surface_point_t *points, const float *lines, int rows) {
    for (int row = 0; row < rows; row++) {
        float z = lines[row], width = inner_width_at(z), valley = fminf(valley_at(z), width - 6.0f);
        const float columns[(COLUMNS / 2) + 1] = {
            width, width - 3.0f, fminf(84.0f, width - 4.0f), valley + 0.7f, valley - 0.7f, valley - 5.0f, SLOT_X, 44, 30, 15, 0,
        };
        for (int i = 0; i < COLUMNS; i++) {
            float x = i < COLUMNS / 2 ? -columns[i] : columns[COLUMNS - 1 - i];
            points[(row * COLUMNS) + i] = (surface_point_t) { { x, height_at(x, z), z }, normal_at(x, z) };
        }
    }
}

/** One line across the edge around the top, at a point of the outline that faces nx, nz. */
static void make_edge (surface_point_t *points, int columns, int i, float x, float z, float nx, float nz) {
    static const float section[EDGE_ROWS][4] = {
        // Distance to the outline, distance to the top, and the direction outward and up
        { EDGE + 0.6f, 0, 0.12f, 0.99f }, { 1.3f, 0.15f, 0.45f, 0.89f }, { 0.35f, 0.8f, 0.80f, 0.60f }, { 0, 2.0f, 0.98f, 0.17f }, { 0, 6.0f, 1, -0.05f },
    };
    float top = height_at(x - (nx * EDGE), z - (nz * EDGE));
    for (int row = 0; row < EDGE_ROWS; row++) {
        const float *s = section[row];
        points[(row * columns) + i] = (surface_point_t) { { x - (nx * s[0]), top - s[1] + 0.05f, z - (nz * s[0]) }, { nx * s[2], s[3], nz * s[2] } };
    }
}

static void make_edges (void) {
    // Seen from outside, to the right: along the left side to the front, and along the right side to the back
    static const float sides[4] = { SLOT_FRONT, 8, 40, FRONT_Z - FRONT_CORNER };
    static const float across[15] = { -90, -78, -66, -54, -42, -30, -15, 0, 15, 30, 42, 54, 66, 78, 90 };
    int last = FRONT_EDGE - 1;
    for (int i = 0; i < 4; i++) {
        make_edge(shape->front_edge, FRONT_EDGE, i, -width_at(sides[i]), sides[i], -1, 0);
        make_edge(shape->front_edge, FRONT_EDGE, last - i, width_at(sides[i]), sides[i], 1, 0);
    }
    for (int i = 0; i < 4; i++) {
        float a = (i + 1) * (float)M_PI / 8, s = sinf(a), c = cosf(a), x = width_at(FRONT_Z) - FRONT_CORNER, z = FRONT_Z - FRONT_CORNER;
        make_edge(shape->front_edge, FRONT_EDGE, 4 + i, -x - (FRONT_CORNER * c), z + (FRONT_CORNER * s), -c, s);
        make_edge(shape->front_edge, FRONT_EDGE, last - 4 - i, x + (FRONT_CORNER * c), z + (FRONT_CORNER * s), c, s);
    }
    for (int i = 0; i < 15; i++) {
        make_edge(shape->front_edge, FRONT_EDGE, 8 + i, across[i], FRONT_Z, 0, 1);
    }
    last = BACK_EDGE - 1;
    static const float back_sides[2] = { SLOT_FRONT, SLOT_BACK };
    for (int i = 0; i < 2; i++) {
        make_edge(shape->back_edge, BACK_EDGE, i, width_at(back_sides[i]), back_sides[i], 1, 0);
        make_edge(shape->back_edge, BACK_EDGE, last - i, -width_at(back_sides[i]), back_sides[i], -1, 0);
    }
    for (int i = 0; i < 5; i++) {
        float a = i * (float)M_PI / 8, s = sinf(a), c = cosf(a), x = width_at(BACK_Z) - BACK_CORNER, z = BACK_Z + BACK_CORNER;
        make_edge(shape->back_edge, BACK_EDGE, 2 + i, x + (BACK_CORNER * c), z - (BACK_CORNER * s), c, -s);
        make_edge(shape->back_edge, BACK_EDGE, last - 2 - i, -x - (BACK_CORNER * c), z - (BACK_CORNER * s), -c, -s);
    }
    static const float back_across[5] = { 70, 35, 0, -35, -70 };
    for (int i = 0; i < 5; i++) {
        make_edge(shape->back_edge, BACK_EDGE, 7 + i, back_across[i], BACK_Z, 0, -1);
    }
}

bool console_model_init (void) {
    static const float back_lines[BACK_ROWS] = { BACK_Z + EDGE, -91, -87, -80, -70, -60, SLOT_BACK };
    static const float front_lines[FRONT_ROWS] = { SLOT_FRONT, -15, -4, 8, 21, 34, 47, 59, 68, 75, 80, 83.5f, FRONT_Z - EDGE };
    if (shape) {
        return true;
    }
    shape = malloc(sizeof(*shape));
    if (!shape) {
        return false;
    }
    make_top(shape->back, back_lines, BACK_ROWS);
    make_top(shape->front, front_lines, FRONT_ROWS);
    make_edges();

    static const float profile[FOOT_ROWS][4] = {
        // Radius, height, and the direction of the surface outward and up
        { 0, 38, 0, 1 }, { FOOT_RADIUS - 1.8f, 38, 0, 1 }, { FOOT_RADIUS - 1.8f, 38, 0.45f, 0.89f }, { FOOT_RADIUS - 0.4f, 37.2f, 0.80f, 0.60f },
        { FOOT_RADIUS, 35.5f, 1, 0.05f }, { FOOT_RADIUS, 0, 1, 0 },
    };
    for (int i = 0; i < FOOT_COLUMNS; i++) {
        float a = (-0.62f + (1.24f * i / (FOOT_COLUMNS - 1))) * (float)M_PI, s = sinf(a), c = cosf(a);
        // A little more square than a circle
        float r = powf(powf(fabsf(s), 2.6f) + powf(fabsf(c), 2.6f), -1.0f / 2.6f);
        for (int row = 0; row < FOOT_ROWS; row++) {
            const float *p = profile[row];
            float z = p[0] * r * c;
            // The lid falls to the front
            shape->foot[(row * FOOT_COLUMNS) + i] = (surface_point_t) { { p[0] * r * s, p[1] - (row < FOOT_ROWS - 1 ? 0.10f * z : 0.0f), z }, { p[2] * s, p[3], p[2] * c } };
        }
    }
    return true;
}

void console_model_free (void) {
    if (back_drawing) {
        rspq_wait();
        rspq_block_free(back_drawing);
        back_drawing = NULL;
    }
    if (front_drawing) {
        rspq_block_free(front_drawing);
        front_drawing = NULL;
    }
    free(shape);
    shape = NULL;
}

static void quad (const pose_t *pose, vec3_t a, vec3_t b, vec3_t c, vec3_t d, vec3_t normal, color_t color) {
    scene3d_polygon(pose, (vec3_t[]) { a, b, c, d }, 4, normal, color);
}

/** A circle on the front, with up to 16 corners. */
static void disc (const pose_t *pose, float x, float y, float radius, int count, float z, color_t color) {
    vec3_t points[16];
    for (int i = 0; i < count; i++) {
        float a = i * 2.0f * (float)M_PI / count;
        points[i] = (vec3_t) { x + (radius * cosf(a)), y + (radius * sinf(a)), z };
    }
    scene3d_polygon(pose, points, count, ahead, color);
}

/** A round shape with a flat bottom, as the holes of the controller ports. */
static void arch (const pose_t *pose, float x, float y, float r, float bottom, float z, color_t color) {
    vec3_t points[12];
    float below = -asinf(bottom / r);
    for (int i = 0; i < 12; i++) {
        float a = -below + (i * ((float)M_PI + (2 * below)) / 11);
        points[i] = (vec3_t) { x + (r * cosf(a)), y + (r * sinf(a)), z };
    }
    scene3d_polygon(pose, points, 12, ahead, color);
}

static void draw_port (const pose_t *pose, float x) {
    const float y = 22.0f, r = 11.5f, z = FACE_Z + 3.0f;
    // The ring sticks out a little
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 8, b = (i + 1) * (float)M_PI / 8;
        quad(pose, (vec3_t) { x + (r * cosf(a)), y + (r * sinf(a)), z }, (vec3_t) { x + (r * cosf(a)), y + (r * sinf(a)), FACE_Z },
            (vec3_t) { x + (r * cosf(b)), y + (r * sinf(b)), FACE_Z }, (vec3_t) { x + (r * cosf(b)), y + (r * sinf(b)), z }, up, light_gray);
    }
    disc(pose, x, y, r, 16, z, light_gray);
    arch(pose, x, y, 8.2f, -4.0f, z + 0.1f, RGBA32(0x20, 0x20, 0x22, 0xFF));
    arch(pose, x, y - 0.3f, 7.0f, -2.9f, z + 0.2f, RGBA32(0x9A, 0x9A, 0x9E, 0xFF));
    for (int i = -1; i <= 1; i++) {
        disc(pose, x + (i * 3.8f), y - 0.2f, 1.5f, 6, z + 0.3f, RGBA32(0x18, 0x18, 0x1A, 0xFF));
    }
}

static void draw_foot (const pose_t *pose, float x) {
    pose_t foot = *pose;
    foot.position.x += pose->scale * ((pose->rotation[0][0] * x) + (pose->rotation[0][2] * FOOT_Z));
    foot.position.y += pose->scale * ((pose->rotation[1][0] * x) + (pose->rotation[1][2] * FOOT_Z));
    foot.position.z += pose->scale * ((pose->rotation[2][0] * x) + (pose->rotation[2][2] * FOOT_Z));
    scene3d_set_material(&plastic);
    scene3d_grid(&foot, shape->foot, FOOT_COLUMNS, 2, charcoal);
    scene3d_set_material(&edge_plastic);
    scene3d_grid(&foot, &shape->foot[2 * FOOT_COLUMNS], FOOT_COLUMNS, FOOT_ROWS - 2, side_color);
    scene3d_set_material(&plastic);
    // The line between the halves, and the rubber below
    surface_point_t ring[2 * FOOT_COLUMNS];
    const struct { float y0, y1; color_t color; } rings[2] = { { SEAM_Y - 0.4f, SEAM_Y + 0.4f, gap_color }, { 0, 5.5f, rubber_color } };
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < FOOT_COLUMNS; i++) {
            surface_point_t p = shape->foot[((FOOT_ROWS - 1) * FOOT_COLUMNS) + i];
            p.position.x *= 1.004f;
            p.position.z *= 1.004f;
            p.position.y = rings[k].y1;
            ring[i] = p;
            p.position.y = rings[k].y0;
            ring[FOOT_COLUMNS + i] = p;
        }
        scene3d_grid(&foot, ring, FOOT_COLUMNS, 2, rings[k].color);
    }
}

/** The hollow curve from the foot to the front. */
static void draw_foot_side (const pose_t *pose, int side) {
    static const float curve[5][3] = {
        // Distance to the front and to the middle of the foot, and the direction outward
        { 6.4f, 12.0f, 0.42f }, { 3.4f, 16.5f, 0.55f }, { 1.5f, 20.0f, 0.42f }, { 0.4f, 24.0f, 0.2f }, { 0, 29.0f, 0 },
    };
    surface_point_t points[3 * 5], lines[4 * 5];
    for (int i = 0; i < 5; i++) {
        const float *c = curve[side < 0 ? i : 4 - i];
        float x = side * (FOOT_X - c[1]), z = FACE_Z + 0.1f + c[0];
        const float heights[3] = { 42.0f - (0.9f * c[0]), 36.5f - (0.4f * c[0]), 5.0f - (0.75f * c[0]) };
        vec3_t normal = { -side * c[2], 0, sqrtf(1.0f - (c[2] * c[2])) };
        for (int row = 0; row < 3; row++) {
            points[(row * 5) + i] = (surface_point_t) { { x, heights[row], z - (row == 0 ? c[0] : 0) }, normal };
        }
        const float line_heights[4] = { SEAM_Y + 0.4f, SEAM_Y - 0.4f, 5.5f, 5.0f - (0.75f * c[0]) };
        for (int row = 0; row < 4; row++) {
            lines[(row * 5) + i] = (surface_point_t) { { x, line_heights[row], z + 0.15f }, normal };
        }
    }
    scene3d_set_material(&edge_plastic);
    scene3d_grid(pose, points, 5, 3, side_color);
    scene3d_set_material(&plastic);
    scene3d_grid(pose, lines, 5, 2, gap_color);
    scene3d_grid(pose, &lines[2 * 5], 5, 2, rubber_color);
}

static void draw_face (const pose_t *pose) {
    surface_point_t face[4 * FACE_COLUMNS];
    for (int i = 0; i < FACE_COLUMNS; i++) {
        float x = -FACE_X + (i * 2 * FACE_X / (FACE_COLUMNS - 1)), top = height_at(x, FRONT_Z - EDGE);
        const float heights[4] = { top - 4.0f, top - 9.0f, top - 9.0f, 5.0f };
        for (int row = 0; row < 4; row++) {
            face[(row * FACE_COLUMNS) + i] = (surface_point_t) { { x, heights[row], FACE_Z }, { 0, 0, 1 } };
        }
    }
    // In the shadow of the top
    scene3d_grid(pose, face, FACE_COLUMNS, 2, RGBA32(0x22, 0x22, 0x24, 0xFF));
    scene3d_grid(pose, &face[2 * FACE_COLUMNS], FACE_COLUMNS, 2, side_color);
    const float z = FACE_Z + 0.2f;
    quad(pose, (vec3_t) { -82, SEAM_Y - 0.4f, z }, (vec3_t) { 82, SEAM_Y - 0.4f, z }, (vec3_t) { 82, SEAM_Y + 0.4f, z }, (vec3_t) { -82, SEAM_Y + 0.4f, z }, ahead, gap_color);
    // The black panel, without the name on it
    static const float panel[][2] = {
        { -17, 25 }, { 17, 25 }, { 20.5f, 26.2f }, { 22.3f, 29.5f }, { 25.5f, 48 }, { 24.5f, 52 }, { 13, 55 }, { 0, 56 }, { -13, 55 }, { -24.5f, 52 }, { -25.5f, 48 }, { -22.3f, 29.5f }, { -20.5f, 26.2f },
    };
    static const struct { float size, down; color_t color; } layers[3] = {
        // The light edge of the rim, the rim, and the glass
        { 1.075f, -0.5f, RGBA32(0x58, 0x58, 0x5D, 0xFF) }, { 1.06f, 0.3f, RGBA32(0x20, 0x20, 0x22, 0xFF) }, { 1.0f, 0, RGBA32(0x08, 0x08, 0x0A, 0xFF) },
    };
    vec3_t points[13];
    for (int k = 0; k < 3; k++) {
        for (int i = 0; i < 13; i++) {
            points[i] = (vec3_t) { panel[i][0] * layers[k].size, 40.5f + ((panel[i][1] - 40.5f) * layers[k].size) - layers[k].down, z + 0.2f + (k * 0.1f) };
        }
        scene3d_polygon(pose, points, 13, ahead, layers[k].color);
    }
    // What the glass reflects from above
    surface_point_t gloss[2 * 7];
    for (int i = 0; i < 7; i++) {
        float x = (i - 3) * 7.6f, s = x / 24.0f;
        gloss[i] = (surface_point_t) { { x, 54.6f - (3.0f * s * s), z + 0.6f }, { 0, 0, 0 } };
        gloss[7 + i] = (surface_point_t) { { x * 0.95f, 44.0f + (2.5f * s * s), z + 0.6f }, { 0, 0, 0 } };
    }
    scene3d_grid_fade(pose, gloss, 7, 2, RGBA32(0x3C, 0x3D, 0x45, 0xFF), RGBA32(0x0C, 0x0C, 0x0F, 0xFF));
}

/** A line on the top through points of x and z. */
static void top_line (const pose_t *pose, const float (*points)[2], int count, float dz, float width, color_t color) {
    for (int i = 0; i < count - 1; i++) {
        vec3_t a = on_top(points[i][0], points[i][1] + dz), b = on_top(points[i + 1][0], points[i + 1][1] + dz);
        scene3d_line(pose, a, b, width, up, color);
    }
}

/** A flat piece on the top, long and round at both ends. */
static void oval (const pose_t *pose, float x, float z, float radius, float straight, color_t color) {
    surface_point_t points[OVAL];
    vec3_t slope = normal_at(x, z);
    points[0] = (surface_point_t) { on_top(x, z), slope };
    for (int i = 1; i < OVAL; i++) {
        float a = (i - 0.5f) * 2.0f * (float)M_PI / (OVAL - 1), s = sinf(a);
        points[i] = (surface_point_t) { on_top(x + (radius * cosf(a)), z - (s > 0 ? straight : -straight) - (radius * s)), slope };
    }
    scene3d_fan(pose, points, OVAL, color, color);
}

/** A flat button in a narrow gap, with light on its front edge. */
static void button (const pose_t *pose, float x, float z, float straight) {
    oval(pose, x, z, 9.6f, straight, gap_color);
    oval(pose, x, z + 0.1f, 8.7f, straight, RGBA32(0x60, 0x60, 0x65, 0xFF));
    oval(pose, x, z - 0.6f, 8.6f, straight, RGBA32(0x46, 0x46, 0x4A, 0xFF));
}

static void draw_details (const pose_t *pose) {
    // Air holes along the front of the slot
    for (int i = 0; i < 20; i++) {
        float x = -51.6f + (i * 5.3f), s = x / 56.0f, z0 = -20.5f, z1 = z0 + 8.5f + (6.0f * (1.0f - (s * s)));
        vec3_t a = on_top(x, z0), b = on_top(x - 0.6f, z1);
        quad(pose, (vec3_t) { b.x, b.y, b.z }, (vec3_t) { b.x + 2.8f, b.y, b.z }, (vec3_t) { a.x + 2.8f, a.y, a.z }, a, (vec3_t) { 0, 0, 0 }, RGBA32(0x05, 0x05, 0x06, 0xFF));
    }

    // The cover of the memory is a panel of its own, with a gap around it
    static const float cover[][2] = {
        { -30, 13 }, { -28.5f, 9.2f }, { -24, 7.4f }, { -12, 6.2f }, { 0, 5.8f }, { 12, 6.2f }, { 24, 7.4f }, { 28.5f, 9.2f }, { 30, 13 }, { 31.2f, 26 },
        { 32, 38 }, { 30.6f, 42 }, { 26, 43.8f }, { 13, 45.2f }, { 0, 45.8f }, { -13, 45.2f }, { -26, 43.8f }, { -30.6f, 42 }, { -32, 38 }, { -31.2f, 26 }, { -30, 13 },
    };
    top_line(pose, cover, 21, 0, 1.25f, RGBA32(0x20, 0x20, 0x22, 0xFF));
    vec3_t t[4] = { on_top(-7, 12), on_top(7, 12), on_top(7, 6.4f), on_top(-7, 6.4f) };
    quad(pose, t[0], t[1], t[2], t[3], up, gap_color);
    vec3_t u[4] = { on_top(-5.8f, 11.4f), on_top(5.8f, 11.4f), on_top(5.8f, 8.8f), on_top(-5.8f, 8.8f) };
    quad(pose, u[0], u[1], u[2], u[3], up, charcoal);

    button(pose, 73, 36, 5.0f);
}

/** The light at the front, and the power switch in its long well. */
static void draw_power (const pose_t *pose, float on) {
    const float front_z = FACE_Z + 0.2f;
    float glow = 0.25f + (0.75f * on);
    surface_point_t light[13] = { { { 0, 13.0f, front_z + 0.3f }, { 0, 0, 0 } } };
    for (int i = 0; i < 12; i++) {
        float a = i * (float)M_PI / 6;
        light[i + 1].position = (vec3_t) { 6.5f * cosf(a), 13.0f + (2.3f * sinf(a)), front_z + 0.3f };
        light[i + 1].normal = (vec3_t) { 0, 0, 0 };
    }
    scene3d_fan(pose, light, 13, RGBA32((int)(255 * glow), (int)(210 * on), (int)(200 * on), 0xFF), RGBA32((int)(230 * glow), (int)(20 * on), (int)(24 * on), 0xFF));

    float z = 41.0f - (9.0f * on);
    oval(pose, -73, 36, 9.6f, 9.5f, gap_color);
    oval(pose, -73, 36, 8.7f, 9.5f, RGBA32(0x2A, 0x2A, 0x2D, 0xFF));
    button(pose, -73, z, 4.0f);
    static const float step[][2] = { { -8, 1.0f }, { -5, -0.8f }, { 0, -1.6f }, { 5, -0.8f }, { 8, 1.0f } };
    float line[5][2];
    for (int i = 0; i < 5; i++) {
        line[i][0] = -73 + step[i][0];
        line[i][1] = z - 2.0f + step[i][1];
    }
    top_line(pose, line, 5, 0, 1.6f, RGBA32(0x6A, 0x6A, 0x70, 0xFF));
    top_line(pose, line, 5, 1.5f, 1.4f, RGBA32(0x1E, 0x1E, 0x20, 0xFF));
}

static void draw_back (const pose_t *pose) {
    // On the table: a soft shadow
    surface_point_t shadow[25] = { { { 0, 0, 10 }, { 0, 0, 0 } } };
    for (int i = 0; i < 24; i++) {
        float a = i * (float)M_PI / 12, c = cosf(a), s = sinf(a);
        shadow[i + 1].position = (vec3_t) { 172.0f * (c > 0 ? 1 : -1) * powf(fabsf(c), 0.6f), 0, 12.0f - (132.0f * (s > 0 ? 1 : -1) * powf(fabsf(s), 0.6f)) };
        shadow[i + 1].normal = (vec3_t) { 0, 0, 0 };
    }
    scene3d_begin_shadow();
    scene3d_fan(pose, shadow, 25, RGBA32(0, 0, 0, 0xFF), RGBA32(0, 0, 0, 0));

    scene3d_begin_plain();
    scene3d_set_material(&plastic);
    scene3d_grid_fade(pose, shape->back, COLUMNS, BACK_ROWS, top_back, top_middle);

    // Beside the slot
    surface_point_t side[2 * (SLOT_COLUMN + 1)];
    for (int right = 0; right <= 1; right++) {
        int from = right ? COLUMNS - 1 - SLOT_COLUMN : 0;
        for (int i = 0; i <= SLOT_COLUMN; i++) {
            side[i] = shape->back[((BACK_ROWS - 1) * COLUMNS) + from + i];
            side[SLOT_COLUMN + 1 + i] = shape->front[from + i];
        }
        scene3d_grid(pose, side, SLOT_COLUMN + 1, 2, top_middle);
    }

    // The slot: dark, with its back wall
    for (int i = SLOT_COLUMN; i < COLUMNS - 1 - SLOT_COLUMN; i++) {
        const surface_point_t *back = &shape->back[((BACK_ROWS - 1) * COLUMNS) + i], *front = &shape->front[i];
        vec3_t c = back[1].position, d = back[0].position;
        float low = height_at(0, SLOT_BACK) - FLAP_DEPTH;
        quad(pose, front[0].position, front[1].position, c, d, (vec3_t) { 0, 0, 0 }, RGBA32(0x10, 0x10, 0x11, 0xFF));
        quad(pose, (vec3_t) { d.x, low, d.z }, (vec3_t) { c.x, low, c.z }, c, d, (vec3_t) { 0, 0.5f, 0.86f }, RGBA32(0x24, 0x24, 0x27, 0xFF));
    }
    scene3d_set_material(&edge_plastic);
    scene3d_grid(pose, shape->back_edge, BACK_EDGE, EDGE_ROWS, charcoal);
}

static void draw_flaps (const pose_t *pose, float open) {
    const float xs = SLOT_X - 1.0f, swing = open * 1.25f, reach = 11.0f;
    float y = height_at(0, SLOT_BACK) - FLAP_DEPTH, z = SLOT_BACK + 0.5f;
    float y1 = y - (reach * sinf(swing)), z1 = z + (reach * cosf(swing));
    if (open < 0.95f) {
        quad(pose, (vec3_t) { -xs, y1, z1 }, (vec3_t) { xs, y1, z1 }, (vec3_t) { xs, y, z }, (vec3_t) { -xs, y, z }, (vec3_t) { 0, cosf(swing), sinf(swing) }, light_gray);
    }
    y = height_at(0, SLOT_FRONT) - FLAP_DEPTH;
    z = SLOT_FRONT;
    y1 = y - (reach * sinf(swing));
    z1 = z - (reach * cosf(swing));
    quad(pose, (vec3_t) { -xs, y, z }, (vec3_t) { xs, y, z }, (vec3_t) { xs, y1, z1 }, (vec3_t) { -xs, y1, z1 }, (vec3_t) { 0, cosf(swing), -sinf(swing) }, light_gray);
    if (open < 0.3f) {
        scene3d_line(pose, (vec3_t) { -xs, y1 + 0.3f, z1 }, (vec3_t) { xs, y1 + 0.3f, z1 }, 0.8f, up, RGBA32(0x50, 0x50, 0x54, 0xFF));
    }
}

static void draw_front (const pose_t *pose) {
    scene3d_begin_plain();
    scene3d_set_material(&plastic);
    draw_face(pose);
    draw_foot(pose, -FOOT_X);
    draw_foot(pose, FOOT_X);
    draw_foot_side(pose, -1);
    draw_foot_side(pose, 1);
    for (int i = -1; i <= 1; i += 2) {
        draw_port(pose, i * 39.0f);
        draw_port(pose, i * 67.0f);
    }
    // From the feet to the sides
    for (int side = -1; side <= 1; side += 2) {
        vec3_t a = { side * 115.0f, 41, 74 }, b = { side * 128.3f, 37, 74 }, c = { side * 116.5f, 41, -30 };
        scene3d_polygon(pose, (vec3_t[]) { a, side > 0 ? b : c, side > 0 ? c : b }, 3, (vec3_t) { side * 0.35f, 0.93f, 0 }, charcoal);
    }
    scene3d_grid_fade(pose, shape->front, COLUMNS, FRONT_ROWS, top_middle, top_front);
    scene3d_set_material(&edge_plastic);
    scene3d_grid(pose, shape->front_edge, FRONT_EDGE, EDGE_ROWS, charcoal);
    scene3d_set_material(&plastic);
    draw_details(pose);
    draw_power(pose, 0.0f);
}

void console_model_draw_behind (const pose_t *pose, float open) {
    if (!back_drawing) {
        rspq_block_begin();
        draw_back(pose);
        back_drawing = rspq_block_end();
    }
    rspq_block_run(back_drawing);
    scene3d_set_material(&plastic);
    scene3d_begin_plain();
    draw_flaps(pose, open);
}

void console_model_draw_front (const pose_t *pose, bool on) {
    if (!front_drawing) {
        rspq_block_begin();
        draw_front(pose);
        front_drawing = rspq_block_end();
    }
    rspq_block_run(front_drawing);
    if (on) {
        scene3d_begin_plain();
        scene3d_set_material(&plastic);
        draw_power(pose, 1.0f);
    }
}
