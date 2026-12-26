/**
 * @file screensaver_gradient.c
 * @brief Colors that flow into each other
 * @ingroup menu
 *
 * A few lights wander over the screen, and each point gets the colors of the lights near it. The CPU does this for a
 * tiny picture. The RDP stretches it over the screen in one opaque layer: it blends with 8 bits per color, and
 * dithering hides that a framebuffer only has 5.
 */

#include <malloc.h>
#include <math.h>
#include <stdlib.h>

#include <libdragon.h>

#include "screensaver_gradient.h"
#include "screensaver_random.h"

#define LIGHTS          (5)
#define CELL_SIZE       (32)        /**< Pixels of the screen between two pixels of the tiny picture */
#define COLUMNS         (22)        /**< One more than needed, the RDP wants whole groups of 8 bytes */
#define ROWS            (16)
#define PICTURES        (3)
#define PICTURE_SIZE    (ROWS * COLUMNS * sizeof(uint32_t))
#define THEME_SECONDS   (24.0f)     /**< All of it is spent on changing to the next theme */

typedef struct {
    float r, g, b;
} rgb_t;

static const rgb_t themes[][LIGHTS] = {
    // Northern lights
    { {0.02f, 0.03f, 0.12f}, {0.05f, 0.75f, 0.50f}, {0.05f, 0.25f, 0.55f}, {0.40f, 0.10f, 0.60f}, {0.01f, 0.10f, 0.15f} },
    // Sunset
    { {0.95f, 0.45f, 0.15f}, {0.75f, 0.10f, 0.35f}, {0.25f, 0.05f, 0.35f}, {1.00f, 0.70f, 0.35f}, {0.08f, 0.03f, 0.20f} },
    // Sea
    { {0.00f, 0.08f, 0.25f}, {0.05f, 0.55f, 0.75f}, {0.10f, 0.80f, 0.75f}, {0.02f, 0.20f, 0.50f}, {0.01f, 0.05f, 0.12f} },
    // Embers
    { {0.10f, 0.01f, 0.02f}, {0.85f, 0.20f, 0.05f}, {0.45f, 0.04f, 0.08f}, {0.95f, 0.55f, 0.10f}, {0.15f, 0.02f, 0.12f} },
    // Orchid
    { {0.12f, 0.05f, 0.30f}, {0.85f, 0.30f, 0.65f}, {0.30f, 0.25f, 0.85f}, {0.95f, 0.60f, 0.70f}, {0.05f, 0.03f, 0.15f} },
    // The colors of the N64 logo
    { {0.05f, 0.15f, 0.70f}, {0.05f, 0.55f, 0.20f}, {0.85f, 0.10f, 0.12f}, {0.95f, 0.70f, 0.05f}, {0.03f, 0.05f, 0.25f} },
};

#define THEMES  ((int)(sizeof(themes) / sizeof(themes[0])))

static struct {
    float phase[2];     // In turns
    float speed[2];     // Turns per second
} lights[LIGHTS];
static int theme, next_theme;
static float theme_time;
static uint32_t *pictures;
static int next_picture = 0;

static void choose_next_theme(void) {
    theme = next_theme;
    next_theme = (theme + 1 + random_int(THEMES - 1)) % THEMES;
    theme_time = 0.0f;
}

static void draw_picture(uint32_t *picture) {
    float blend = theme_time / THEME_SECONDS;
    blend = blend * blend * (3.0f - (2.0f * blend));

    rgb_t colors[LIGHTS];
    float positions[LIGHTS][2];
    for (int i = 0; i < LIGHTS; i++) {
        const rgb_t *from = &themes[theme][i], *to = &themes[next_theme][i];
        colors[i].r = from->r + ((to->r - from->r) * blend);
        colors[i].g = from->g + ((to->g - from->g) * blend);
        colors[i].b = from->b + ((to->b - from->b) * blend);
        positions[i][0] = (4.0f / 3.0f) * (0.5f + (0.6f * fm_sinf(lights[i].phase[0] * 2.0f * (float)M_PI)));
        positions[i][1] = 0.5f + (0.6f * fm_sinf(lights[i].phase[1] * 2.0f * (float)M_PI));
    }

    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            float x = column * (CELL_SIZE / 480.0f), y = row * (CELL_SIZE / 480.0f);
            rgb_t sum = {0};
            float weights = 0.0f;
            for (int i = 0; i < LIGHTS; i++) {
                float dx = x - positions[i][0], dy = y - positions[i][1];
                float weight = 1.0f / (0.05f + (dx * dx) + (dy * dy));
                weight *= weight;
                weights += weight;
                sum.r += colors[i].r * weight;
                sum.g += colors[i].g * weight;
                sum.b += colors[i].b * weight;
            }
            float scale = 255.0f / weights;
            *picture++ = ((int)(sum.r * scale) << 24) | ((int)(sum.g * scale) << 16) | ((int)(sum.b * scale) << 8) | 0xFF;
        }
    }
}

bool screensaver_gradient_start(void) {
    pictures = memalign(16, PICTURES * PICTURE_SIZE);
    if (!pictures) {
        return false;
    }
    for (int i = 0; i < LIGHTS; i++) {
        for (int axis = 0; axis < 2; axis++) {
            lights[i].phase[axis] = random_float(0.0f, 1.0f);
            lights[i].speed[axis] = random_float(0.02f, 0.06f);
        }
    }
    next_theme = random_int(THEMES);
    choose_next_theme();
    return true;
}

void screensaver_gradient_stop(void) {
    rspq_wait();
    free(pictures);
    pictures = NULL;
}

void screensaver_gradient_draw(surface_t *display, float dt) {
    theme_time += dt;
    if (theme_time >= THEME_SECONDS) {
        choose_next_theme();
    }
    for (int i = 0; i < LIGHTS; i++) {
        for (int axis = 0; axis < 2; axis++) {
            lights[i].phase[axis] = fmodf(lights[i].phase[axis] + (lights[i].speed[axis] * dt), 1.0f);
        }
    }

    rdpq_attach(display, NULL);
    // The pictures of the last frames may still be waiting for the RDP.
    uint32_t *picture = pictures + (next_picture * ROWS * COLUMNS);
    next_picture = (next_picture + 1) % PICTURES;
    draw_picture(picture);
    data_cache_hit_writeback(picture, PICTURE_SIZE);
    surface_t surface = surface_make_linear(picture, FMT_RGBA32, COLUMNS, ROWS);

    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_BAYER_BAYER);
    rdpq_tex_upload(TILE0, &surface, NULL);
    rdpq_texture_rectangle_scaled(TILE0, 0, 0, display_get_width(), display_get_height(), 0, 0,
        (float)display_get_width() / CELL_SIZE, (float)display_get_height() / CELL_SIZE);
    rdpq_detach_show();
}
