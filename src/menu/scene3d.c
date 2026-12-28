/**
 * @file scene3d.c
 * @brief Draws convex 3D shapes with light and images on them, without a depth buffer
 * @ingroup menu
 */

#include <math.h>
#include <string.h>

#include "scene3d.h"
#include "strips.h"
#include "utils/utils.h"

#define CAMERA_DISTANCE (4.5f)
#define NEAREST         (0.05f)     // From the camera. A division by zero stops the console
#define FOCAL_LENGTH    (1080.0f)   // In pixels
#define POINTS_MAX      (16)
#define SMALL_AREA      (3000.0f)   // Twice the pixels of the first triangle
#define TILE_WIDTH      (40)        // As much of an image as fits in the texture memory
#define TILE_HEIGHT     (44)
#define AREA_MIN        (1.0f)      // Also of the empty triangles where a surface ends in a point or is seen from the edge
#define MIRROR_LIGHT    (0.30f)
#define MIRROR_DEPTH    (0.42f)     // The reflection is gone this far below the floor

typedef struct {
    float x, y;
    float shade[4];
    float s, t, inv_w;
    float reflected;    // How much of the reflection is left, the rest is the floor. 1 outside of a reflection
    uint8_t outside;    // On which sides of the screen. Below it is also where the reflection has ended.
} vertex_t;

enum { OUT_LEFT = 1, OUT_RIGHT = 2, OUT_ABOVE = 4, OUT_BELOW = 8 };

static const rdpq_trifmt_t format_plain = { .pos_offset = 0, .shade_offset = 2, .tex_offset = -1, .z_offset = -1 };
static const rdpq_trifmt_t format_image = { .pos_offset = 0, .shade_offset = 2, .tex_offset = 6, .z_offset = -1 };

#define SHINE_MAX (0.48f)   // Added to an image. The RDP makes a sum of 1.5 or more black.

static const vec3_t light = { -0.42f, 0.57f, 0.70f };

const material_t scene3d_glossy = { .ambient = 0.34f, .diffuse = 0.72f, .shine = 0.55f, .sharpness = 5 };

static material_t material;
static float camera_sin = 0.0f;
static float camera_cos = 1.0f;
static float center_x = 320.0f, center_y = 240.0f;
static float screen_width = 640.0f, screen_height = 480.0f;
static bool mirrored = false;
static float mirror_y;
static color_t floor_far, floor_near;
static float floor_top;             // On the screen


