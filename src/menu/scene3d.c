/**
 * @file scene3d.c
 * @brief Draws convex 3D shapes with light and images on them, without a depth buffer
 * @ingroup menu
 */

#include <math.h>

#include "scene3d.h"
#include "strips.h"
#include "utils/utils.h"

#define CAMERA_DISTANCE (4.5f)
#define FOCAL_LENGTH    (1080.0f)   // In pixels
#define POINTS_MAX      (16)
#define SMALL_AREA      (3000.0f)   // Twice the pixels of the first triangle
#define TILE_WIDTH      (40)        // As much of an image as fits in the texture memory
#define TILE_HEIGHT     (44)
#define MIRROR_LIGHT    (0.30f)
#define MIRROR_DEPTH    (0.42f)     // The reflection is gone this far below the floor

typedef struct {
    float x, y;
    float shade[4];
    float s, t, inv_w;
    bool hidden;        // Below the screen, or where the reflection has ended
} vertex_t;

static const rdpq_trifmt_t format_plain = { .pos_offset = 0, .shade_offset = 2, .tex_offset = -1, .z_offset = -1 };
static const rdpq_trifmt_t format_image = { .pos_offset = 0, .shade_offset = 2, .tex_offset = 6, .z_offset = -1 };

static const vec3_t light = { -0.42f, 0.57f, 0.70f };

const material_t scene3d_glossy = { .ambient = 0.34f, .diffuse = 0.72f, .shine = 0.55f, .sharpness = 5 };

static material_t material;
static float camera_sin = 0.0f;
static float camera_cos = 1.0f;
static float center_x = 320.0f, center_y = 240.0f;
static float screen_height = 480.0f;
static bool mirrored = false;
static float mirror_y;


static float dot (vec3_t a, vec3_t b) {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

static vec3_t rotate (const pose_t *pose, vec3_t v) {
    const float (*m)[3] = pose->rotation;
    return (vec3_t) {
        (m[0][0] * v.x) + (m[0][1] * v.y) + (m[0][2] * v.z),
        (m[1][0] * v.x) + (m[1][1] * v.y) + (m[1][2] * v.z),
        (m[2][0] * v.x) + (m[2][1] * v.y) + (m[2][2] * v.z),
    };
}

static vec3_t to_world (const pose_t *pose, vec3_t point) {
    vec3_t p = rotate(pose, point);
    return (vec3_t) {
        (p.x * pose->scale) + pose->position.x,
        (p.y * pose->scale) + pose->position.y,
        (p.z * pose->scale) + pose->position.z,
    };
}

static vec3_t to_camera (vec3_t p) {
    return (vec3_t) { p.x, (p.y * camera_cos) - (p.z * camera_sin), (p.y * camera_sin) + (p.z * camera_cos) };
}

static void place (vertex_t *v, vec3_t world) {
    v->hidden = false;
    if (mirrored) {
        v->hidden = world.y - mirror_y > MIRROR_DEPTH;
        world.y = (2.0f * mirror_y) - world.y;
    }
    vec3_t p = to_camera(world);
    v->inv_w = 1.0f / (CAMERA_DISTANCE - p.z);
    v->x = center_x + (p.x * FOCAL_LENGTH * v->inv_w);
    v->y = center_y - (p.y * FOCAL_LENGTH * v->inv_w);
    v->hidden = v->hidden || v->y > screen_height;
}

/** Twice the pixels of a triangle, negative when it is seen from behind. */
static float get_area (const vertex_t *a, const vertex_t *b, const vertex_t *c) {
    float area = ((b->x - a->x) * (c->y - a->y)) - ((c->x - a->x) * (b->y - a->y));
    return mirrored ? area : -area;
}

static bool is_visible (const vertex_t *a, const vertex_t *b, const vertex_t *c) {
    return get_area(a, b, c) > 0.0f;
}

/** Light from one lamp at the top left, with a highlight that moves over the surface. */
static void get_light (vec3_t world, vec3_t normal, float *diffuse, float *shine) {
    *diffuse = material.ambient + (material.diffuse * fmaxf(0.0f, dot(normal, light)));
    vec3_t eye = { -world.x, (CAMERA_DISTANCE * camera_sin) - world.y, (CAMERA_DISTANCE * camera_cos) - world.z };
    float scale = 1.0f / sqrtf(dot(eye, eye));
    vec3_t half = { (eye.x * scale) + light.x, (eye.y * scale) + light.y, (eye.z * scale) + light.z };
    float h = fmaxf(0.0f, dot(normal, half)) / sqrtf(dot(half, half));
    for (int i = 0; i < material.sharpness; i++) {
        h *= h;
    }
    *shine = material.shine * h;
    if (mirrored) {
        float fade = MIRROR_LIGHT * fmaxf(0.0f, 1.0f - ((world.y - mirror_y) / MIRROR_DEPTH));
        *diffuse *= fade;
        *shine *= fade;
    }
}

pose_t scene3d_pose (float yaw, float pitch, float roll, vec3_t position, float scale) {
    float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch), sr = sinf(roll), cr = cosf(roll);
    // Roll * pitch * yaw
    float a[3][3] = { { cy, 0, sy }, { sp * sy, cp, -sp * cy }, { -cp * sy, sp, cp * cy } };
    pose_t pose = { .position = position, .scale = scale };
    for (int i = 0; i < 3; i++) {
        pose.rotation[0][i] = (cr * a[0][i]) - (sr * a[1][i]);
        pose.rotation[1][i] = (sr * a[0][i]) + (cr * a[1][i]);
        pose.rotation[2][i] = a[2][i];
    }
    return pose;
}

