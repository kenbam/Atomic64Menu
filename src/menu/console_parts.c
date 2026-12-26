/**
 * @file console_parts.c
 * @brief What the 3D models of the console and of the 64DD have in common, in millimeters
 * @ingroup menu
 */

#include <math.h>

#include "console_parts.h"

#define FOOT_X          (105.0f)
#define FOOT_Z          (72.0f)
#define FOOT_RADIUS     (23.5f)
#define ROWS            PARTS_FOOT_ROWS
#define COLUMNS         PARTS_FOOT_COLUMNS
#define SIDE_COLUMNS    (5)
#define LIGHT_POINTS    (12)
#define SHADOW_POINTS   (24)

// Matte, and nearly the same brightness everywhere. Only the edges catch the light.
const material_t parts_plastic = { .ambient = 0.62f, .diffuse = 0.40f, .shine = 0.05f, .sharpness = 3 };
const material_t parts_edge_plastic = { .ambient = 0.62f, .diffuse = 0.46f, .shine = 0.20f, .sharpness = 4 };

const color_t parts_charcoal = RGBA32(0x42, 0x42, 0x45, 0xFF);
const color_t parts_side = RGBA32(0x37, 0x37, 0x3A, 0xFF);
const color_t parts_gap = RGBA32(0x17, 0x17, 0x19, 0xFF);
const color_t parts_rubber = RGBA32(0x20, 0x20, 0x22, 0xFF);
const color_t parts_light_gray = RGBA32(0xB4, 0xB4, 0xB8, 0xFF);


void parts_quad (const pose_t *pose, vec3_t a, vec3_t b, vec3_t c, vec3_t d, vec3_t normal, color_t color) {
    scene3d_polygon(pose, (vec3_t[]) { a, b, c, d }, 4, normal, color);
}

void parts_disc (const pose_t *pose, float x, float y, float radius, int count, float z, color_t color) {
    vec3_t points[16];
    for (int i = 0; i < count; i++) {
        float a = i * 2.0f * (float)M_PI / count;
        points[i] = (vec3_t) { x + (radius * cosf(a)), y + (radius * sinf(a)), z };
    }
    scene3d_polygon(pose, points, count, (vec3_t) { 0, 0, 1 }, color);
}

void parts_make_foot (parts_foot_t *foot, float height, float slope) {
    const float profile[ROWS][4] = {
        // Radius, height, and the direction of the surface outward and up
        { 0, height, 0, 1 }, { FOOT_RADIUS - 1.8f, height, 0, 1 }, { FOOT_RADIUS - 1.8f, height, 0.45f, 0.89f },
        { FOOT_RADIUS - 0.4f, height - 0.8f, 0.80f, 0.60f }, { FOOT_RADIUS, height - 2.5f, 1, 0.05f }, { FOOT_RADIUS, 0, 1, 0 },
    };
    for (int i = 0; i < COLUMNS; i++) {
        float a = (-0.62f + (1.24f * i / (COLUMNS - 1))) * (float)M_PI, s = sinf(a), c = cosf(a);
        // A little more square than a circle
        float r = powf(powf(fabsf(s), 2.6f) + powf(fabsf(c), 2.6f), -1.0f / 2.6f);
        for (int row = 0; row < ROWS; row++) {
            const float *p = profile[row];
            float z = p[0] * r * c;
            foot->points[(row * COLUMNS) + i] = (surface_point_t) {
                { p[0] * r * s, p[1] - (row < ROWS - 1 ? slope * z : 0.0f), z }, { p[2] * s, p[3], p[2] * c },
            };
        }
    }
}

static void draw_foot (const pose_t *pose, const parts_foot_t *shape, float x, float seam_y) {
    pose_t foot = *pose;
    foot.position.x += pose->scale * ((pose->rotation[0][0] * x) + (pose->rotation[0][2] * FOOT_Z));
    foot.position.y += pose->scale * ((pose->rotation[1][0] * x) + (pose->rotation[1][2] * FOOT_Z));
    foot.position.z += pose->scale * ((pose->rotation[2][0] * x) + (pose->rotation[2][2] * FOOT_Z));
    scene3d_set_material(&parts_plastic);
    scene3d_grid(&foot, shape->points, COLUMNS, 2, parts_charcoal);
    scene3d_set_material(&parts_edge_plastic);
    scene3d_grid(&foot, &shape->points[2 * COLUMNS], COLUMNS, ROWS - 2, parts_side);
    scene3d_set_material(&parts_plastic);
    // The line between the halves, and the rubber below
    surface_point_t ring[2 * COLUMNS];
    const struct { float y0, y1; color_t color; } rings[2] = { { seam_y - 0.4f, seam_y + 0.4f, parts_gap }, { 0, 5.5f, parts_rubber } };
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < COLUMNS; i++) {
            surface_point_t p = shape->points[((ROWS - 1) * COLUMNS) + i];
            p.position.x *= 1.004f;
            p.position.z *= 1.004f;
            p.position.y = rings[k].y1;
            ring[i] = p;
            p.position.y = rings[k].y0;
            ring[COLUMNS + i] = p;
        }
        scene3d_grid(&foot, ring, COLUMNS, 2, rings[k].color);
    }
}

