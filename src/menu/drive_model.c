/**
 * @file drive_model.c
 * @brief The 64DD in 3D, in millimeters, seen from the front and above
 * @ingroup menu
 *
 * Measured from photos. Everything above the middle of the slot is drawn after the disk.
 */

#include <math.h>
#include <stdlib.h>

#include "console_parts.h"
#include "drive_model.h"

#define TOP             DRIVE_HEIGHT
#define FACE_TOP        (52.5f)     // The edge above it is round, with a gap to the console
#define SEAM_Y          (27.0f)
#define FACE_X          (84.0f)
#define FRAME_Z         (PARTS_FACE_Z + 1.6f)
#define SLOT_X          (51.8f)
#define SLOT_BOTTOM     (15.6f)
#define SLOT_TOP        (27.6f)
#define BUTTON_X        (59.2f)
#define BUTTON_Y        (20.5f)
#define BUTTON_RADIUS   (6.4f)
#define CORNER          (5)         // Points of a round corner
#define HALF            (2 * CORNER + 2)    // Points of the upper or the lower half of a frame

typedef struct {
    float x, bottom, top, radius, z;
} frame_t;

// The rough frame around the opening, and the walls that lead to the slot
static const frame_t frame_gap = { 76.8f, 7.2f, 47.3f, 8.6f, PARTS_FACE_Z };
static const frame_t frame_side = { 76.0f, 8.0f, 46.5f, 8.0f, PARTS_FACE_Z };
static const frame_t frame_outside = { 75.4f, 8.6f, 45.8f, 7.6f, FRAME_Z };
static const frame_t frame_inside = { 69.5f, 10.5f, 38.0f, 5.0f, FRAME_Z };
static const frame_t frame_back = { 67.0f, 13.6f, 36.5f, 3.5f, DRIVE_SLOT_Z };

static const color_t frame_color = RGBA32(0x2C, 0x2C, 0x2E, 0xFF);
static const color_t wall_color = RGBA32(0x32, 0x32, 0x34, 0xFF);
static const color_t back_color = RGBA32(0x1D, 0x1D, 0x1F, 0xFF);

static parts_foot_t *foot = NULL;
// Nothing of it moves, only the light changes.
static rspq_block_t *behind_drawing = NULL;
static rspq_block_t *front_drawing = NULL;


bool drive_model_init (void) {
    if (!foot) {
        foot = malloc(sizeof(*foot));
        if (foot) {
            parts_make_foot(foot, TOP, 0.0f);
        }
    }
    return foot != NULL;
}

void drive_model_free (void) {
    if (behind_drawing) {
        rspq_wait();
        rspq_block_free(behind_drawing);
        behind_drawing = NULL;
    }
    if (front_drawing) {
        rspq_block_free(front_drawing);
        front_drawing = NULL;
    }
    free(foot);
    foot = NULL;
}

/** Points of the upper half from left to right, or of the lower half from right to left. */
static void get_half (const frame_t *f, bool upper, vec3_t *points, vec3_t *normals) {
    float middle = DRIVE_SLOT_Y, sign = upper ? -1.0f : 1.0f;
    points[0] = (vec3_t) { sign * f->x, middle, f->z };
    points[HALF - 1] = (vec3_t) { -sign * f->x, middle, f->z };
    normals[0] = (vec3_t) { sign, 0, 0 };
    normals[HALF - 1] = (vec3_t) { -sign, 0, 0 };
    float y = upper ? f->top - f->radius : f->bottom + f->radius;
    for (int i = 0; i < 2 * CORNER; i++) {
        bool second = i >= CORNER;
        float a = ((i % CORNER) + (second ? CORNER - 1 : 0)) * (float)M_PI / (2 * (CORNER - 1));
        float nx = sign * cosf(a), ny = -sign * sinf(a);
        points[i + 1] = (vec3_t) { ((second ? -sign : sign) * (f->x - f->radius)) + (f->radius * nx), y + (f->radius * ny), f->z };
        normals[i + 1] = (vec3_t) { nx, ny, 0 };
    }
}

/** The surface between two frames. `out` is how much it faces away from the middle, and the rest is to the front. */
static void draw_between (const pose_t *pose, const frame_t *from, const frame_t *to, bool upper, float out, color_t color) {
    surface_point_t points[2 * HALF];
    vec3_t position[HALF], normal[HALF];
    float front = sqrtf(1.0f - (out * out));
    for (int row = 0; row < 2; row++) {
        get_half(row ? to : from, upper, position, normal);
        for (int i = 0; i < HALF; i++) {
            points[(row * HALF) + i] = (surface_point_t) { position[i], { normal[i].x * out, normal[i].y * out, front } };
        }
    }
    scene3d_grid(pose, points, HALF, 2, color);
}

static void draw_frame (const pose_t *pose, bool upper) {
    draw_between(pose, &frame_gap, &frame_side, upper, 0.0f, parts_gap);
    scene3d_set_material(&parts_edge_plastic);
    draw_between(pose, &frame_side, &frame_outside, upper, 0.75f, parts_charcoal);
    scene3d_set_material(&parts_plastic);
    draw_between(pose, &frame_outside, &frame_inside, upper, 0.0f, frame_color);
}

static void face_part (const pose_t *pose, float x0, float y0, float x1, float y1, float z, color_t color) {
    scene3d_rectangle(pose, x0, y0, x1, y1, z, color);
}