void scene3d_face (pose_t *pose, vec3_t right, vec3_t down, vec3_t normal) {
    *pose = (pose_t) {
        .rotation = { { right.x, right.y, right.z }, { -down.x, -down.y, -down.z }, { normal.x, normal.y, normal.z } },
        .position = pose->position, .scale = pose->scale,
    };
}

/** What a rotation by this angle leaves as it is, with a length of 1. */
static vec3_t find_axis (const float m[3][3], float angle) {
    vec3_t axis = { m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1] };
    if (angle > 2.0f) {
        // At half a turn, these differences are 0. The longest column of the rest is safe.
        vec3_t sign = axis;
        float c = cosf(angle);
        int i = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : (m[1][1] > m[2][2] ? 1 : 2);
        float column[3] = { m[0][i] + m[i][0], m[1][i] + m[i][1], m[2][i] + m[i][2] };
        column[i] -= 2.0f * c;
        axis = (vec3_t) { column[0], column[1], column[2] };
        if (dot(axis, sign) < 0.0f) {
            axis = (vec3_t) { -axis.x, -axis.y, -axis.z };
        }
    }
    float length = sqrtf(dot(axis, axis));
    return length > 0.0f ? (vec3_t) { axis.x / length, axis.y / length, axis.z / length } : (vec3_t) { 0, 1, 0 };
}