static float dot (vec3_t a, vec3_t b) {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

/** Never 0, so that one can divide by it. */
static float length_of (vec3_t v) {
    return sqrtf(fmaxf(NEAREST * NEAREST, dot(v, v)));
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

static void place_vertex (vertex_t *v, vec3_t world) {
    v->reflected = 1.0f;
    if (mirrored) {
        v->reflected = fminf(1.0f, fmaxf(0.0f, 1.0f - ((world.y - mirror_y) / MIRROR_DEPTH)));     // A corner can be below the floor
        world.y = (2.0f * mirror_y) - world.y;
    }
    vec3_t p = to_camera(world);
    v->inv_w = 1.0f / fmaxf(NEAREST, CAMERA_DISTANCE - p.z);
    v->x = center_x + (p.x * FOCAL_LENGTH * v->inv_w);
    v->y = center_y - (p.y * FOCAL_LENGTH * v->inv_w);
    v->outside = (v->x < 0.0f ? OUT_LEFT : v->x > screen_width ? OUT_RIGHT : 0) |
        (v->reflected == 0.0f || v->y > screen_height ? OUT_BELOW : v->y < 0.0f ? OUT_ABOVE : 0);
}

/** Twice the pixels of a triangle, negative when it is seen from behind. */
static float get_area (const vertex_t *a, const vertex_t *b, const vertex_t *c) {
    float area = ((b->x - a->x) * (c->y - a->y)) - ((c->x - a->x) * (b->y - a->y));
    return mirrored ? area : -area;
}

static bool is_visible (const vertex_t *a, const vertex_t *b, const vertex_t *c) {
    return get_area(a, b, c) > AREA_MIN;
}

float scene3d_get_light (vec3_t normal, const material_t *of) {
    return of->ambient + (of->diffuse * fmaxf(0.0f, dot(normal, light)));
}

/** Light from one lamp at the top left, with a highlight that moves over the surface. */
static void get_light (vec3_t world, vec3_t normal, float *diffuse, float *shine) {
    *diffuse = scene3d_get_light(normal, &material);
    vec3_t eye = { -world.x, (CAMERA_DISTANCE * camera_sin) - world.y, (CAMERA_DISTANCE * camera_cos) - world.z };
    float scale = 1.0f / length_of(eye);
    vec3_t half = { (eye.x * scale) + light.x, (eye.y * scale) + light.y, (eye.z * scale) + light.z };
    float h = fmaxf(0.0f, dot(normal, half)) / length_of(half);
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

float scene3d_get_scale (float pixels) {
    return pixels * CAMERA_DISTANCE / FOCAL_LENGTH;
}

void scene3d_set_camera (float down, float screen_x, float screen_y) {
    camera_sin = sinf(down);
    camera_cos = cosf(down);
    center_x = screen_x;
    center_y = screen_y;
    screen_width = display_get_width();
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
    return dot(n, eye) / length_of(eye);
}

bool scene3d_is_mirrored (void) {
    return mirrored;
}

void scene3d_mirror_begin (float floor_y, int horizon, color_t far, color_t near) {
    mirrored = true;
    mirror_y = floor_y;
    floor_top = horizon;
    floor_far = far;
    floor_near = near;
}

void scene3d_mirror_end (void) {
    mirrored = false;
}

/** One of the two nearest shades of the screen. The value has 16 more bits. `up` is in parts of 1024 of one of the 32 steps. */
static inline int shade_near (int value, int up) {
    int level = (((value >> 6) * 31 / 255) + up) >> 10;
    return MIN(level, 31) << 3;
}

typedef struct {
    color_t top;
    int y0, step_r, step_g, step_b;
} gradient_t;

static gradient_t get_gradient (int y0, int y1, color_t top, color_t bottom) {
    #define STEP(c) (((bottom.c - top.c) * 65536) / (y1 - y0))
    return (gradient_t) { top, y0, STEP(r), STEP(g), STEP(b) };
    #undef STEP
}

/** The two colors that alternate in this line and the next one. That is enough to hide the steps. */
static inline void get_shades (const gradient_t *it, int y, color_t shades[2]) {
    static const int up[2][2] = { { 128, 640 }, { 896, 384 } };
    int below = y - it->y0;
    int r = (it->top.r << 16) + (it->step_r * below), g = (it->top.g << 16) + (it->step_g * below), b = (it->top.b << 16) + (it->step_b * below);
    const int *u = up[(y >> 1) & 1];
    for (int i = 0; i < 2; i++) {
        shades[i] = RGBA32(shade_near(r, u[i]), shade_near(g, u[i]), shade_near(b, u[i]), 255);
    }
}

void scene3d_gradient_part (int y0, int y1, color_t top, color_t bottom, const area_t *part) {
    // Solid fills are 5 times as fast as shaded triangles
    if (y0 >= y1) {
        return;
    }
    gradient_t gradient = get_gradient(y0, y1, top, bottom);
    rdpq_set_mode_fill(top);
    for (int y = MAX(y0, part->y0 - ((part->y0 - y0) & 1)); y < MIN(y1, part->y1); y += 2) {
        color_t shades[2];
        get_shades(&gradient, y, shades);
        rdpq_set_fill_color_stripes(shades[0], shades[1]);
        rdpq_fill_rectangle(part->x0, MAX(y, part->y0), part->x1, MIN(y + 2, MIN(y1, part->y1)));
    }
}

void scene3d_gradient (int y0, int y1, color_t top, color_t bottom) {
    scene3d_gradient_part(y0, y1, top, bottom, &(area_t) { 0, y0, display_get_width(), y1 });
}

void scene3d_gradient_to_image (surface_t *image, int y0, int y1, color_t top, color_t bottom) {
    if (y0 >= y1) {
        return;
    }
    gradient_t gradient = get_gradient(y0, y1, top, bottom);
    for (int y = y0; y < y1; y++) {
        uint16_t *line = (uint16_t *)((uint8_t *)image->buffer + (y * image->stride));
        color_t shades[2];
        get_shades(&gradient, y - ((y - y0) & 1), shades);
        for (int x = 0; x < image->width; x++) {
            line[x] = color_to_packed16(shades[x & 1]);
        }
    }
}

bool scene3d_get_covered (const pose_t *pose, float x, float bottom, float top, float z, area_t *covered) {
    vertex_t v[4];      // The left side, then the right one
    for (int i = 0; i < 4; i++) {
        place_vertex(&v[i], to_world(pose, (vec3_t) { (i < 2) == (z > 0) ? -x : x, i & 1 ? bottom : top, z }));
    }
    *covered = (area_t) {
        ceilf(fmaxf(0.0f, fmaxf(v[0].x, v[1].x))) + 1, ceilf(fmaxf(0.0f, fmaxf(v[0].y, v[2].y))) + 1,
        floorf(fminf(screen_width, fminf(v[2].x, v[3].x))) - 1, floorf(fminf(screen_height, fminf(v[1].y, v[3].y))) - 1,
    };
    return covered->x0 < covered->x1 && covered->y0 < covered->y1;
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

/** Without it, the reflection fades to black and ends in edges on a floor that isn't black. */
static void add_floor (vertex_t *v) {
    float near = fminf(1.0f, fmaxf(0.0f, (v->y - floor_top) / (screen_height - floor_top)));
    float amount = (1.0f - v->reflected) / 255.0f;
    v->shade[0] = fminf(1.0f, v->shade[0] + ((floor_far.r + ((floor_near.r - floor_far.r) * near)) * amount));
    v->shade[1] = fminf(1.0f, v->shade[1] + ((floor_far.g + ((floor_near.g - floor_far.g) * near)) * amount));
    v->shade[2] = fminf(1.0f, v->shade[2] + ((floor_far.b + ((floor_near.b - floor_far.b) * near)) * amount));
}

static void set_shade (vertex_t *v, color_t color, float diffuse, float shine) {
    v->shade[0] = fminf(1.0f, ((color.r / 255.0f) * diffuse) + shine);
    v->shade[1] = fminf(1.0f, ((color.g / 255.0f) * diffuse) + shine);
    v->shade[2] = fminf(1.0f, ((color.b / 255.0f) * diffuse) + shine);
    v->shade[3] = color.a / 255.0f;
    if (mirrored) {
        add_floor(v);
    }
}

void __rdpq_autosync_use (uint32_t resources);  // From libdragon, not in its headers

/** The three points that the RSP has. Neighbors share two of them, and sending a point takes longer than all the rest of a triangle. */
static const vertex_t *sent[3];

static int32_t to_fixed (float f) {
    return f >= 32768.0f ? INT32_MAX : (int32_t)floorf(f * 65536.0f);
}

static void send_point (const vertex_t *v, int place, bool has_image) {
    uint32_t color = ((uint32_t)(v->shade[0] * 255.0f) << 24) | ((uint32_t)(v->shade[1] * 255.0f) << 16) |
        ((uint32_t)(v->shade[2] * 255.0f) << 8) | (uint32_t)(v->shade[3] * 255.0f);
    uint32_t position = ((uint32_t)(int32_t)floorf(v->x * 4.0f) << 16) | ((uint32_t)(int32_t)floorf(v->y * 4.0f) & 0xFFFF);
    uint32_t texel = has_image ? ((uint32_t)(int32_t)(v->s * 32.0f) << 16) | ((uint32_t)(int32_t)(v->t * 32.0f) & 0xFFFF) : 0;
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, place * 32, position, 0, color, texel,
        has_image ? to_fixed(1.0f / v->inv_w) : 0, has_image ? to_fixed(v->inv_w) : 0);
    sent[place] = v;
}

/** Has to come before the first triangle of a shape, after a change of the mode or the texture, and when points in memory change. */
static void begin_triangles (void) {
    sent[0] = NULL;
}

/** Does the same as rdpq_triangle, which always sends three points. */
static void draw_triangle (const rdpq_trifmt_t *format, const vertex_t *a, const vertex_t *b, const vertex_t *c) {
    const vertex_t *points[3] = { a, b, c };
    bool has_image = format->tex_offset >= 0;
    if (!sent[0]) {
        if (has_image) {
            rdpq_triangle(format, (const float *)a, (const float *)b, (const float *)c);
            memcpy(sent, points, sizeof(sent));
            return;
        }
        __rdpq_autosync_use(AUTOSYNC_PIPE);
        sent[0] = sent[1] = sent[2] = NULL;
    }
    for (int i = 0; i < 3; i++) {
        if (points[i] == sent[0] || points[i] == sent[1] || points[i] == sent[2]) {
            continue;
        }
        int place = 0;
        while (sent[place] && (sent[place] == a || sent[place] == b || sent[place] == c)) {
            place++;
        }
        send_point(points[i], place, has_image);
    }
    // While a block is recorded, libdragon fills the place of a command with 24 or 40 words, slower than all the rest here.
    // It doesn't when the size is unknown, but then the RDP changes to another buffer. Between textures that would be too often.
    if (has_image) {
        rdpq_write(20, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, 0xC000 | (RDPQ_CMD_TRI_SHADE_TEX << 8) | TILE0);
    } else {
        rdpq_write(-1, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, 0xC000 | (RDPQ_CMD_TRI_SHADE << 8));
    }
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
    if (!is_visible(&a->v, &b->v, &c->v) || (a->v.outside & b->v.outside & c->v.outside)) {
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
    draw_triangle(&format_plain, &a->v, &b->v, &c->v);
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
            place_vertex(&now[i].v, now[i].world);
        }
        begin_triangles();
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
        place_vertex(&v, world);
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
    uint8_t outside = 0xFF;
    bool small = false;
    assert(count <= POINTS_MAX);
    for (int i = 0; i < count; i++) {
        world[i] = to_world(pose, points[i]);
        place_vertex(&v[i], world[i]);
        outside &= v[i].outside;
        if (i == 2) {
            float area = get_area(&v[0], &v[1], &v[2]);
            if (area <= AREA_MIN) {
                return;
            }
            // The light is about the same everywhere on a small one.
            small = area < SMALL_AREA;
        }
    }
    if (outside) {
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
    begin_triangles();
    for (int i = 1; i < count - 1; i++) {
        if (is_visible(&v[0], &v[i], &v[i + 1])) {
            draw_triangle(&format_plain, &v[0], &v[i], &v[i + 1]);
        }
    }
}

void scene3d_line (const pose_t *pose, vec3_t a, vec3_t b, float width, vec3_t normal, color_t color) {
    vec3_t d = { b.x - a.x, b.y - a.y, b.z - a.z };
    vec3_t side = { (normal.y * d.z) - (normal.z * d.y), (normal.z * d.x) - (normal.x * d.z), (normal.x * d.y) - (normal.y * d.x) };
    float length = sqrtf(dot(side, side));
    if (length <= 0.0f) {
        return;
    }
    float scale = width / (2.0f * length);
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

static void set_image_light (float light_here) {
    uint8_t level = fminf(255.0f, light_here * 255.0f);
    rdpq_set_prim_color(RGBA32(level, level, level, 255));
}

void scene3d_image (const pose_t *pose, const vec3_t corners[3], vec3_t normal, const surface_t *image, int s0, int t0, int s1, int t1) {
    if (s0 >= s1 || t0 >= t1) {
        return;
    }
    vec3_t o = to_world(pose, corners[0]);
    vec3_t right = to_world(pose, corners[1]);
    vec3_t down = to_world(pose, corners[2]);
    vertex_t test[3];
    place_vertex(&test[0], o);
    place_vertex(&test[1], down);
    place_vertex(&test[2], right);
    if (!is_visible(&test[0], &test[1], &test[2])) {
        return;
    }

    normal = rotate(pose, normal);
    int columns = (s1 - s0 + TILE_WIDTH - 1) / TILE_WIDTH;
    int rows = (t1 - t0 + TILE_HEIGHT - 1) / TILE_HEIGHT;
    vertex_t line[2][columns + 1];
    float lights[columns + 1];
    bool plain = strips_can_draw(image);
    if (plain) {
        strips_begin(image, TILE_WIDTH + 1);
    }
    for (int row = 0; row <= rows; row++) {
        vertex_t *now = line[row & 1], *above = line[(row & 1) ^ 1];
        int t = row == rows ? t1 : t0 + (row * TILE_HEIGHT);
        float v = (float)(t - t0) / (t1 - t0);
        for (int column = 0; column <= columns; column++) {
            int s = column == columns ? s1 : s0 + (column * TILE_WIDTH);
            float u = (float)(s - s0) / (s1 - s0);
            vec3_t world = {
                o.x + ((right.x - o.x) * u) + ((down.x - o.x) * v),
                o.y + ((right.y - o.y) * u) + ((down.y - o.y) * v),
                o.z + ((right.z - o.z) * u) + ((down.z - o.z) * v),
            };
            place_vertex(&now[column], world);
            now[column].s = s;
            now[column].t = t;
            float shine;
            get_light(world, normal, &lights[column], &shine);
            for (int i = 0; i < 3; i++) {
                now[column].shade[i] = fminf(SHINE_MAX, shine);
            }
            now[column].shade[3] = 1.0f;
            if (mirrored) {
                add_floor(&now[column]);
            }
        }
        if (row == 0) {
            continue;
        }
        if (!mirrored) {
            set_image_light(lights[columns]);
        }
        for (int column = 0; column < columns; column++) {
            if (above[column].outside & above[column + 1].outside & now[column].outside & now[column + 1].outside) {
                continue;
            }
            if (mirrored) {
                set_image_light((lights[column] + lights[column + 1]) / 2.0f);  // It fades fast
            }
            int left = now[column].s, top = above[0].t;
            int right = MIN((int)now[column + 1].s + 1, image->width), bottom = MIN(t + 1, image->height);
            if (plain) {
                rdpq_load_tile(TILE0, left, top, right, bottom);
            } else {
                rdpq_tex_upload_sub(TILE0, image, NULL, left, top, right, bottom);
            }
            begin_triangles();
            vertex_t *a = &above[column], *b = &above[column + 1], *c = &now[column], *d = &now[column + 1];
            if (is_visible(a, c, b)) {
                draw_triangle(&format_image, a, b, c);
            }
            if (is_visible(b, c, d)) {
                draw_triangle(&format_image, c, b, d);
            }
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
    place_vertex(&v, to_world(pose, point));
    *x = v.x;
    *y = v.y;
}
