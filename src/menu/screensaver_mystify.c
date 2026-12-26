/**
 * @file screensaver_mystify.c
 * @brief Two polygons that bounce around with a trail of copies, like the Mystify screensaver of Windows
 * @ingroup menu
 */

#include <math.h>

#include <libdragon.h>

#include "screensaver_mystify.h"
#include "screensaver_random.h"

#define POLYGONS        (2)
#define CORNERS         (4)
#define COPIES_MIN      (6)
#define COPIES_MAX      (10)
#define PROFILE_SIZE    (8)

typedef struct {
    float phase[CORNERS][2];    // 0 to 1 is the way there, 1 to 2 the way back
    float speed[CORNERS][2];    // Screens per second
    float hue;
    float hue_speed;
    float saturation;
    int copies;
    float delay;                // Seconds between two copies
} polygon_t;

/** The brightness across a line, for soft edges. */
static const uint8_t profile[PROFILE_SIZE] __attribute__((aligned(8))) = { 0, 90, 210, 255, 255, 210, 90, 0 };

static polygon_t polygons[POLYGONS];

static color_t hue_color(float hue, float saturation, float brightness) {
    float rgb[3];
    for (int i = 0; i < 3; i++) {
        float distance = hue + (i / 3.0f);
        distance = fabsf(((distance - floorf(distance)) * 6.0f) - 3.0f);
        rgb[i] = 255.0f * brightness * (1.0f - (saturation * (1.0f - fminf(1.0f, fmaxf(0.0f, distance - 1.0f)))));
    }
    return RGBA32((int)rgb[0], (int)rgb[1], (int)rgb[2], 0xFF);
}

static float corner_position(const polygon_t *polygon, int corner, int axis, float seconds_ago) {
    float way = polygon->phase[corner][axis] - (polygon->speed[corner][axis] * seconds_ago);
    if (way < 0.0f) {
        way += 2.0f;
    }
    return (way > 1.0f ? 2.0f - way : way) * (axis ? display_get_height() : display_get_width());
}

static void draw_line(float x0, float y0, float x1, float y1, float width) {
    float dx = x1 - x0, dy = y1 - y0;
    float length = sqrtf((dx * dx) + (dy * dy));
    if (length < 0.01f) {
        return;
    }
    dx *= width / (2.0f * length);
    dy *= width / (2.0f * length);
    // A little longer, to fill the corners
    x0 -= dx * 0.5f; y0 -= dy * 0.5f;
    x1 += dx * 0.5f; y1 += dy * 0.5f;
    const float s = PROFILE_SIZE;
    float corners[4][5] = {
        { x0 - dy, y0 + dx, 0, 0, 1 },
        { x0 + dy, y0 - dx, s, 0, 1 },
        { x1 - dy, y1 + dx, 0, 0, 1 },
        { x1 + dy, y1 - dx, s, 0, 1 },
    };
    rdpq_triangle(&TRIFMT_TEX, corners[0], corners[1], corners[2]);
    rdpq_triangle(&TRIFMT_TEX, corners[2], corners[1], corners[3]);
}

void screensaver_mystify_start(void) {
    float hue = random_float(0.0f, 1.0f);
    for (int i = 0; i < POLYGONS; i++) {
        polygon_t *polygon = &polygons[i];
        for (int corner = 0; corner < CORNERS; corner++) {
            for (int axis = 0; axis < 2; axis++) {
                polygon->phase[corner][axis] = random_float(0.0f, 2.0f);
                polygon->speed[corner][axis] = random_float(0.18f, 0.45f);
            }
        }
        polygon->hue = hue + (0.45f * i);
        polygon->hue_speed = random_float(0.02f, 0.05f);
        polygon->saturation = random_float(0.7f, 1.0f);
        polygon->copies = COPIES_MIN + random_int(COPIES_MAX - COPIES_MIN + 1);
        polygon->delay = random_float(0.05f, 0.09f);
    }
}

void screensaver_mystify_draw(surface_t *display, float dt) {
    rdpq_attach_clear(display, NULL);
    surface_t texture = surface_make_linear((void *)profile, FMT_I8, PROFILE_SIZE, 1);
    rdpq_set_mode_standard();
    // Dark edges in place of transparent ones: blending takes twice as long, and one line passes over the other.
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (0, 0, 0, TEX0)));
    rdpq_mode_alphacompare(24);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_tex_upload(TILE0, &texture, NULL);

    for (int i = 0; i < POLYGONS; i++) {
        polygon_t *polygon = &polygons[i];
        polygon->hue = fmodf(polygon->hue + (polygon->hue_speed * dt), 1.0f);
        for (int corner = 0; corner < CORNERS; corner++) {
            for (int axis = 0; axis < 2; axis++) {
                polygon->phase[corner][axis] = fmodf(polygon->phase[corner][axis] + (polygon->speed[corner][axis] * dt), 2.0f);
            }
        }
        for (int copy = polygon->copies - 1; copy >= 0; copy--) {
            float age = (float)copy / polygon->copies;
            // The copies keep the color they had, only a bit further apart to see it.
            rdpq_set_prim_color(hue_color(polygon->hue - (0.2f * age), polygon->saturation, 1.0f - (0.5f * age)));
            float points[CORNERS][2];
            for (int corner = 0; corner < CORNERS; corner++) {
                points[corner][0] = corner_position(polygon, corner, 0, copy * polygon->delay);
                points[corner][1] = corner_position(polygon, corner, 1, copy * polygon->delay);
            }
            for (int corner = 0; corner < CORNERS; corner++) {
                const float *from = points[corner], *to = points[(corner + 1) % CORNERS];
                draw_line(from[0], from[1], to[0], to[1], copy == 0 ? 5.0f : 4.0f);
            }
        }
    }
    rdpq_detach_show();
}