pose_t scene3d_mix (const pose_t *from, const pose_t *to, float amount) {
    float all[3][3], part[3][3];        // The turn from one to the other, and the part of it
    for (int i = 0; i < 9; i++) {
        const float *a = to->rotation[i / 3], *b = from->rotation[i % 3];
        all[i / 3][i % 3] = (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
    }
    float angle = acosf(fminf(1.0f, fmaxf(-1.0f, (all[0][0] + all[1][1] + all[2][2] - 1.0f) / 2.0f)));
    vec3_t n = find_axis(all, angle);
    float s = sinf(angle * amount), c = cosf(angle * amount);
    const float axis[3] = { n.x, n.y, n.z };
    const float cross[3][3] = { { 0, -n.z, n.y }, { n.z, 0, -n.x }, { -n.y, n.x, 0 } };
    pose_t pose = {
        .position = {
            from->position.x + ((to->position.x - from->position.x) * amount),
            from->position.y + ((to->position.y - from->position.y) * amount),
            from->position.z + ((to->position.z - from->position.z) * amount),
        },
        .scale = from->scale + ((to->scale - from->scale) * amount),
    };
    for (int i = 0; i < 9; i++) {
        int row = i / 3, column = i % 3;
        part[row][column] = (row == column ? c : 0.0f) + (s * cross[row][column]) + ((1.0f - c) * axis[row] * axis[column]);
    }
    for (int i = 0; i < 9; i++) {
        const float *a = part[i / 3];
        pose.rotation[i / 3][i % 3] = (a[0] * from->rotation[0][i % 3]) + (a[1] * from->rotation[1][i % 3]) + (a[2] * from->rotation[2][i % 3]);
    }
    return pose;
}

float scene3d_get_scale (float pixels) {
    return pixels * CAMERA_DISTANCE / FOCAL_LENGTH;
}

void scene3d_set_camera (float down, float screen_x, float screen_y) {
    camera_sin = sinf(down);
    camera_cos = cosf(down);
    center_x = screen_x;
    center_y = screen_y;
    screen_height = display_get_height();
}

void scene3d_set_material (const material_t *new_material) {
    material = *new_material;
}

float scene3d_get_facing (const pose_t *pose, vec3_t point, vec3_t normal) {
    vec3_t p = to_world(pose, point);
    vec3_t n = rotate(pose, normal);
    if (mirrored) {
        p.y = (2.0f * mirror_y) - p.y;
        n.y = -n.y;
    }
    vec3_t eye = { -p.x, (CAMERA_DISTANCE * camera_sin) - p.y, (CAMERA_DISTANCE * camera_cos) - p.z };
    return dot(n, eye) / sqrtf(dot(eye, eye));
}

bool scene3d_is_mirrored (void) {
    return mirrored;
}

void scene3d_mirror (bool enabled, float floor_y) {
    mirrored = enabled;
    mirror_y = floor_y;
}

/** The lower or the higher of the two nearest shades of the screen, with `up` of the difference added. */
static int shade_near (float value, float up) {
    int level = (value * 31.0f / 255.0f) + up;
    return MIN(level, 31) << 3;
}

void scene3d_gradient_part (int y0, int y1, color_t top, color_t bottom, const area_t *part) {
    // Solid fills are 5 times as fast as shaded triangles. They can alternate two colors, enough to hide the steps.
    static const float up[2][2] = { { 0.125f, 0.625f }, { 0.875f, 0.375f } };
    rdpq_set_mode_fill(top);
    for (int y = MAX(y0, part->y0 - ((part->y0 - y0) & 1)); y < MIN(y1, part->y1); y += 2) {
        float t = (float)(y - y0) / (y1 - y0);
        float r = top.r + ((bottom.r - top.r) * t), g = top.g + ((bottom.g - top.g) * t), b = top.b + ((bottom.b - top.b) * t);
        const float *u = up[(y >> 1) & 1];
        rdpq_set_fill_color_stripes(RGBA32(shade_near(r, u[0]), shade_near(g, u[0]), shade_near(b, u[0]), 255),
            RGBA32(shade_near(r, u[1]), shade_near(g, u[1]), shade_near(b, u[1]), 255));
        rdpq_fill_rectangle(part->x0, MAX(y, part->y0), part->x1, MIN(y + 2, MIN(y1, part->y1)));
    }
}

void scene3d_gradient (int y0, int y1, color_t top, color_t bottom) {
    scene3d_gradient_part(y0, y1, top, bottom, &(area_t) { 0, y0, display_get_width(), y1 });
}

void scene3d_begin_plain (void) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_dithering(DITHER_BAYER_NONE);
}

void scene3d_begin_images (void) {
    // The light on the whole face is in the primitive color, the highlight in the vertices.
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, SHADE), (0, 0, 0, 1)));
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_dithering(DITHER_BAYER_NONE);
}

static void set_shade (vertex_t *v, color_t color, float diffuse, float shine) {
    v->shade[0] = fminf(1.0f, ((color.r / 255.0f) * diffuse) + shine);
    v->shade[1] = fminf(1.0f, ((color.g / 255.0f) * diffuse) + shine);
    v->shade[2] = fminf(1.0f, ((color.b / 255.0f) * diffuse) + shine);
    v->shade[3] = color.a / 255.0f;
}

void scene3d_begin_shadow (void) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_dithering(DITHER_BAYER_BAYER);
}

typedef struct {
    vertex_t v;
    vec3_t world;
    const vec3_t *normal;
    color_t color;
    bool lit;
} grid_point_t;

/** Many points are on the far side, so the light is computed when a point is needed. */
static void draw_grid_triangle (const pose_t *pose, grid_point_t *a, grid_point_t *b, grid_point_t *c) {
    if (!is_visible(&a->v, &b->v, &c->v) || (a->v.hidden && b->v.hidden && c->v.hidden)) {
        return;
    }
    grid_point_t *points[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        grid_point_t *p = points[i];
        if (!p->lit) {
            float diffuse = 1.0f, shine = 0.0f;
            if (dot(*p->normal, *p->normal) > 0.0f) {
                get_light(p->world, rotate(pose, *p->normal), &diffuse, &shine);
            }
            set_shade(&p->v, p->color, diffuse, shine);
            p->lit = true;
        }
    }
    rdpq_triangle(&format_plain, (float *)&a->v, (float *)&b->v, (float *)&c->v);
}

void scene3d_grid (const pose_t *pose, const surface_point_t *points, int columns, int rows, color_t color) {
    scene3d_grid_fade(pose, points, columns, rows, color, color);
}

