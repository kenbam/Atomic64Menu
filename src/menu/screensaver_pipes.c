/**
 * @file screensaver_pipes.c
 * @brief Pipes that grow through a room, like the 3D Pipes screensaver of Windows
 * @ingroup menu
 *
 * As in the original, the camera stands still and nothing is ever drawn again. A frame only adds what grew since the
 * last one. There are several framebuffers, so everything new goes in a list, and each framebuffer gets
 * the part of the list that it does not have yet.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "canvas.h"
#include "screensaver_pipes.h"
#include "screensaver_random.h"

#define ROOM_WIDTH          (14)
#define ROOM_HEIGHT         (10)
#define ROOM_DEPTH          (11)
#define ROOM_CELLS          (ROOM_WIDTH * ROOM_HEIGHT * ROOM_DEPTH)

#define CAMERA_DISTANCE     (11.5f)     /**< From the middle of the room, in cells */
#define CAMERA_ZOOM         (500.0f)
#define NEAR_PLANE          (2.0f)      /**< Nothing gets this close */
#define DEPTH_STEP          (1.0f / 512.0f)

#define PIPES_MAX           (4)         /**< Growing at the same time */
#define SIDES               (16)        /**< Half of it for small ones. A multiple of 4, so that the parts of a pipe fit together */
#define SMALL_RADIUS        (8.0f)      /**< In pixels */
#define BALL_RINGS          (6)
#define ELBOW_RADIUS        (0.4f)
#define ELBOW_STEP          (0.1f)
#define STRAIGHT_STEP       (0.5f)
#define BALL_GROWTH         (1.6f)      /**< Cells per second */
#define TEAPOT_CHANCE       (400)       /**< One in so many balls is a teapot, as in the original */
#define TEAPOT_SIZE         (2.8f)      /**< Times the radius of a pipe */

#define GLOSS_SIZE          (32)
#define TILE_SIZE           (32)        /**< Of the squares that clear the screen */
#define TILES_MAX           (300)
#define CLEAR_SECONDS       (1.4f)
#define HOLD_SECONDS        (3.0f)

#define NEWS_MAX            (512)
#define BUFFERS_MAX         (3)

typedef struct {
    float x, y, z;
} vec3_t;

/** As TRIFMT_ZBUF_TEX wants it. */
typedef struct {
    float x, y, z, s, t, inv_w;
    float back;             // Positive where the surface faces away from the camera
} vertex_t;

typedef struct {
    color_t color;
    color_t shine;
} material_t;

typedef enum {
    NEWS_TILE,      // Black square
    NEWS_PIPE,
    NEWS_BALL,
    NEWS_TEAPOT,
} news_kind_t;

/** Something to draw once in every framebuffer. */
typedef struct {
    uint8_t kind;
    uint8_t material;
    uint8_t in, out;        // Directions of the pipe in this cell
    uint32_t part;          // The same for the steps of one ball, or of one half of a cell
    bool elbow;
    vec3_t cell;
    float from, to;         // Part of the way through the cell, on one side of the middle
    float from_time, to_time;
    float radius;           // Of the ball or teapot
    int tile;
} news_t;

typedef struct {
    bool active;
    uint8_t cell[3];
    uint8_t in, out;
    uint8_t material;
    uint8_t straightness;   // Chance to go on straight
    bool elbow;             // The turn in this cell, if there is one, is an elbow and not a ball
    bool last;              // Ends in the middle of this cell
    uint32_t part;
    float way;              // 0 to 1 through the cell
    float time;             // When the pipe was there
    float ball;             // Radius of the ball that grows
    float ball_limit;       // 0 without one
    vec3_t ball_cell;
    uint32_t ball_part;
} pipe_t;

typedef enum {
    PHASE_CLEAR,
    PHASE_GROW,
    PHASE_HOLD,
} phase_t;