void parts_draw_feet (const pose_t *pose, const parts_foot_t *foot, float seam_y) {
    draw_foot(pose, foot, -FOOT_X, seam_y);
    draw_foot(pose, foot, FOOT_X, seam_y);
}

void parts_draw_foot_sides (const pose_t *pose, float top_y, float edge_y, float seam_y) {
    static const float curve[SIDE_COLUMNS][3] = {
        // Distance to the front and to the middle of the foot, and the direction outward
        { 6.4f, 12.0f, 0.42f }, { 3.4f, 16.5f, 0.55f }, { 1.5f, 20.0f, 0.42f }, { 0.4f, 24.0f, 0.2f }, { 0, 29.0f, 0 },
    };
    for (int side = -1; side <= 1; side += 2) {
        surface_point_t points[3 * SIDE_COLUMNS], lines[4 * SIDE_COLUMNS];
        for (int i = 0; i < SIDE_COLUMNS; i++) {
            const float *c = curve[side < 0 ? i : SIDE_COLUMNS - 1 - i];
            float x = side * (FOOT_X - c[1]), z = PARTS_FACE_Z + 0.1f + c[0];
            const float heights[3] = { top_y - (0.9f * c[0]), edge_y - (0.4f * c[0]), 5.0f - (0.75f * c[0]) };
            vec3_t normal = { -side * c[2], 0, sqrtf(1.0f - (c[2] * c[2])) };
            for (int row = 0; row < 3; row++) {
                points[(row * SIDE_COLUMNS) + i] = (surface_point_t) { { x, heights[row], z - (row == 0 ? c[0] : 0) }, normal };
            }
            const float line_heights[4] = { seam_y + 0.4f, seam_y - 0.4f, 5.5f, 5.0f - (0.75f * c[0]) };
            for (int row = 0; row < 4; row++) {
                lines[(row * SIDE_COLUMNS) + i] = (surface_point_t) { { x, line_heights[row], z + 0.15f }, normal };
            }
        }
        scene3d_set_material(&parts_edge_plastic);
        scene3d_grid(pose, points, SIDE_COLUMNS, 3, parts_side);
        scene3d_set_material(&parts_plastic);
        scene3d_grid(pose, lines, SIDE_COLUMNS, 2, parts_gap);
        scene3d_grid(pose, &lines[2 * SIDE_COLUMNS], SIDE_COLUMNS, 2, parts_rubber);
    }
}

void parts_draw_light (const pose_t *pose, float y, color_t color, bool on) {
    const float z = PARTS_FACE_Z + 0.5f, glow = on ? 1.0f : 0.25f;
    surface_point_t light[LIGHT_POINTS + 1] = { { { 0, y, z }, { 0, 0, 0 } } };
    for (int i = 0; i < LIGHT_POINTS; i++) {
        float a = i * 2.0f * (float)M_PI / LIGHT_POINTS;
        light[i + 1] = (surface_point_t) { { 6.5f * cosf(a), y + (2.3f * sinf(a)), z }, { 0, 0, 0 } };
    }
    #define HOT(c) (on ? (c + (4 * 255)) / 5 : c * glow)
    #define EDGE(c) (c * glow)
    scene3d_fan(pose, light, LIGHT_POINTS + 1, RGBA32((int)HOT(color.r), (int)HOT(color.g), (int)HOT(color.b), 0xFF),
        RGBA32((int)EDGE(color.r), (int)EDGE(color.g), (int)EDGE(color.b), 0xFF));
    #undef HOT
    #undef EDGE
}

void parts_draw_shadow (const pose_t *pose) {
    surface_point_t shadow[SHADOW_POINTS + 1] = { { { 0, 0, 10 }, { 0, 0, 0 } } };
    for (int i = 0; i < SHADOW_POINTS; i++) {
        float a = i * 2.0f * (float)M_PI / SHADOW_POINTS, c = cosf(a), s = sinf(a);
        shadow[i + 1] = (surface_point_t) {
            { 172.0f * (c > 0 ? 1 : -1) * powf(fabsf(c), 0.6f), 0, 12.0f - (132.0f * (s > 0 ? 1 : -1) * powf(fabsf(s), 0.6f)) }, { 0, 0, 0 },
        };
    }
    scene3d_begin_shadow();
    scene3d_fan(pose, shadow, SHADOW_POINTS + 1, RGBA32(0, 0, 0, 0xFF), RGBA32(0, 0, 0, 0));
}