void scene3d_grid_fade (const pose_t *pose, const surface_point_t *points, int columns, int rows, color_t first, color_t last) {
    grid_point_t line[2][columns];
    for (int row = 0; row < rows; row++) {
        grid_point_t *now = line[row & 1], *above = line[(row & 1) ^ 1];
        #define FADE(c) (first.c + (((last.c - first.c) * row) / (rows - 1)))
        color_t color = RGBA32(FADE(r), FADE(g), FADE(b), FADE(a));
        #undef FADE
        for (int i = 0; i < columns; i++) {
            const surface_point_t *p = &points[(row * columns) + i];
            now[i].world = to_world(pose, p->position);
            now[i].normal = &p->normal;
            now[i].color = color;
            now[i].lit = false;
            place(&now[i].v, now[i].world);
        }
        for (int i = 0; row > 0 && i < columns - 1; i++) {
            // Two tests, because one of the triangles can be empty
            draw_grid_triangle(pose, &above[i], &now[i], &above[i + 1]);
            draw_grid_triangle(pose, &above[i + 1], &now[i], &now[i + 1]);
        }
    }
}

void scene3d_find_normals (surface_point_t *points, int columns, int rows) {
    for (int row = 0; row < rows; row++) {
        for (int i = 0; i < columns; i++) {
            #define AT(r, c) points[((r) * columns) + (c)].position
            vec3_t l = AT(row, MAX(i - 1, 0)), r = AT(row, MIN(i + 1, columns - 1));
            vec3_t u = AT(MAX(row - 1, 0), i), d = AT(MIN(row + 1, rows - 1), i);
            #undef AT
            vec3_t a = { r.x - l.x, r.y - l.y, r.z - l.z }, b = { d.x - u.x, d.y - u.y, d.z - u.z };
            vec3_t n = { (b.y * a.z) - (b.z * a.y), (b.z * a.x) - (b.x * a.z), (b.x * a.y) - (b.y * a.x) };
            float length = sqrtf(dot(n, n));
            length = length > 0.0f ? length : 1.0f;
            points[(row * columns) + i].normal = (vec3_t) { n.x / length, n.y / length, n.z / length };
        }
    }
}

void scene3d_fan (const pose_t *pose, const surface_point_t *points, int count, color_t center, color_t edge) {
    vertex_t first, before, v;
    for (int i = 0; i <= count; i++) {
        const surface_point_t *p = &points[i == count ? 1 : i];
        vec3_t world = to_world(pose, p->position);
        float diffuse = 1.0f, shine = 0.0f;
        if (dot(p->normal, p->normal) > 0.0f) {
            get_light(world, rotate(pose, p->normal), &diffuse, &shine);
        }
        place(&v, world);
        set_shade(&v, i == 0 ? center : edge, diffuse, shine);
        if (i == 0) {
            first = v;
        } else if (i > 1 && is_visible(&first, &before, &v)) {
            rdpq_triangle(&format_plain, (float *)&first, (float *)&before, (float *)&v);
        }
        before = v;
    }
}

void scene3d_polygon (const pose_t *pose, const vec3_t *points, int count, vec3_t normal, color_t color) {
    vertex_t v[POINTS_MAX];
    vec3_t world[POINTS_MAX];
    bool hidden = true, small = false;
    assert(count <= POINTS_MAX);
    for (int i = 0; i < count; i++) {
        world[i] = to_world(pose, points[i]);
        place(&v[i], world[i]);
        hidden = hidden && v[i].hidden;
        if (i == 2) {
            float area = get_area(&v[0], &v[1], &v[2]);
            if (area <= 0.0f) {
                return;
            }
            // The light is about the same everywhere on a small one.
            small = area < SMALL_AREA;
        }
    }
    if (hidden) {
        return;
    }
    bool lit = dot(normal, normal) > 0.0f;
    normal = rotate(pose, normal);
    float diffuse = 1.0f, shine = 0.0f;
    for (int i = 0; i < count; i++) {
        if (lit && (i == 0 || !small)) {
            get_light(world[i], normal, &diffuse, &shine);
        }
        set_shade(&v[i], color, diffuse, shine);
    }
    for (int i = 1; i < count - 1; i++) {
        rdpq_triangle(&format_plain, (float *)&v[0], (float *)&v[i], (float *)&v[i + 1]);
    }
}

