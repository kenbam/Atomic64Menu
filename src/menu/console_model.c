/**
 * @file console_model.c
 * @brief The Nintendo 64 in 3D, in millimeters, seen from the front and above
 * @ingroup menu
 *
 * Measured from photos. The top is a height for each point, between an outline with round corners.
 */

#include <math.h>
#include <stdlib.h>

#include "console_model.h"
#include "utils/utils.h"

#define BACK_Z          (-95.0f)
#define FRONT_Z         (88.0f)
#define EDGE_RADIUS     (7.0f)      // Of the edge around the top
#define CORNER_RADIUS   (23.0f)
#define VALLEY_WALL     (5.0f)      // Of the dip around the slot
#define SLOT_X          (60.0f)
#define SLOT_BACK       (-49.0f)
#define SLOT_FRONT      (-26.0f)
#define FACE_X          (96.0f)
#define SEAM_Y          (22.0f)     // Between the upper and the lower half
#define FOOT_X          (106.0f)
#define FOOT_Z          (71.0f)
#define FOOT_RADIUS     (24.5f)
#define FLAP_DEPTH      (7.0f)
#define LIFT            (0.35f)     // Of details above the surface

#define COLUMNS         (31)
#define BACK_ROWS       (8)
#define FRONT_ROWS      (15)
#define SLOT_COLUMN     (9)         // First and last column of the slot, counted from either side
#define FACE_COLUMNS    (17)
#define FACE_ROWS       (4)
#define FOOT_COLUMNS    (21)
#define FOOT_ROWS       (7)

typedef struct {
    surface_point_t back[BACK_ROWS * COLUMNS];
    surface_point_t front[FRONT_ROWS * COLUMNS];
    surface_point_t face[FACE_ROWS * FACE_COLUMNS];
    surface_point_t foot[FOOT_ROWS * FOOT_COLUMNS];
} shape_t;

static const material_t plastic = { .ambient = 0.40f, .diffuse = 0.74f, .shine = 0.26f, .sharpness = 3 };
static const color_t charcoal = RGBA32(0x38, 0x38, 0x3B, 0xFF);
static const color_t line_color = RGBA32(0x0C, 0x0C, 0x0E, 0xFF);
static const color_t light_gray = RGBA32(0xB4, 0xB4, 0xB8, 0xFF);
static const vec3_t up = { 0, 1, 0 };
static const vec3_t ahead = { 0, 0, 1 };

static shape_t *shape = NULL;
// Nothing of the console moves but the flaps, so the rest is computed once.
static rspq_block_t *back_drawing = NULL;
static rspq_block_t *front_drawing[2] = { NULL, NULL };


static float smooth (float t) {
    t = fminf(1.0f, fmaxf(0.0f, t));
    return t * t * (3.0f - (2.0f * t));
}

/** Half of the width of the top, without the round corners. */
static float width_at (float z) {
    return 115.0f + (3.0f * (z - BACK_Z) / (FRONT_Z - BACK_Z));
}

/** Half of the width of the top. */
static float outline (float z) {
    float d = fmaxf(BACK_Z + CORNER_RADIUS - z, z - (FRONT_Z - CORNER_RADIUS));
    float in = d > 0.0f ? CORNER_RADIUS - sqrtf(fmaxf(0.0f, (CORNER_RADIUS * CORNER_RADIUS) - (d * d))) : 0.0f;
    return width_at(z) - in;
}

/** The dip is wider at the back. */
static float valley_at (float z) {
    return 65.0f + (15.0f * smooth((SLOT_FRONT - z) / 75.0f));
}

/** Distance to the outline of the top. */
static float inside (float x, float z) {
    float qx = x - (width_at(z) - CORNER_RADIUS), qz = fmaxf(BACK_Z + CORNER_RADIUS - z, z - (FRONT_Z - CORNER_RADIUS));
    if (qx > 0.0f && qz > 0.0f) {
        return CORNER_RADIUS - sqrtf((qx * qx) + (qz * qz));
    }
    return CORNER_RADIUS - fmaxf(qx, qz);
}