static const material_t materials[] = {
    { RGBA32(0xF0, 0x18, 0x18, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0x18, 0xB8, 0x28, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0x20, 0x48, 0xF8, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0xFF, 0xD0, 0x10, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0x10, 0xC8, 0xC8, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0xC8, 0x20, 0xC8, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0xFF, 0x78, 0x10, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    { RGBA32(0xE0, 0xE0, 0xE0, 0xFF), RGBA32(0xFF, 0xFF, 0xFF, 0xFF) },
    // Metals
    { RGBA32(0xD0, 0x98, 0x28, 0xFF), RGBA32(0xFF, 0xF4, 0xB0, 0xFF) },
    { RGBA32(0xB8, 0x60, 0x38, 0xFF), RGBA32(0xFF, 0xD0, 0xB0, 0xFF) },
    { RGBA32(0x88, 0x90, 0xA0, 0xFF), RGBA32(0xF0, 0xF8, 0xFF, 0xFF) },
    { RGBA32(0x50, 0x68, 0x88, 0xFF), RGBA32(0xD0, 0xE8, 0xFF, 0xFF) },
};

#define PLASTICS    (8)
#define METALS      (4)

static surface_t depth_buffer;
static bool depth_is_borrowed = false;     // From the background of the menu
static uint16_t *gloss;                 // What a sphere looks like: light in the intensity, shine in the alpha

static struct {
    phase_t phase;
    float time;                         // Left in this phase
    float age;                          // Seconds that the pipes have grown
    int tiles_cleared;
    bool elbows, balls;                 // Joints to use
    int first_material, material_count;
    int pipe_count;
    int cells_left;                     // Until no pipe goes on
    float speed;                        // Cells per second
    float radius;
    vec3_t axis[3];                     // The axes of the room as the camera sees them
    vec3_t origin;                      // Of cell 0
    uint8_t taken[ROOM_WIDTH][ROOM_HEIGHT][ROOM_DEPTH];
    uint16_t tiles[TILES_MAX];
    pipe_t pipes[PIPES_MAX];
} scene;

static const uint8_t room_size[3] = { ROOM_WIDTH, ROOM_HEIGHT, ROOM_DEPTH };
static fm_vec2_t circle[SIDES + 1];

static news_t *news;
static uint32_t news_count;             // Ever added, the list only keeps the last ones
static uint32_t part_count;
static struct {
    void *buffer;
    uint32_t drawn;
    float age;                          // Of the scene when it was last drawn
} buffers[BUFFERS_MAX];
static int buffer_count;

static vec3_t add(vec3_t a, vec3_t b, float scale) {
    return (vec3_t){ a.x + (b.x * scale), a.y + (b.y * scale), a.z + (b.z * scale) };
}

static vec3_t scale(vec3_t a, float scale) {
    return add((vec3_t){0}, a, scale);
}

static float dot(vec3_t a, vec3_t b) {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

/** Direction 0 and 1 are the first axis forwards and backwards, and so on. */
static vec3_t direction(int dir) {
    return scale(scene.axis[dir >> 1], (dir & 1) ? -1.0f : 1.0f);
}

/* Drawing */

static bool make_gloss(void) {
    gloss = malloc_uncached(GLOSS_SIZE * GLOSS_SIZE * sizeof(uint16_t));
    if (!gloss) {
        return false;
    }
    const vec3_t light = { -0.48f, -0.62f, -0.62f };
    const vec3_t half = { -0.267f, -0.345f, -0.9f };    // Between the light and the camera
    const vec3_t back_light = { 0.85f, 0.45f, 0.28f };
    for (int y = 0; y < GLOSS_SIZE; y++) {
        for (int x = 0; x < GLOSS_SIZE; x++) {
            vec3_t normal = { ((x + 0.5f) * 2.5f / GLOSS_SIZE) - 1.25f, ((y + 0.5f) * 2.5f / GLOSS_SIZE) - 1.25f, 0.0f };
            float flat = (normal.x * normal.x) + (normal.y * normal.y);
            if (flat < 1.0f) {
                normal.z = -sqrtf(1.0f - flat);
            } else {
                normal = scale(normal, 1.0f / sqrtf(flat));
            }
            float diffuse = fmaxf(0.0f, dot(normal, light));
            float back = fmaxf(0.0f, dot(normal, back_light));
            float shine = powf(fmaxf(0.0f, dot(normal, half)), 48.0f);
            int intensity = 255.0f * fminf(1.0f, 0.14f + (0.86f * diffuse) + (0.35f * back));
            gloss[(y * GLOSS_SIZE) + x] = (intensity << 8) | (int)(230.0f * shine);
        }
    }
    return true;
}

static vertex_t make_vertex(vec3_t center, vec3_t normal, float radius, float nearer) {
    vec3_t p = add(center, normal, radius);
    float inv_w = 1.0f / p.z;
    float x = p.x * inv_w, y = p.y * inv_w;
    return (vertex_t){
        .x = 320.0f + (x * CAMERA_ZOOM),
        .y = 240.0f + (y * CAMERA_ZOOM),
        .z = 1.0f - (NEAR_PLANE * inv_w * nearer),
        // The view angle moves the reflection a little along a straight pipe.
        .s = (GLOSS_SIZE / 2) * (1.0f + ((normal.x + (0.4f * x)) * 0.8f)),
        .t = (GLOSS_SIZE / 2) * (1.0f + ((normal.y + (0.4f * y)) * 0.8f)),
        .inv_w = inv_w,
        .back = dot(normal, p),
    };
}

/** Steps between the sides to draw: 1, or 2 far away. */
static int get_side_step(const news_t *item) {
    return scene.radius * CAMERA_ZOOM < SMALL_RADIUS * item->cell.z ? 2 : 1;
}

static void draw_strip(const vertex_t *a, const vertex_t *b, float radius, int step) {
    // A flat side is a bit further inside than its corners.
    float limit = 4.0f * radius * (step == 1 ? 0.038f : 0.146f);
    for (int i = 0; i < SIDES; i += step) {
        int next = i + step;
        if (a[i].back + a[next].back + b[i].back + b[next].back < limit) {
            rdpq_triangle(&TRIFMT_ZBUF_TEX, &a[i].x, &b[i].x, &a[next].x);
            rdpq_triangle(&TRIFMT_ZBUF_TEX, &a[next].x, &b[i].x, &b[next].x);
        }
    }
}

/** Vertices around the pipe at a part of the way through the cell. Returns the middle, and the direction in `ahead`. */
static vec3_t make_ring(const news_t *item, float way, vertex_t *ring, float nearer, vec3_t *ahead) {
    vec3_t in = direction(item->in), out = direction(item->out);
    vec3_t center, u, v;
    bool before = item->from < 0.5f;
    if (item->elbow) {
        float angle = (way - 0.5f + ELBOW_RADIUS) * ((float)M_PI / (4.0f * ELBOW_RADIUS));
        angle = fmaxf(0.0f, fminf((float)M_PI_2, angle));
        float c = fm_cosf(angle), s = fm_sinf(angle);
        u = add(scale(out, -c), in, s);
        v = scene.axis[3 - (item->in >> 1) - (item->out >> 1)];
        *ahead = add(scale(in, c), out, s);
        center = add(add(add(item->cell, in, -ELBOW_RADIUS), out, ELBOW_RADIUS), u, ELBOW_RADIUS);
        center = add(center, *ahead, fmaxf(0.0f, fabsf(way - 0.5f) - ELBOW_RADIUS) * (before ? -1.0f : 1.0f));
    } else {
        int axis = (before ? item->in : item->out) >> 1;
        *ahead = before ? in : out;
        center = add(item->cell, *ahead, way - 0.5f);
        u = scene.axis[(axis + 1) % 3];
        v = scene.axis[(axis + 2) % 3];
    }
    for (int i = 0; i <= SIDES; i += get_side_step(item)) {
        ring[i] = make_vertex(center, add(scale(u, circle[i].x), v, circle[i].y), scene.radius, nearer);
    }
    return center;
}

/**
 * All framebuffers share one depth buffer, so whatever is drawn again has to be a little nearer than the last time.
 * This gives 0 for what is new since `age` and 1 for the newest. It is always smaller when the next framebuffer
 * draws the same part of a pipe.
 */
static float newness(const news_t *item, float way, float age) {
    float time = item->from_time;
    if (item->to > item->from) {
        time += (item->to_time - item->from_time) * (way - item->from) / (item->to - item->from);
    }
    return scene.age > age ? (time - age) / (scene.age - age) : 0.0f;
}

static float nearer_by(float draws_left) {
    return 1.0f - (draws_left * DEPTH_STEP);
}

static void draw_pipe(const news_t *item, float age) {
    vertex_t rings[2][SIDES + 1];
    vec3_t ahead;
    float draws = display_get_num_buffers();
    int side_step = get_side_step(item);
    vec3_t center = make_ring(item, item->from, rings[0], nearer_by(draws * newness(item, item->from, age)), &ahead);
    int current = 0;
    for (float way = item->from; way < item->to; current = !current) {
        float step = STRAIGHT_STEP, end = item->to;
        if (item->elbow) {
            if (way < 0.5f - ELBOW_RADIUS) {
                end = fminf(end, 0.5f - ELBOW_RADIUS);
            } else if (way < 0.5f + ELBOW_RADIUS) {
                end = fminf(end, 0.5f + ELBOW_RADIUS);
                step = ELBOW_STEP * side_step;
            }
        }
        way = fminf(end, way + step);
        center = make_ring(item, way, rings[!current], nearer_by(draws * newness(item, way, age)), &ahead);
        draw_strip(rings[current], rings[!current], scene.radius, side_step);
    }

    // The open end. It is not in the depth buffer, or it would hide the edge of the part that comes next.
    if (dot(ahead, center) < 0.0f) {
        vertex_t *ring = rings[current];
        vertex_t middle = make_vertex(center, ahead, 0.0f, 1.0f);
        for (int i = 0; i < SIDES; i++) {
            ring[i].s = middle.s;
            ring[i].t = middle.t;
        }
        rdpq_mode_zbuf(true, false);
        for (int i = 2 * side_step; i < SIDES; i += side_step) {
            rdpq_triangle(&TRIFMT_ZBUF_TEX, &ring[0].x, &ring[i - side_step].x, &ring[i].x);
        }
        rdpq_mode_zbuf(true, true);
    }
}

/** Only the half of a ball that faces the camera. */
static void draw_ball(const news_t *item, float nearer) {
    vertex_t rings[2][SIDES + 1];
    int side_step = get_side_step(item);
    int ring_count = BALL_RINGS / side_step;
    vec3_t ahead = scale(item->cell, 1.0f / sqrtf(dot(item->cell, item->cell)));
    vec3_t right = scale((vec3_t){ ahead.z, 0.0f, -ahead.x }, 1.0f / sqrtf((ahead.x * ahead.x) + (ahead.z * ahead.z)));
    vec3_t down = { ahead.y * right.z, (ahead.z * right.x) - (ahead.x * right.z), -ahead.y * right.x };
    for (int r = 0; r <= ring_count; r++) {
        float tilt = r * (1.55f / ring_count);
        float width = fm_sinf(tilt), depth = -fm_cosf(tilt);
        for (int i = 0; i <= SIDES; i += side_step) {
            vec3_t normal = add(add(scale(ahead, depth), right, circle[i].x * width), down, circle[i].y * width);
            rings[r & 1][i] = make_vertex(item->cell, normal, item->radius, nearer);
        }
        if (r > 0) {
            draw_strip(rings[!(r & 1)], rings[r & 1], item->radius, side_step);
        }
    }
}

/** A ring of the teapot, in a plane through the spout and the handle. */
typedef struct {
    float x, y;
    float radius;
    float turn;             // Of the ring, 0 lies flat
    float slope;            // Of the surface, for the light
} teapot_ring_t;

static void draw_teapot_part(const news_t *item, const teapot_ring_t *parts, int count, float nearer) {
    vertex_t rings[2][SIDES + 1];
    vec3_t across = scene.axis[item->in >> 1], up = scale(scene.axis[1], -1.0f), side = scene.axis[2 - (item->in >> 1)];
    for (int r = 0; r < count; r++) {
        const teapot_ring_t *part = &parts[r];
        float c = fm_cosf(part->turn), s = fm_sinf(part->turn);
        vec3_t u = add(scale(across, c), up, s), ahead = add(scale(up, c), across, -s);
        vec3_t center = add(add(item->cell, across, part->x * item->radius), up, part->y * item->radius);
        float flat = fm_cosf(part->slope), steep = fm_sinf(part->slope);
        for (int i = 0; i <= SIDES; i++) {
            vec3_t radial = add(scale(u, circle[i].x), side, circle[i].y);
            vertex_t *vertex = &rings[r & 1][i];
            *vertex = make_vertex(add(center, radial, part->radius * item->radius), add(scale(radial, flat), ahead, steep), 0.0f, nearer);
        }
        if (r > 0) {
            draw_strip(rings[!(r & 1)], rings[r & 1], 0.2f * item->radius, 1);
        }
    }
}

static void draw_teapot(const news_t *item, float nearer) {
    static const teapot_ring_t body[] = {
        { 0, -0.70f, 0.55f, 0, -0.9f }, { 0, -0.40f, 0.92f, 0, -0.4f }, { 0, -0.05f, 1.00f, 0, 0.0f }, { 0, 0.30f, 0.85f, 0, 0.5f },
        { 0, 0.52f, 0.62f, 0, 0.7f }, { 0, 0.62f, 0.50f, 0, 1.0f }, { 0, 0.74f, 0.14f, 0, 1.2f }, { 0, 0.80f, 0.08f, 0, 0.0f },
        { 0, 0.88f, 0.14f, 0, 0.0f }, { 0, 0.96f, 0.01f, 0, 1.4f },
    };
    static const teapot_ring_t spout[] = {
        { 0.80f, -0.30f, 0.30f, -1.2f, 0.4f }, { 1.20f, -0.05f, 0.19f, -0.7f, 0.2f }, { 1.38f, 0.30f, 0.12f, -0.4f, 0.1f },
        { 1.62f, 0.55f, 0.10f, -0.9f, 0.0f },
    };
    static const teapot_ring_t handle[] = {
        { -0.80f, 0.35f, 0.12f, 1.57f, 0 }, { -1.25f, 0.38f, 0.12f, 1.7f, 0 }, { -1.50f, 0.20f, 0.12f, 2.6f, 0 },
        { -1.45f, -0.08f, 0.12f, 3.5f, 0 }, { -0.90f, -0.35f, 0.12f, 4.2f, 0 },
    };
    draw_teapot_part(item, body, sizeof(body) / sizeof(body[0]), nearer);
    draw_teapot_part(item, spout, sizeof(spout) / sizeof(spout[0]), nearer);
    draw_teapot_part(item, handle, sizeof(handle) / sizeof(handle[0]), nearer);
}

static void draw_news(const news_t *item, float age, int draws_left, bool *pipe_mode) {
    if (item->kind == NEWS_TILE) {
        int columns = display_get_width() / TILE_SIZE;
        int x = (item->tile % columns) * TILE_SIZE, y = (item->tile / columns) * TILE_SIZE;
        if (*pipe_mode) {
            rdpq_set_mode_fill(RGBA32(0, 0, 0, 0xFF));
            *pipe_mode = false;
        }
        rdpq_fill_rectangle(x, y, x + TILE_SIZE, y + TILE_SIZE);
        return;
    }
    if (!*pipe_mode) {
        surface_t texture = surface_make_linear(gloss, FMT_IA16, GLOSS_SIZE, GLOSS_SIZE);
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER2(
            (TEX0, 0, PRIM, 0), (0, 0, 0, TEX0),
            (ENV, COMBINED, COMBINED_ALPHA, COMBINED), (0, 0, 0, 1)
        ));
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_persp(true);
        rdpq_mode_zbuf(true, true);
        rdpq_tex_upload(TILE0, &texture, NULL);
        *pipe_mode = true;
    }
    const material_t *material = &materials[item->material];
    rdpq_set_prim_color(material->color);
    rdpq_set_env_color(material->shine);

    if (item->kind == NEWS_PIPE) {
        draw_pipe(item, age);
    } else if (item->kind == NEWS_TEAPOT) {
        draw_teapot(item, nearer_by(draws_left));
    } else {
        draw_ball(item, nearer_by(draws_left));
    }
}

/** Put the steps of one part together. Returns false for all but the last step. */
static bool join_steps(uint32_t first, uint32_t index, news_t *item) {
    *item = news[index % NEWS_MAX];
    if (item->kind == NEWS_TILE) {
        return true;
    }
    for (uint32_t i = index + 1; i < news_count; i++) {
        if (news[i % NEWS_MAX].part == item->part) {
            return false;
        }
    }
    for (uint32_t i = first; i < index; i++) {
        const news_t *step = &news[i % NEWS_MAX];
        if (step->part == item->part) {
            item->from = step->from;
            item->from_time = step->from_time;
            break;
        }
    }
    return true;
}

/* Growing */

static void add_news(news_t item) {
    news[news_count++ % NEWS_MAX] = item;
}

static bool cell_is_free(const int cell[3]) {
    for (int i = 0; i < 3; i++) {
        if (cell[i] < 0 || cell[i] >= room_size[i]) {
            return false;
        }
    }
    return !scene.taken[cell[0]][cell[1]][cell[2]];
}

/** Choose where to go on and keep that cell for the pipe, or return false if it is boxed in. */
static bool choose_direction(pipe_t *pipe, bool first) {
    uint8_t options[6];
    int count = 0;
    bool straight = false;
    for (int dir = 0; dir < 6; dir++) {
        int cell[3] = { pipe->cell[0], pipe->cell[1], pipe->cell[2] };
        cell[dir >> 1] += (dir & 1) ? -1 : 1;
        if (cell_is_free(cell)) {
            options[count++] = dir;
            straight |= dir == pipe->in;
        }
    }
    if (count == 0) {
        return false;
    }
    pipe->out = !first && straight && random_int(100) < pipe->straightness ? pipe->in : options[random_int(count)];
    int next[3] = { pipe->cell[0], pipe->cell[1], pipe->cell[2] };
    next[pipe->out >> 1] += (pipe->out & 1) ? -1 : 1;
    scene.taken[next[0]][next[1]][next[2]] = 1;
    return true;
}

static vec3_t cell_position(const uint8_t cell[3]) {
    vec3_t p = scene.origin;
    for (int i = 0; i < 3; i++) {
        p = add(p, scene.axis[i], cell[i]);
    }
    return p;
}

static void start_ball(pipe_t *pipe) {
    if (random_int(TEAPOT_CHANCE) == 0) {
        add_news((news_t){
            .kind = NEWS_TEAPOT, .material = pipe->material, .part = ++part_count, .cell = cell_position(pipe->cell),
            .in = random_int(2) * 4, .radius = scene.radius * TEAPOT_SIZE,
        });
        return;
    }
    pipe->ball = scene.radius;
    pipe->ball_limit = scene.radius * 1.5f;
    pipe->ball_cell = cell_position(pipe->cell);
    pipe->ball_part = ++part_count;
}

static bool start_pipe(pipe_t *pipe) {
    for (int attempt = 0; attempt < 50; attempt++) {
        int cell[3];
        for (int i = 0; i < 3; i++) {
            cell[i] = random_int(room_size[i]);
            pipe->cell[i] = cell[i];
        }
        if (!cell_is_free(cell) || !choose_direction(pipe, true)) {
            continue;
        }
        pipe->active = true;
        pipe->in = pipe->out;
        pipe->elbow = false;
        pipe->way = 0.5f;
        pipe->time = scene.age;
        pipe->part = ++part_count;
        pipe->straightness = 20 + random_int(65);
        // Not a color that is growing already
        bool used;
        do {
            pipe->material = scene.first_material + random_int(scene.material_count);
            used = false;
            for (int i = 0; i < PIPES_MAX; i++) {
                used |= &scene.pipes[i] != pipe && scene.pipes[i].active && scene.pipes[i].material == pipe->material;
            }
        } while (used);
        scene.taken[cell[0]][cell[1]][cell[2]] = 1;
        start_ball(pipe);
        return true;
    }
    return false;
}

static void enter_next_cell(pipe_t *pipe) {
    pipe->cell[pipe->out >> 1] += (pipe->out & 1) ? -1 : 1;
    pipe->in = pipe->out;
    pipe->way = 0.0f;
    scene.cells_left--;
    pipe->last = scene.cells_left <= 0 || !choose_direction(pipe, false);
    if (pipe->last) {
        pipe->out = pipe->in;
    }
    pipe->elbow = pipe->in != pipe->out && scene.elbows && (!scene.balls || random_int(3) > 0);
}

static void grow_pipe(pipe_t *pipe, float length) {
    while (pipe->active && length > 0.0f) {
        bool before = pipe->way < 0.5f;
        float left = (before ? 0.5f : 1.0f) - pipe->way;
        float to = length < left ? pipe->way + length : before ? 0.5f : 1.0f;
        length -= left;
        float time = scene.age - (fmaxf(0.0f, length) / scene.speed);
        add_news((news_t){
            .kind = NEWS_PIPE, .material = pipe->material, .cell = cell_position(pipe->cell), .part = pipe->part,
            .in = pipe->in, .out = pipe->out, .elbow = pipe->elbow, .from = pipe->way, .to = to,
            .from_time = pipe->time, .to_time = time,
        });
        pipe->way = to;
        pipe->time = time;
        if (to == 0.5f || to == 1.0f) {
            pipe->part = ++part_count;
        }
        if (before && to == 0.5f) {
            pipe->active = !pipe->last;
            if (pipe->last || (pipe->in != pipe->out && !pipe->elbow)) {
                start_ball(pipe);
            }
        } else if (to == 1.0f) {
            enter_next_cell(pipe);
        }
    }
}

static void start_scene(void) {
    // The original turns the room by a random angle for each scene.
    float turn = random_float(-0.75f, 0.75f), tilt = random_float(-0.25f, 0.25f);
    float ct = cosf(turn), st = sinf(turn), cp = cosf(tilt), sp = sinf(tilt);
    scene.axis[0] = (vec3_t){ ct, sp * st, cp * st };
    scene.axis[1] = (vec3_t){ 0.0f, cp, -sp };
    scene.axis[2] = (vec3_t){ -st, sp * ct, cp * ct };
    scene.origin = (vec3_t){ 0.0f, 0.0f, CAMERA_DISTANCE };
    for (int i = 0; i < 3; i++) {
        scene.origin = add(scene.origin, scene.axis[i], (room_size[i] - 1) * -0.5f);
    }

    int joints = random_int(3);
    scene.elbows = joints != 0;
    scene.balls = joints != 1;
    scene.first_material = random_int(4) == 0 ? PLASTICS : 0;
    scene.material_count = scene.first_material ? METALS : PLASTICS;
    scene.pipe_count = 2 + random_int(PIPES_MAX - 1);
    scene.cells_left = (ROOM_CELLS * (25 + random_int(20))) / 100;
    scene.speed = random_float(6.0f, 10.0f);
    scene.radius = random_float(0.15f, 0.22f);
    memset(scene.taken, 0, sizeof(scene.taken));
    memset(scene.pipes, 0, sizeof(scene.pipes));
    scene.age = 0.0f;
    for (int i = 0; i < buffer_count; i++) {
        buffers[i].age = 0.0f;
    }

    rdpq_clear_z(ZBUF_MAX);
    scene.phase = PHASE_GROW;
}

static void start_clearing(void) {
    int count = (display_get_width() / TILE_SIZE) * (display_get_height() / TILE_SIZE);
    for (int i = 0; i < count; i++) {
        int other = random_int(i + 1);
        scene.tiles[i] = scene.tiles[other];
        scene.tiles[other] = i;
    }
    scene.tiles_cleared = 0;
    scene.time = CLEAR_SECONDS;
    scene.phase = PHASE_CLEAR;
}

static void clear_step(float dt) {
    int count = (display_get_width() / TILE_SIZE) * (display_get_height() / TILE_SIZE);
    scene.time -= dt;
    int target = scene.time <= 0.0f ? count : (int)(count * (1.0f - (scene.time / CLEAR_SECONDS)));
    while (scene.tiles_cleared < target) {
        add_news((news_t){ .kind = NEWS_TILE, .tile = scene.tiles[scene.tiles_cleared++] });
    }
    if (scene.tiles_cleared == count) {
        start_scene();
    }
}

static void grow_step(float dt) {
    bool busy = false;
    scene.age += dt;
    for (int i = 0; i < scene.pipe_count; i++) {
        pipe_t *pipe = &scene.pipes[i];
        if (pipe->ball_limit > 0.0f) {
            pipe->ball = fminf(pipe->ball_limit, pipe->ball + (dt * BALL_GROWTH));
            add_news((news_t){ .kind = NEWS_BALL, .material = pipe->material, .part = pipe->ball_part, .cell = pipe->ball_cell, .radius = pipe->ball });
            if (pipe->ball == pipe->ball_limit) {
                pipe->ball_limit = 0.0f;
            }
        } else if (!pipe->active && scene.cells_left > 0) {
            start_pipe(pipe);
        }
        grow_pipe(pipe, dt * scene.speed);
        busy |= pipe->active || pipe->ball_limit > 0.0f;
    }
    if (!busy) {
        scene.phase = PHASE_HOLD;
        scene.time = HOLD_SECONDS;
    }
}

bool screensaver_pipes_start(void) {
    if (!is_memory_expanded()) {
        return false;
    }
    depth_is_borrowed = canvas_has_background();
    depth_buffer = depth_is_borrowed ? canvas_borrow_background()
        : surface_alloc(FMT_RGBA16, display_get_width(), display_get_height());
    news = malloc(NEWS_MAX * sizeof(news_t));
    if (!depth_buffer.buffer || !news || !make_gloss()) {
        screensaver_pipes_stop();
        return false;
    }
    for (int i = 0; i <= SIDES; i++) {
        float angle = (i % SIDES) * (2.0f * (float)M_PI / SIDES);
        circle[i] = (fm_vec2_t){{ cosf(angle), sinf(angle) }};
    }
    news_count = 0;
    buffer_count = 0;
    start_clearing();
    return true;
}

void screensaver_pipes_stop(void) {
    rspq_wait();
    if (depth_is_borrowed) {
        canvas_return_background(depth_buffer);
        depth_is_borrowed = false;
        depth_buffer = (surface_t) { 0 };
    } else {
        surface_free(&depth_buffer);
    }
    free(news);
    news = NULL;
    if (gloss) {
        free_uncached(gloss);
        gloss = NULL;
    }
}

void screensaver_pipes_draw(surface_t *display, float dt) {
    int buffer = 0;
    while (buffer < buffer_count && buffers[buffer].buffer != display->buffer) {
        buffer++;
    }
    if (buffer == buffer_count) {
        buffers[buffer_count++] = (typeof(buffers[0])){ .buffer = display->buffer };
    }

    rdpq_attach(display, &depth_buffer);
    switch (scene.phase) {
        case PHASE_CLEAR:
            clear_step(dt);
            break;
        case PHASE_GROW:
            grow_step(dt);
            break;
        case PHASE_HOLD:
            if ((scene.time -= dt) <= 0.0f) {
                start_clearing();
            }
            break;
    }

    rdpq_set_mode_fill(RGBA32(0, 0, 0, 0xFF));
    bool pipe_mode = false;
    uint32_t first = buffers[buffer].drawn;
    for (uint32_t index = first; index < news_count; index++) {
        news_t item;
        if (join_steps(first, index, &item)) {
            int draws_left = display_get_num_buffers() - buffer_count - 1;
            for (int i = 0; i < buffer_count; i++) {
                draws_left += buffers[i].drawn <= index;
            }
            draw_news(&item, buffers[buffer].age, draws_left, &pipe_mode);
        }
    }
    buffers[buffer].drawn = news_count;
    buffers[buffer].age = scene.age;
    rdpq_detach_show();
}