static void draw_button (const pose_t *pose) {
    const float z0 = DRIVE_SLOT_Z, z1 = DRIVE_SLOT_Z + 7.0f;
    surface_point_t side[2 * 9];
    for (int i = 0; i < 9; i++) {
        // The upper half, from left to right
        float a = (float)M_PI * (1.0f - (i / 8.0f)), c = cosf(a), s = sinf(a);
        side[i] = (surface_point_t) { { BUTTON_X + (BUTTON_RADIUS * c), BUTTON_Y + (BUTTON_RADIUS * s), z0 }, { c, s, 0 } };
        side[9 + i] = side[i];
        side[9 + i].position.z = z1;
    }
    scene3d_grid(pose, side, 9, 2, RGBA32(0x8C, 0x8C, 0x90, 0xFF));
    parts_disc(pose, BUTTON_X, BUTTON_Y, BUTTON_RADIUS, 16, z1, RGBA32(0xA6, 0xA6, 0xAA, 0xFF));
}

static void draw_behind (const pose_t *pose) {
    parts_draw_shadow(pose);
    scene3d_begin_plain();
    scene3d_set_material(&parts_plastic);
    // The face, with the bottom set back
    face_part(pose, -FACE_X, 7.0f, FACE_X, FACE_TOP, PARTS_FACE_Z, parts_side);
    face_part(pose, -FACE_X, 2.5f, FACE_X, 7.0f, PARTS_FACE_Z - 1.0f, parts_gap);
    draw_frame(pose, false);

    // The walls catch the light from above, and the back is in the shadow
    draw_between(pose, &frame_inside, &frame_back, false, -0.8f, wall_color);
    const float z = DRIVE_SLOT_Z;
    face_part(pose, -frame_back.x, frame_back.bottom, frame_back.x, SLOT_TOP, z, back_color);
    // The raised plate beside the slot
    face_part(pose, -65.0f, 14.0f, -53.6f, SLOT_TOP + 4.0f, z + 0.2f, RGBA32(0x28, 0x28, 0x2A, 0xFF));

    // The slot, with its flap
    face_part(pose, -SLOT_X - 0.9f, SLOT_BOTTOM - 0.9f, SLOT_X + 0.9f, SLOT_TOP, z + 0.2f, RGBA32(0x34, 0x34, 0x37, 0xFF));
    face_part(pose, -SLOT_X, SLOT_BOTTOM, SLOT_X, SLOT_TOP, z + 0.3f, RGBA32(0x08, 0x08, 0x09, 0xFF));
    face_part(pose, -SLOT_X + 2.0f, SLOT_BOTTOM + 2.0f, SLOT_X - 2.0f, SLOT_TOP - 2.6f, z + 0.4f, RGBA32(0x17, 0x17, 0x19, 0xFF));
    draw_button(pose);

    parts_draw_feet(pose, foot, SEAM_Y);
    parts_draw_foot_sides(pose, TOP, TOP - 1.5f, SEAM_Y);
}

static void draw_front (const pose_t *pose) {
    scene3d_begin_plain();
    scene3d_set_material(&parts_plastic);
    const float z = DRIVE_SLOT_Z + 0.5f;
    face_part(pose, -52.7f, SLOT_TOP, 52.7f, frame_back.top + 2.0f, z, back_color);
    draw_frame(pose, true);
    // Above the frame, with the round edge at the top in the shadow of the console
    face_part(pose, -FACE_X + 8.0f, frame_side.top - 0.2f, FACE_X - 8.0f, FACE_TOP, PARTS_FACE_Z, parts_side);
    static const float edge[4][4] = {
        // Height, distance to the front, and the direction up and to the front
        { TOP - 0.3f, 6.0f, 1.0f, 0.0f }, { TOP - 0.6f, 2.6f, 0.92f, 0.38f }, { TOP - 1.8f, 0.7f, 0.70f, 0.71f }, { FACE_TOP, 0.0f, 0.10f, 0.99f },
    };
    surface_point_t round[4 * 2];
    for (int row = 0; row < 4; row++) {
        for (int i = 0; i < 2; i++) {
            const float *e = edge[row];
            round[(row * 2) + i] = (surface_point_t) { { i ? FACE_X : -FACE_X, e[0], PARTS_FACE_Z - e[1] }, { 0, e[2], e[3] } };
        }
    }
    parts_quad(pose, (vec3_t) { -FACE_X, TOP - 0.3f, 80.0f }, (vec3_t) { FACE_X, TOP - 0.3f, 80.0f }, (vec3_t) { FACE_X, TOP + 9.0f, 70.0f }, (vec3_t) { -FACE_X, TOP + 9.0f, 70.0f },
        (vec3_t) { 0, 0, 0 }, RGBA32(0x04, 0x04, 0x05, 0xFF));
    scene3d_grid_fade(pose, round, 2, 4, RGBA32(0x10, 0x10, 0x11, 0xFF), parts_side);
    parts_draw_light(pose, 50.2f, RGBA32(0xF0, 0x8C, 0x10, 0xFF), false);
}

void drive_model_record (const pose_t *pose) {
    if (!behind_drawing) {
        rspq_block_begin();
        draw_behind(pose);
        behind_drawing = rspq_block_end();
        rspq_block_begin();
        draw_front(pose);
        front_drawing = rspq_block_end();
    }
}

void drive_model_draw_behind (void) {
    rspq_block_run(behind_drawing);
}

void drive_model_draw_front (const pose_t *pose, bool on) {
    rspq_block_run(front_drawing);
    if (on) {
        scene3d_begin_plain();
        parts_draw_light(pose, 50.2f, RGBA32(0xF0, 0x8C, 0x10, 0xFF), true);
    }
}