void scene3d_line (const pose_t *pose, vec3_t a, vec3_t b, float width, vec3_t normal, color_t color) {
    vec3_t d = { b.x - a.x, b.y - a.y, b.z - a.z };
    vec3_t side = { (normal.y * d.z) - (normal.z * d.y), (normal.z * d.x) - (normal.x * d.z), (normal.x * d.y) - (normal.y * d.x) };
    float scale = width / (2.0f * sqrtf(dot(side, side)));
    side = (vec3_t) { side.x * scale, side.y * scale, side.z * scale };
    scene3d_polygon(pose, (vec3_t[]) {
        { a.x - side.x, a.y - side.y, a.z - side.z }, { b.x - side.x, b.y - side.y, b.z - side.z },
        { b.x + side.x, b.y + side.y, b.z + side.z }, { a.x + side.x, a.y + side.y, a.z + side.z },
    }, 4, normal, color);
}

void scene3d_rectangle (const pose_t *pose, float x0, float y0, float x1, float y1, float z, color_t color) {
    if (z > 0) {
        scene3d_polygon(pose, (vec3_t[]) { { x0, y0, z }, { x1, y0, z }, { x1, y1, z }, { x0, y1, z } }, 4, (vec3_t) { 0, 0, 1 }, color);
    } else {
        scene3d_polygon(pose, (vec3_t[]) { { x1, y0, z }, { x0, y0, z }, { x0, y1, z }, { x1, y1, z } }, 4, (vec3_t) { 0, 0, -1 }, color);
    }
}

void scene3d_image (const pose_t *pose, const vec3_t corners[3], vec3_t normal, const surface_t *image, int s0, int t0, int s1, int t1) {
    vec3_t o = to_world(pose, corners[0]);
    vec3_t right = to_world(pose, corners[1]);
    vec3_t down = to_world(pose, corners[2]);
    vertex_t test[3];
    place(&test[0], o);
    place(&test[1], down);
    place(&test[2], right);
    if (!is_visible(&test[0], &test[1], &test[2])) {
        return;
    }

    normal = rotate(pose, normal);
    int columns = (s1 - s0 + TILE_WIDTH - 1) / TILE_WIDTH;
    int rows = (t1 - t0 + TILE_HEIGHT - 1) / TILE_HEIGHT;
    vertex_t line[2][columns + 1];
    bool plain = strips_can_draw(image);
    if (plain) {
        strips_begin(image, TILE_WIDTH + 1);
    }
    for (int row = 0; row <= rows; row++) {
        vertex_t *now = line[row & 1], *above = line[(row & 1) ^ 1];
        int t = row == rows ? t1 : t0 + (row * TILE_HEIGHT);
        float v = (float)(t - t0) / (t1 - t0);
        float light_here = 1.0f;
        for (int column = 0; column <= columns; column++) {
            int s = column == columns ? s1 : s0 + (column * TILE_WIDTH);
            float u = (float)(s - s0) / (s1 - s0);
            vec3_t world = {
                o.x + ((right.x - o.x) * u) + ((down.x - o.x) * v),
                o.y + ((right.y - o.y) * u) + ((down.y - o.y) * v),
                o.z + ((right.z - o.z) * u) + ((down.z - o.z) * v),
            };
            place(&now[column], world);
            now[column].s = s;
            now[column].t = t;
            float shine;
            get_light(world, normal, &light_here, &shine);
            for (int i = 0; i < 3; i++) {
                now[column].shade[i] = shine;
            }
            now[column].shade[3] = 1.0f;
        }
        if (row == 0) {
            continue;
        }
        uint8_t level = fminf(255.0f, light_here * 255.0f);
        rdpq_set_prim_color(RGBA32(level, level, level, 255));
        for (int column = 0; column < columns; column++) {
            if (above[column].hidden && above[column + 1].hidden && now[column].hidden && now[column + 1].hidden) {
                continue;
            }
            int left = now[column].s, top = above[0].t;
            int right = MIN((int)now[column + 1].s + 1, image->width), bottom = MIN(t + 1, image->height);
            if (plain) {
                rdpq_load_tile(TILE0, left, top, right, bottom);
            } else {
                rdpq_tex_upload_sub(TILE0, image, NULL, left, top, right, bottom);
            }
            rdpq_triangle(&format_image, (float *)&above[column], (float *)&above[column + 1], (float *)&now[column]);
            rdpq_triangle(&format_image, (float *)&now[column], (float *)&above[column + 1], (float *)&now[column + 1]);
        }
    }
}

vec3_t scene3d_from_screen (float x, float y) {
    const float scale = CAMERA_DISTANCE / FOCAL_LENGTH;
    float up = (center_y - y) * scale;
    return (vec3_t) { (x - center_x) * scale, up * camera_cos, -up * camera_sin };
}

void scene3d_project (const pose_t *pose, vec3_t point, float *x, float *y) {
    vertex_t v;
    place(&v, to_world(pose, point));
    *x = v.x;
    *y = v.y;
}