static float height_at (float x, float z) {
    x = fabsf(x);
    float t = (z - BACK_Z) / (FRONT_Z - BACK_Z);
    float y = 59.0f + (5.0f * sinf((float)M_PI * fminf(1.0f, t * 1.25f))) - (14.0f * smooth((t - 0.42f) / 0.58f));
    if (z > -8.0f) {
        // The hump behind the front
        y += 17.0f * expf(-(x * x) / (40.0f * 40.0f)) * smooth((z + 8.0f) / 75.0f);
    }
    float valley = valley_at(z);
    if (x < valley && z < 0.0f) {
        float s = x / valley, fade = smooth(-z / 30.0f);
        y -= fade * ((4.5f * fminf(1.0f, (valley - x) / VALLEY_WALL)) + (6.0f * (1.0f - (s * s))));
    }
    float d = inside(x, z);
    if (d < EDGE_RADIUS) {
        float in = EDGE_RADIUS - fmaxf(0.0f, d);
        y -= EDGE_RADIUS - sqrtf((EDGE_RADIUS * EDGE_RADIUS) - (in * in));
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
    // The first ones follow the outline, then two the dip
    static const float insets[5] = { 0, 0.5f, 2.0f, 4.5f, 9.0f };
    static const float columns[(COLUMNS / 2) + 1] = { [9] = SLOT_X, 50, 40, 30, 20, 10, 0 };
    for (int row = 0; row < rows; row++) {
        float z = lines[row], width = outline(z), valley = valley_at(z);
        for (int i = 0; i < COLUMNS; i++) {
            int c = i <= COLUMNS / 2 ? i : COLUMNS - 1 - i;
            float x = c < 5 ? width - insets[c] : columns[c];
            x = c == 5 ? fminf(valley + 0.7f, width - 9.5f) : c == 6 ? fminf(valley, width - 10.0f) - 0.7f : c == 7 ? fminf(valley, width - 10.0f) - VALLEY_WALL + 3.0f : x;
            if (c == 8) {
                x = fmaxf(SLOT_X + 0.4f, fminf(valley, width - 10.0f) - VALLEY_WALL);
            }
            float side = i < COLUMNS / 2 ? -x : x;
            points[(row * COLUMNS) + i] = (surface_point_t) { { side, height_at(x, z), z }, normal_at(side, z) };
        }
    }
}

bool console_model_init (void) {
    static const float back_lines[BACK_ROWS] = { BACK_Z, -94, -91.5f, -88, -82, -73, -60, SLOT_BACK };
    static const float front_lines[FRONT_ROWS] = { SLOT_FRONT, -17, -8, 1, 11, 22, 33, 44, 55, 65, 74, 81, 85, 87.2f, FRONT_Z };
    if (shape) {
        return true;
    }
    shape = malloc(sizeof(*shape));
    if (!shape) {
        return false;
    }
    make_top(shape->back, back_lines, BACK_ROWS);
    make_top(shape->front, front_lines, FRONT_ROWS);

    for (int i = 0; i < FACE_COLUMNS; i++) {
        float x = -FACE_X + (i * 2 * FACE_X / (FACE_COLUMNS - 1)), top = height_at(x, FRONT_Z);
        const float heights[FACE_ROWS] = { top + 0.8f, top - 3.0f, SEAM_Y, 5.0f };
        const vec3_t normals[FACE_ROWS] = { { 0, 0.6f, 0.8f }, { 0, 0.12f, 0.99f }, { 0, 0, 1 }, { 0, -0.2f, 0.98f } };
        for (int row = 0; row < FACE_ROWS; row++) {
            shape->face[(row * FACE_COLUMNS) + i] = (surface_point_t) { { x, heights[row], row > 0 ? FRONT_Z : FRONT_Z - 0.3f }, normals[row] };
        }
    }

    static const float profile[FOOT_ROWS][4] = {
        // Radius, height, and the direction of the surface outward and up
        { 0, 38, 0, 1 }, { 17, 37.6f, 0.05f, 1 }, { 20.5f, 36.8f, 0.38f, 0.92f }, { 23.0f, 35, 0.72f, 0.69f },
        { 24.3f, 32.0f, 0.95f, 0.3f }, { FOOT_RADIUS, 28, 1, 0 }, { FOOT_RADIUS, 0, 1, 0 },
    };
    for (int row = 0; row < FOOT_ROWS; row++) {
        for (int i = 0; i < FOOT_COLUMNS; i++) {
            float a = (-0.62f + (1.24f * i / (FOOT_COLUMNS - 1))) * (float)M_PI, s = sinf(a), c = cosf(a);
            const float *p = profile[row];
            shape->foot[(row * FOOT_COLUMNS) + i] = (surface_point_t) { { p[0] * s, p[1], p[0] * c }, { p[2] * s, p[3], p[2] * c } };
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
    for (int i = 0; i < 2; i++) {
        if (front_drawing[i]) {
            rspq_block_free(front_drawing[i]);
            front_drawing[i] = NULL;
        }
    }
    free(shape);
    shape = NULL;
}

static void quad (const pose_t *pose, vec3_t a, vec3_t b, vec3_t c, vec3_t d, vec3_t normal, color_t color) {
    scene3d_polygon(pose, (vec3_t[]) { a, b, c, d }, 4, normal, color);
}

/** An ellipse on the front. */
static void disc (const pose_t *pose, float x, float y, float rx, float ry, float z, color_t color) {
    vec3_t points[16];
    for (int i = 0; i < 16; i++) {
        float a = i * (float)M_PI / 8;
        points[i] = (vec3_t) { x + (rx * cosf(a)), y + (ry * sinf(a)), z };
    }
    scene3d_polygon(pose, points, 16, ahead, color);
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
    const float y = 22.0f, r = 11.5f, z = FRONT_Z + 3.0f;
    // The ring sticks out a little
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 8, b = (i + 1) * (float)M_PI / 8;
        quad(pose, (vec3_t) { x + (r * cosf(a)), y + (r * sinf(a)), z }, (vec3_t) { x + (r * cosf(a)), y + (r * sinf(a)), FRONT_Z },
            (vec3_t) { x + (r * cosf(b)), y + (r * sinf(b)), FRONT_Z }, (vec3_t) { x + (r * cosf(b)), y + (r * sinf(b)), z },
            (vec3_t) { cosf((a + b) / 2), sinf((a + b) / 2), 0 }, light_gray);
    }
    disc(pose, x, y, r, r, z, light_gray);
    arch(pose, x, y, 8.6f, -4.2f, z + 0.1f, line_color);
    arch(pose, x, y, 6.6f, -2.8f, z + 0.2f, RGBA32(0x98, 0x98, 0x9C, 0xFF));
    for (int i = -1; i <= 1; i++) {
        disc(pose, x + (i * 3.8f), y - 0.2f, 1.45f, 1.45f, z + 0.3f, line_color);
    }
}

static void draw_foot (const pose_t *pose, float x) {
    pose_t foot = *pose;
    foot.position.x += pose->scale * ((pose->rotation[0][0] * x) + (pose->rotation[0][2] * FOOT_Z));
    foot.position.y += pose->scale * ((pose->rotation[1][0] * x) + (pose->rotation[1][2] * FOOT_Z));
    foot.position.z += pose->scale * ((pose->rotation[2][0] * x) + (pose->rotation[2][2] * FOOT_Z));
    scene3d_grid(&foot, shape->foot, FOOT_COLUMNS, FOOT_ROWS, charcoal);
    for (int i = 0; i < FOOT_COLUMNS - 1; i++) {
        vec3_t a = shape->foot[((FOOT_ROWS - 1) * FOOT_COLUMNS) + i].position, b = shape->foot[((FOOT_ROWS - 1) * FOOT_COLUMNS) + i + 1].position;
        vec3_t n = { (a.x + b.x) / (2 * FOOT_RADIUS), 0, (a.z + b.z) / (2 * FOOT_RADIUS) };
        a.x *= 1.004f; a.z *= 1.004f; b.x *= 1.004f; b.z *= 1.004f;
        #define RING(y0, y1) quad(&foot, (vec3_t) { a.x, y0, a.z }, (vec3_t) { b.x, y0, b.z }, (vec3_t) { b.x, y1, b.z }, (vec3_t) { a.x, y1, a.z }, n, line_color)
        RING(SEAM_Y - 0.5f, SEAM_Y + 0.5f);
        RING(5.0f, 6.0f);
        #undef RING
    }
}

static void draw_face (const pose_t *pose, float on) {
    scene3d_grid(pose, shape->face, FACE_COLUMNS, FACE_ROWS, charcoal);
    const float z = FRONT_Z + 0.2f;
    quad(pose, (vec3_t) { -80, SEAM_Y - 0.5f, z }, (vec3_t) { 80, SEAM_Y - 0.5f, z }, (vec3_t) { 80, SEAM_Y + 0.5f, z }, (vec3_t) { -80, SEAM_Y + 0.5f, z }, ahead, line_color);
    // The black panel, without the name on it
    static const float panel[][2] = { { -17, 15 }, { 17, 15 }, { 20.5f, 17.5f }, { 25, 44 }, { 23, 48.5f }, { 12.5f, 51 }, { 0, 52 }, { -12.5f, 51 }, { -23, 48.5f }, { -25, 44 }, { -20.5f, 17.5f } };
    vec3_t points[11];
    for (int i = 0; i < 11; i++) {
        points[i] = (vec3_t) { panel[i][0], panel[i][1], z + 0.2f };
    }
    scene3d_polygon(pose, points, 11, ahead, RGBA32(0x06, 0x06, 0x08, 0xFF));
    // The light
    float glow = 0.25f + (0.75f * on);
    surface_point_t light[13] = { { { 0, 9.5f, z + 0.3f }, { 0, 0, 0 } } };
    for (int i = 0; i < 12; i++) {
        float a = i * (float)M_PI / 6;
        light[i + 1].position = (vec3_t) { 6.5f * cosf(a), 9.5f + (2.3f * sinf(a)), z + 0.3f };
        light[i + 1].normal = (vec3_t) { 0, 0, 0 };
    }
    scene3d_fan(pose, light, 13, RGBA32((int)(255 * glow), (int)(210 * on), (int)(200 * on), 0xFF), RGBA32((int)(230 * glow), (int)(20 * on), (int)(24 * on), 0xFF));
    draw_port(pose, -67);
    draw_port(pose, -39);
    draw_port(pose, 39);
    draw_port(pose, 67);
}

/** A line on the top through points of x and z. */
static void top_line (const pose_t *pose, const float (*points)[2], int count, float width, color_t color) {
    for (int i = 0; i < count - 1; i++) {
        vec3_t a = on_top(points[i][0], points[i][1]), b = on_top(points[i + 1][0], points[i + 1][1]);
        scene3d_line(pose, a, b, width, up, color);
    }
}

/** A button in a shallow well: `move` is how far it is pushed to the back. */
static void draw_button (const pose_t *pose, float x, float z, float move, bool ridge) {
    surface_point_t well[21], button[21];
    vec3_t slope = normal_at(x, z);
    for (int i = 0; i <= 20; i++) {
        float a = (i - 1) * (float)M_PI / 10, r = i == 0 ? 0.0f : 1.0f;
        // Long and round at both ends
        float wx = 11.0f * r * cosf(a), wz = -((7.5f * r * (sinf(a) > 0 ? 1.0f : -1.0f) * (fabsf(sinf(a)) > 0.01f)) + (11.0f * r * sinf(a)));
        float bx = 9.0f * r * cosf(a), bz = -((3.5f * r * (sinf(a) > 0 ? 1.0f : -1.0f) * (fabsf(sinf(a)) > 0.01f)) + (9.0f * r * sinf(a))) - move;
        well[i] = (surface_point_t) { on_top(x + wx, z + wz), slope };
        float edge = 0.42f * r;
        vec3_t n = { slope.x + (edge * cosf(a)), slope.y, slope.z - (edge * sinf(a)) };
        float scale = 1.0f / sqrtf((n.x * n.x) + (n.y * n.y) + (n.z * n.z));
        button[i] = (surface_point_t) { { x + bx, on_top(x + bx, z + bz).y + (r > 0 ? 0.6f : 1.6f), z + bz }, { n.x * scale, n.y * scale, n.z * scale } };
    }
    scene3d_fan(pose, well, 21, RGBA32(0x1C, 0x1C, 0x1E, 0xFF), RGBA32(0x2C, 0x2C, 0x2E, 0xFF));
    scene3d_fan(pose, button, 21, RGBA32(0x44, 0x44, 0x48, 0xFF), charcoal);
    if (ridge) {
        // The part for the finger
        for (int i = 0; i < 6; i++) {
            float a = -7.5f + (i * 2.5f), b = a + 2.5f;
            float za = z - move - 3.0f - (0.06f * (56.0f - (a * a))), zb = z - move - 3.0f - (0.06f * (56.0f - (b * b)));
            vec3_t p = on_top(x + a, za), q = on_top(x + b, zb);
            p.y += 1.7f;
            q.y += 1.7f;
            scene3d_line(pose, p, q, 2.6f, up, RGBA32(0x74, 0x74, 0x7C, 0xFF));
            p.z += 1.8f;
            q.z += 1.8f;
            scene3d_line(pose, p, q, 1.2f, up, RGBA32(0x1A, 0x1A, 0x1C, 0xFF));
        }
    }
}

static void draw_details (const pose_t *pose, float on) {
    // Air holes, leaning, along the bottom of the valley
    for (int i = 0; i < 22; i++) {
        float x = -53.0f + (i * 5.0f), s = x / 56.0f;
        float z0 = -20.5f, z1 = z0 + 6.0f + (9.0f * (1.0f - (s * s)));
        vec3_t a = on_top(x, z0), b = on_top(x - 3.0f, z1);
        quad(pose, (vec3_t) { b.x, b.y, b.z }, (vec3_t) { b.x + 2.6f, b.y, b.z }, (vec3_t) { a.x + 2.6f, a.y, a.z }, a, (vec3_t) { 0, 0, 0 }, RGBA32(0x05, 0x05, 0x06, 0xFF));
    }

    // The cover of the memory
    static const float cover[][2] = {
        { -31, 13 }, { -29, 9.5f }, { -20, 6.5f }, { -10, 5 }, { 0, 4.5f }, { 10, 5 }, { 20, 6.5f }, { 29, 9.5f }, { 31, 13 },
        { 34, 38 }, { 32, 43 }, { 20, 45.5f }, { 0, 47 }, { -20, 45.5f }, { -32, 43 }, { -34, 38 }, { -31, 13 },
    };
    top_line(pose, cover, 17, 1.0f, line_color);
    vec3_t t[4] = { on_top(-7, 11.5f), on_top(7, 11.5f), on_top(7, 6.5f), on_top(-7, 6.5f) };
    quad(pose, t[0], t[1], t[2], t[3], up, line_color);
    vec3_t u[4] = { on_top(-5.8f, 11), on_top(5.8f, 11), on_top(5.8f, 8.5f), on_top(-5.8f, 8.5f) };
    quad(pose, u[0], u[1], u[2], u[3], up, charcoal);

    draw_button(pose, -73, 36, -5.0f + (10.0f * on), true);
    draw_button(pose, 73, 36, 0.0f, false);
}

static void draw_back (const pose_t *pose) {
    // On the table: a soft shadow
    surface_point_t shadow[25] = { { { 0, 0, 10 }, { 0, 0, 0 } } };
    for (int i = 0; i < 24; i++) {
        float a = i * (float)M_PI / 12, c = cosf(a), s = sinf(a);
        shadow[i + 1].position = (vec3_t) { 178.0f * (c > 0 ? 1 : -1) * powf(fabsf(c), 0.6f), 0, 12.0f - (138.0f * (s > 0 ? 1 : -1) * powf(fabsf(s), 0.6f)) };
        shadow[i + 1].normal = (vec3_t) { 0, 0, 0 };
    }
    scene3d_begin_shadow();
    scene3d_fan(pose, shadow, 25, RGBA32(0, 0, 0, 0xFF), RGBA32(0, 0, 0, 0));

    scene3d_set_material(&plastic);
    scene3d_begin_plain();
    scene3d_grid(pose, shape->back, COLUMNS, BACK_ROWS, charcoal);

    // Beside the slot
    surface_point_t side[2 * (SLOT_COLUMN + 1)];
    for (int right = 0; right <= 1; right++) {
        int from = right ? COLUMNS - 1 - SLOT_COLUMN : 0;
        for (int i = 0; i <= SLOT_COLUMN; i++) {
            side[i] = shape->back[((BACK_ROWS - 1) * COLUMNS) + from + i];
            side[SLOT_COLUMN + 1 + i] = shape->front[from + i];
        }
        scene3d_grid(pose, side, SLOT_COLUMN + 1, 2, charcoal);
    }

    // The slot: dark, with its back wall
    const float xs = SLOT_X;
    for (int i = -3; i < 3; i++) {
        // Its edge follows the valley
        float x0 = i * xs / 3, x1 = (i + 1) * xs / 3;
        vec3_t a = { x0, height_at(x0, SLOT_FRONT), SLOT_FRONT }, b = { x1, height_at(x1, SLOT_FRONT), SLOT_FRONT };
        vec3_t c = { x1, height_at(x1, SLOT_BACK), SLOT_BACK }, d = { x0, height_at(x0, SLOT_BACK), SLOT_BACK };
        quad(pose, a, b, c, d, (vec3_t) { 0, 0, 0 }, RGBA32(0x04, 0x04, 0x05, 0xFF));
        quad(pose, (vec3_t) { x0, height_at(0, SLOT_BACK) - FLAP_DEPTH, SLOT_BACK }, (vec3_t) { x1, height_at(0, SLOT_BACK) - FLAP_DEPTH, SLOT_BACK }, c, d,
            (vec3_t) { 0, 0.5f, 0.86f }, RGBA32(0x24, 0x24, 0x27, 0xFF));
    }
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

static void draw_front (const pose_t *pose, float on) {
    scene3d_set_material(&plastic);
    scene3d_begin_plain();
    draw_face(pose, on);
    draw_foot(pose, -FOOT_X);
    draw_foot(pose, FOOT_X);
    // From the feet to the sides
    for (int side = -1; side <= 1; side += 2) {
        vec3_t a = { side * 116.0f, 38, 70 }, b = { side * 130.3f, 33, 70 }, c = { side * 116.5f, 40, -40 };
        scene3d_polygon(pose, (vec3_t[]) { a, side > 0 ? b : c, side > 0 ? c : b }, 3, (vec3_t) { side * 0.55f, 0.83f, 0 }, charcoal);
    }
    scene3d_grid(pose, shape->front, COLUMNS, FRONT_ROWS, charcoal);
    draw_details(pose, on);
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
    if (!front_drawing[on]) {
        rspq_block_begin();
        draw_front(pose, on ? 1.0f : 0.0f);
        front_drawing[on] = rspq_block_end();
    }
    rspq_block_run(front_drawing[on]);
}
