/**
 * @file background.c
 * @brief Implementation of the background UI component.
 * @ingroup ui_components
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <inttypes.h>
#include <math.h>
#include <sys/stat.h>

#include "../look.h"
#include "../ui_components.h"
#include "../native_image.h"
#include "../png_decoder.h"
#include "../own_background.h"

/** Fast sine approximation via 256-entry LUT. Input in radians, output in [-1, 1]. */
static const int16_t sin_lut_256[256] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285,
    32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571,
    30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683,
    27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868,
    18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
    12539, 11793, 11039, 10278,  9512,  8739,  7962,  7179,
     6393,  5602,  4808,  4011,  3212,  2410,  1608,   804,
        0,  -804, -1608, -2410, -3212, -4011, -4808, -5602,
    -6393, -7179, -7962, -8739, -9512,-10278,-11039,-11793,
   -12539,-13279,-14010,-14732,-15446,-16151,-16846,-17530,
   -18204,-18868,-19519,-20159,-20787,-21403,-22005,-22594,
   -23170,-23731,-24279,-24811,-25329,-25832,-26319,-26790,
   -27245,-27683,-28105,-28510,-28898,-29268,-29621,-29956,
   -30273,-30571,-30852,-31113,-31356,-31580,-31785,-31971,
   -32137,-32285,-32412,-32521,-32609,-32678,-32728,-32757,
   -32767,-32757,-32728,-32678,-32609,-32521,-32412,-32285,
   -32137,-31971,-31785,-31580,-31356,-31113,-30852,-30571,
   -30273,-29956,-29621,-29268,-28898,-28510,-28105,-27683,
   -27245,-26790,-26319,-25832,-25329,-24811,-24279,-23731,
   -23170,-22594,-22005,-21403,-20787,-20159,-19519,-18868,
   -18204,-17530,-16846,-16151,-15446,-14732,-14010,-13279,
   -12539,-11793,-11039,-10278, -9512, -8739, -7962, -7179,
    -6393, -5602, -4808, -4011, -3212, -2410, -1608,  -804,
};

static inline float fast_sinf(float x) {
    const float scale = 256.0f / (2.0f * 3.14159265f);
    int idx = (int)(x * scale) & 255;
    return (float)sin_lut_256[idx] * (1.0f / 32767.0f);
}
#include "../sound.h"
#include "../ui_clock.h"
#include "constants.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/memory.h"

#define FREE_MEMORY_MIN         (512 * 1024)
#ifndef RELEASE_TICKS                  // Tests make it shorter
#define RELEASE_TICKS           (3 * UI_CLOCK_RATE)     // After a change of the look, for someone who tries several
#endif
#define FILLS_MAX               (128)
#define VISUALIZER_ENERGY_STEP (0.06f)  /**< Per tick of the UI clock */
#define CACHE_METADATA_MAGIC    (0x424B4731) /* BKG1, the dark overlay is not in the pixels yet */
#define DARK_CACHE_MAGIC        (0x424B4732) /* BKG2 */
#define VARIANT_CACHE_MAGIC     (0x424B5632) /* BKV2 */
#define BACKGROUND_NATIVE_SIDECAR ".nimg"

#define CACHE_CHUNK_SIZE        (32 * 1024)     // A cluster of most cards, read in one command
#define SAVE_CHUNK_SIZE         (8 * 1024)      // One command. A slice can only end between two of these
#define CACHE_SLICE_US          (5000)
#define IMAGE_HEADER_SIZE       (NATIVE_IMAGE_HEADER_SIZE)     // cache_metadata_t is equally long

/**
 * @brief Image cache file being read or written a slice per frame.
 */
typedef struct {
    FILE *file;           /**< NULL when idle. */
    async_file_t async;   /**< To read from the file in the background. */
    bool reading;         /**< The next part is on its way. */
    bool saving;          /**< Writing background->image, otherwise reading into image. */
    bool darkened;        /**< Loaded pixels already have the dark overlay. */
    bool is_main;         /**< It is the user's own background. */
    surface_t *image;     /**< Image being read. */
    int waited;           /**< See sound_allows_card_work. */
    size_t done;          /**< Pixel bytes transferred so far. */
    char *path;           /**< File being written. For the user's own background, it gets the real name at the end. */
    uint32_t source_size; /**< Size of the PNG the written file was decoded from. */
    bool keep_old;        /**< See own_background_swap. */
    bool (*save_name)(void *arg, bool is_new);
    void *save_name_arg;
} background_io_t;

/**
 * @brief Structure representing the background component.
 */
typedef struct {
    char *cache_location;      /**< Path to the cache file location. */
    char *pictures;            /**< Folder with the pictures one can choose. */
    surface_t *image;          /**< Pointer to the loaded image surface. */
    bool image_is_main;        /**< It is the user's own background, not one of a playlist. */
    surface_t *main_image;     /**< The user's own background while a playlist shows another. */
    char *temporary_path;      /**< The background of the playlist, to load it again after a look. */
    bool visualizer_enabled;   /**< Draw animated visualizer instead of image. */
    int visualizer_style;      /**< Visualizer style enum. */
    int visualizer_intensity;  /**< 0=subtle,1=normal,2=full */
    float vis_bars[14];        /**< Smoothed visualizer bar values. */
    float vis_trail_1[14];     /**< First trail buffer (recent). */
    float vis_caps[14];        /**< Peak hold caps. */
    float vis_energy;          /**< How strong the music is, without jumps. */
    uint32_t wash_tick;        /**< What Pulse Wash shows. */
    float wash_energy;
    uint32_t vis_tick;         /**< Animation time, in ticks of the UI clock. */
    background_io_t io;        /**< Cache read or write in progress. */
    bool use_own;              /**< False after a safe start: the user's own background is never read. */
    bool main_exists;          /**< The user's own background is on the card, even if it could not be loaded. */
    bool save_failed;          /**< The user's own background is not on the card. */
    bool load_failed;          /**< The last temporary background can't be read. */
    uint32_t look_changed_at;  /**< See ui_components_background_keep_a_moment. */
} component_background_t;

/**
 * @brief Structure for background image cache metadata.
 */
typedef struct {
    uint32_t magic;    /**< Magic number for cache validation. */
    uint32_t width;    /**< Image width in pixels. */
    uint32_t height;   /**< Image height in pixels. */
    uint32_t size;     /**< Image buffer size, or the source PNG size in a playlist background cache. */
} cache_metadata_t;

/** One rectangle of a visualizer. */
typedef struct {
    area_t area;
    color_t color;
} fill_t;

/** A visualizer that hides everything behind it. */
typedef struct {
    int count;
    fill_t list[FILLS_MAX];
} fills_t;

static component_background_t *background = NULL;
static fills_t fills;               // Until the text panel is drawn over it

static bool string_ends_with(const char *s, const char *suffix) {
    if (!s || !suffix) {
        return false;
    }
    size_t s_len = strlen(s);
    size_t suffix_len = strlen(suffix);
    if (suffix_len > s_len) {
        return false;
    }
    return strcmp(s + (s_len - suffix_len), suffix) == 0;
}

static void visualizer_reset_state(component_background_t *c) {
    if (!c) return;
    memset(c->vis_bars, 0, sizeof(c->vis_bars));
    memset(c->vis_trail_1, 0, sizeof(c->vis_trail_1));
    memset(c->vis_caps, 0, sizeof(c->vis_caps));
    c->vis_energy = 0.0f;
    c->vis_tick = 0;
}

static char *make_variant_cache_path(const char *base_cache_location, const char *source_path) {
    if (!base_cache_location || !source_path) {
        return NULL;
    }

    const char *slash = strrchr(base_cache_location, '/');
    size_t dir_len = slash ? (size_t)(slash - base_cache_location) : 0;
    uint64_t hash = fnv1a64_str(source_path);

    size_t out_len = (dir_len ? dir_len : 1) + 1 + 3 + 16 + 6 + 1; // dir + / + bg_ + hash + .cache + NUL
    char *out = malloc(out_len);
    if (!out) {
        return NULL;
    }

    if (dir_len > 0) {
        memcpy(out, base_cache_location, dir_len);
        out[dir_len] = '\0';
    } else {
        strcpy(out, ".");
        dir_len = 1;
    }

    snprintf(out + dir_len, out_len - dir_len, "/bg_%016" PRIx64 ".cache", hash);
    return out;
}

static size_t surface_size(const surface_t *image) {
    return (size_t)image->height * image->stride;
}

/** @brief Size of the next transfer. Keeps every one after the first on a sector boundary. */
static size_t next_chunk_size(size_t done, size_t total, size_t chunk_size) {
    size_t chunk = (done == 0) ? chunk_size - sizeof(cache_metadata_t) : chunk_size;
    return (chunk < total - done) ? chunk : total - done;
}

/** @return the file behind its header, or NULL if it is missing or damaged */
static FILE *open_checked(const char *cache_path, uint32_t magic, uint32_t source_size, cache_metadata_t *meta) {
    FILE *f = fopen(cache_path, "rb");
    if (!f) {
        return NULL;
    }
    setbuf(f, NULL);

    struct stat st;
    if (fread(meta, sizeof(*meta), 1, f) != 1 || fstat(fileno(f), &st) != 0 || meta->magic != magic ||
        meta->width == 0 || meta->width > DISPLAY_WIDTH || meta->height == 0 || meta->height > DISPLAY_HEIGHT) {
        fclose(f);
        return NULL;
    }

    uint32_t pixels_size = meta->width * meta->height * sizeof(uint16_t);
    uint32_t expected = (magic == VARIANT_CACHE_MAGIC) ? source_size : pixels_size;
    if (meta->size != expected || st.st_size < (off_t)(sizeof(*meta) + pixels_size)) {
        fclose(f);
        return NULL;
    }
    return f;
}

static bool is_good_copy(const char *cache_path, uint32_t magic, uint32_t source_size) {
    cache_metadata_t meta;
    FILE *f = cache_path ? open_checked(cache_path, magic, source_size, &meta) : NULL;
    return f && fclose(f) == 0;
}

static bool is_good_own(const char *path) {
    return is_good_copy(path, DARK_CACHE_MAGIC, 0) || is_good_copy(path, CACHE_METADATA_MAGIC, 0);
}

static bool is_good_native(const char *path) {
    int width, height;
    struct stat st;
    FILE *f = path ? native_image_open_header(path, DISPLAY_WIDTH, DISPLAY_HEIGHT, &width, &height, NULL) : NULL;
    bool is_good = f && fstat(fileno(f), &st) == 0 && st.st_size >= (off_t)(NATIVE_IMAGE_HEADER_SIZE + (width * height * sizeof(uint16_t)));
    if (f) {
        fclose(f);
    }
    return is_good;
}

/** @return the native image itself, or the one next to a PNG. The caller frees it. */
static char *make_native_path(const char *source_path) {
    return string_ends_with(source_path, BACKGROUND_NATIVE_SIDECAR) ? strdup(source_path)
        : native_image_make_sidecar_path(source_path, BACKGROUND_NATIVE_SIDECAR);
}

/**
 * @brief Open a cache file, check it and allocate the image.
 *
 * @param source_size Expected size of the source PNG, ignored for the main cache.
 * @return File positioned at the first pixel, or NULL.
 */
static FILE *open_cache_file(const char *cache_path, uint32_t magic, uint32_t source_size, surface_t **out_image, async_file_t *async) {
    cache_metadata_t meta;
    FILE *f = open_checked(cache_path, magic, source_size, &meta);
    if (!f) {
        return NULL;
    }

    surface_t *image = calloc(1, sizeof(surface_t));
    if (image) {
        *image = canvas_alloc_picture(meta.width, meta.height);
    }
    if (!image || !image->buffer || memory_left() < FREE_MEMORY_MIN) {
        if (image) {
            canvas_free_picture(image);
        }
        free(image);
        fclose(f);
        return NULL;
    }
    *out_image = image;
    async_file_open(async, f, cache_path);
    return f;
}

static uint8_t u8_clamp(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static color_t hsv_to_rgb(float h, float s, float v) {
    while (h < 0.0f) h += 1.0f;
    while (h >= 1.0f) h -= 1.0f;

    float r = v, g = v, b = v;
    if (s > 0.0f) {
        float hf = h * 6.0f;
        int i = (int)hf;
        float f = hf - (float)i;
        float p = v * (1.0f - s);
        float q = v * (1.0f - s * f);
        float t = v * (1.0f - s * (1.0f - f));

        switch (i % 6) {
            case 0: r = v; g = t; b = p; break;
            case 1: r = q; g = v; b = p; break;
            case 2: r = p; g = v; b = t; break;
            case 3: r = p; g = q; b = v; break;
            case 4: r = t; g = p; b = v; break;
            default: r = v; g = p; b = q; break;
        }
    }

    return RGBA32(u8_clamp((int)(r * 255.0f)),
                  u8_clamp((int)(g * 255.0f)),
                  u8_clamp((int)(b * 255.0f)),
                  0xFF);
}

/** The strength of the visualizer is its brightness. */
static color_t vis_color(const component_background_t *c, color_t color) {
    static const float brightness[] = { 0.5f, 0.75f, 1.0f };
    float scale = brightness[c->visualizer_intensity];
    return RGBA32(color.r * scale, color.g * scale, color.b * scale, 0xFF);
}

static bool visualizer_get_meter(component_background_t *c, float *out_base, float *out_peak) {
    (void)c;
    sound_bgm_meter_t meter = {0};
    bool have_meter = sound_bgm_meter_get(&meter);
    float base = 0.0f;
    float peak = 0.0f;
    if (have_meter) {
        base = (meter.avg_l + meter.avg_r) * 0.5f;
        peak = (meter.peak_l + meter.peak_r) * 0.5f;
    }
    if (out_base) *out_base = base;
    if (out_peak) *out_peak = peak;
    return have_meter;
}

/** Follows the music at a limited speed. Large areas that jump with a hard, fast beat can cause seizures. */
static float follow_energy(component_background_t *c, float energy) {
    float step = VISUALIZER_ENERGY_STEP * ui_clock_elapsed();
    c->vis_energy += MAX(-step, MIN(energy - c->vis_energy, step));
    return c->vis_energy;
}

static void add_fill(int x0, int y0, int x1, int y1, color_t color) {
    assertf(fills.count < FILLS_MAX, "Too many rectangles in a visualizer");
    fills.list[fills.count++] = (fill_t) { { x0, y0, x1, y1 }, color };
}

static void draw_fills(const void *arg, const area_t *part) {
    const fills_t *it = arg;
    rdpq_set_mode_fill(it->list[0].color);
    for (int i = 0; i < it->count; i++) {
        area_t area = it->list[i].area;
        if (area_intersect(&area, part)) {
            rdpq_set_fill_color(it->list[i].color);
            rdpq_fill_rectangle(area.x0, area.y0, area.x1, area.y1);
        }
    }
}

/** All but the first in one command for the canvas. With dozens, finding out what changed takes longer than drawing. */
static void show_fills(area_t part, int brightness) {
    fills_t shown = { .count = fills.count - 1 };
    area_t bounds = fills.list[1].area;
    for (int i = 0; i < fills.count; i++) {
        fill_t fill = fills.list[i];
        fill.color.r = fill.color.r * brightness / 255;
        fill.color.g = fill.color.g * brightness / 255;
        fill.color.b = fill.color.b * brightness / 255;
        if (i > 0) {
            shown.list[i - 1] = fill;
            bounds = area_join(&bounds, &fill.area);
        } else if (area_intersect(&fill.area, &part)) {
            canvas_fill(fill.area.x0, fill.area.y0, fill.area.x1, fill.area.y1, fill.color);
        }
    }
    if (area_intersect(&bounds, &part)) {
        canvas_custom(bounds, draw_fills, &shown, offsetof(fills_t, list[shown.count]));
    }
}

bool ui_components_background_darken(int x0, int y0, int x1, int y1, uint8_t alpha) {
    if (fills.count == 0) {
        return false;
    }
    show_fills((area_t) { x0, y0, x1, y1 }, 255 - alpha);
    fills.count = 0;
    return true;
}

static void clear(void) {
    canvas_fill(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, BACKGROUND_EMPTY_COLOR);
}

/** In the middle, with black around it if it is smaller than the screen. */
static void draw_image(const surface_t *image) {
    int x0 = DISPLAY_CENTER_X - (image->width / 2);
    int y0 = DISPLAY_CENTER_Y - (image->height / 2);
    int x1 = x0 + image->width;
    int y1 = y0 + image->height;
    canvas_fill(0, 0, DISPLAY_WIDTH, y0, BACKGROUND_EMPTY_COLOR);
    canvas_fill(0, y1, DISPLAY_WIDTH, DISPLAY_HEIGHT, BACKGROUND_EMPTY_COLOR);
    canvas_fill(0, y0, x0, y1, BACKGROUND_EMPTY_COLOR);
    canvas_fill(x1, y0, DISPLAY_WIDTH, y1, BACKGROUND_EMPTY_COLOR);
    canvas_image(image, x0, y0, NULL);
}

/** At the bottom, or as large as the screen. */
static void draw_visualizer_bars(component_background_t *c, bool is_large) {
    float base = 0.0f;
    float peak = 0.0f;
    bool have_meter = visualizer_get_meter(c, &base, &peak);

    const int bars = (int)(sizeof(c->vis_bars) / sizeof(c->vis_bars[0]));
    const int bar_w = is_large ? 34 : 14;
    const int gap = is_large ? 8 : 6;
    const int total_w = bars * (bar_w + gap) - gap;
    const int x0 = (DISPLAY_WIDTH - total_w) / 2;
    const int bottom = DISPLAY_HEIGHT - (is_large ? 60 : 34);
    const int panel_top = is_large ? 60 : bottom - 84;
    const int line = is_large ? 2 : 1;
    // Large areas that jump with a hard, fast beat can cause seizures.
    const float rise = is_large ? VISUALIZER_ENERGY_STEP * ui_clock_elapsed() : 1.0f;
    const int max_h = bottom - panel_top - 8;

    // Keep playlist/background image visible; darken only the visualizer strip.
    add_fill(0, panel_top - 3, DISPLAY_WIDTH, bottom + 3, vis_color(c, RGBA32(0x05, 0x08, 0x0C, 0xFF)));
    add_fill(0, panel_top - 3 - line, DISPLAY_WIDTH, panel_top - 3, vis_color(c, RGBA32(0xC8, 0xD8, 0xFF, 0xFF)));
    for (int y = panel_top; y < bottom; y += is_large ? 40 : 10) {
        add_fill(0, y, DISPLAY_WIDTH, y + line, vis_color(c, RGBA32(0x0D, 0x13, 0x18, 0xFF)));
    }

    for (int i = 0; i < bars; i++) {
        // Cheap deterministic motion so the visualizer still animates gently when music is quiet.
        float pulse = (float)(((c->vis_tick * 3) + (i * 11)) % 64) / 63.0f;
        if (pulse > 0.5f) {
            pulse = 1.0f - pulse;
        }
        pulse *= 2.0f;

        float center = (float)(i < bars / 2 ? i : (bars - 1 - i)) / (float)(bars / 2);
        float center_weight = 0.88f + center * 0.18f;
        float band_shape = 0.92f + 0.12f * (float)(((i * 7) + (int)c->vis_tick) % 9) / 8.0f;
        // Bias heavily toward instantaneous peaks to reduce perceived lag.
        float peak_drive = peak * (0.85f + 0.35f * pulse);
        float body_drive = base * (0.06f + 0.10f * band_shape);
        float target = ((peak_drive * center_weight) + body_drive) * band_shape;
        if (!have_meter) {
            target = 0.03f + pulse * 0.05f;
        }
        if (target > 1.0f) {
            target = 1.0f;
        }

        if (ui_clock_elapsed() > 0) {
            // Immediate rise and quick release for minimal visual lag.
            if (target > c->vis_bars[i]) {
                c->vis_bars[i] = MIN(target, c->vis_bars[i] + rise);
            } else {
                c->vis_bars[i] = MAX((c->vis_bars[i] * 0.58f) + (target * 0.42f), c->vis_bars[i] - rise);
            }

            // Trail buffers for a cheap WMP/Winamp-style persistence effect.
            c->vis_trail_1[i] = (c->vis_trail_1[i] * 0.70f) + (c->vis_bars[i] * 0.30f);
            // Peak hold cap with gradual fall.
            if (c->vis_bars[i] >= c->vis_caps[i]) {
                c->vis_caps[i] = c->vis_bars[i];
            } else {
                c->vis_caps[i] -= 0.018f;
                if (c->vis_caps[i] < c->vis_bars[i]) {
                    c->vis_caps[i] = c->vis_bars[i];
                }
                if (c->vis_caps[i] < 0.0f) {
                    c->vis_caps[i] = 0.0f;
                }
            }
        }

        int h = (int)(c->vis_bars[i] * max_h);
        if (h < 2) {
            h = 2;
        }
        int h_t1 = (int)(c->vis_trail_1[i] * max_h);
        if (h_t1 < 1) h_t1 = 1;
        int x = x0 + i * (bar_w + gap);
        int y = bottom - h;
        int y_t1 = bottom - h_t1;

        float hue = (float)((c->vis_tick * 2) + (i * 10)) / 256.0f;
        color_t trail1_col = vis_color(c, hsv_to_rgb(hue + 0.01f, 0.85f, 0.72f));
        color_t fill_lo = vis_color(c, hsv_to_rgb(hue + 0.08f, 0.90f, 0.70f));
        color_t fill_mid = vis_color(c, hsv_to_rgb(hue + 0.03f, 0.92f, 0.85f));
        color_t fill_hi = vis_color(c, hsv_to_rgb(hue, 0.95f, 1.00f));
        color_t cap_col = vis_color(c, hsv_to_rgb(hue + 0.15f, 0.55f, 1.00f));

        // Trail for persistence.
        add_fill(x, y_t1, x + bar_w, bottom, trail1_col);

        // Outer bar body
        add_fill(x, y, x + bar_w, bottom, vis_color(c, RGBA32(0x14, 0x1D, 0x28, 0xFF)));

        // Segmented rainbow fill.
        int fill_h = h - 2;
        int fill_top = bottom - 1 - fill_h;
        int split1 = fill_top + (fill_h / 2);
        int split2 = fill_top + ((fill_h * 4) / 5);
        add_fill(x + 1, split1, x + bar_w - 1, bottom - 1, fill_hi);
        add_fill(x + 1, split2, x + bar_w - 1, split1, fill_mid);
        add_fill(x + 1, fill_top, x + bar_w - 1, split2, fill_lo);

        // Peak cap (per-bar hold, not global peak).
        int cap_y = bottom - 2 - (int)(c->vis_caps[i] * max_h);
        if (cap_y < y) {
            cap_y = y;
        }
        add_fill(x, cap_y - 1, x + bar_w, cap_y + 2, vis_color(c, RGBA32(0x00, 0x00, 0x00, 0xFF)));
        add_fill(x + 1, cap_y, x + bar_w - 1, cap_y + 1, cap_col);
    }
    show_fills((area_t) { 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT }, 255);
    fills.count = 0;
}

static void draw_visualizer_pulse_wash(component_background_t *c) {
    float base = 0.0f, peak = 0.0f;
    bool have_meter = visualizer_get_meter(c, &base, &peak);

    float energy = (peak * 0.75f) + (base * 0.25f);
    if (!have_meter) {
        energy = 0.08f + 0.04f * (float)((c->vis_tick % 60)) / 59.0f;
    }
    energy = follow_energy(c, MIN(energy, 1.0f));
    // It changes the whole screen, and the console can't draw that 60 times a second.
    uint32_t tick = c->vis_tick & ~1u;
    if (tick != c->wash_tick) {
        c->wash_tick = tick;
        c->wash_energy = energy;
    }
    energy = c->wash_energy;

    float hue = (float)((tick * 2) % 512) / 512.0f;
    color_t wash_a = vis_color(c, hsv_to_rgb(hue, 0.85f, 0.75f + 0.20f * energy));
    color_t wash_b = vis_color(c, hsv_to_rgb(hue + 0.33f, 0.65f, 0.55f + 0.20f * energy));
    color_t wash_c = vis_color(c, hsv_to_rgb(hue + 0.66f, 0.75f, 0.45f + 0.25f * energy));

    // Full-screen layered pulse wash (few large quads = cheap).
    add_fill(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT / 2, wash_a);
    add_fill(0, DISPLAY_HEIGHT / 2, DISPLAY_WIDTH, DISPLAY_HEIGHT, wash_b);

    int cx = DISPLAY_WIDTH / 2;
    int cy = DISPLAY_HEIGHT / 2;
    int spread = 70 + (int)(energy * 120.0f);
    add_fill(cx - spread, cy - (18 + spread / 5), cx + spread, cy + (18 + spread / 5), wash_c);
    add_fill(cx - (12 + spread / 4), cy - spread, cx + (12 + spread / 4), cy + spread, wash_a);

    // Moving color bands.
    for (int i = 0; i < 4; i++) {
        int band_h = 16 + (i * 6);
        int y = (int)((tick * (2 + i) + i * 53) % (DISPLAY_HEIGHT + band_h)) - band_h;
        color_t band = vis_color(c, hsv_to_rgb(hue + (float)i * 0.12f, 0.9f, 0.9f));
        add_fill(0, y, DISPLAY_WIDTH, y + band_h, band);
    }
    }

static void draw_visualizer_sunburst(component_background_t *c) {
    float base = 0.0f, peak = 0.0f;
    bool have_meter = visualizer_get_meter(c, &base, &peak);

    float energy = (peak * 0.8f) + (base * 0.2f);
    if (!have_meter) {
        energy = 0.10f;
    }
    energy = follow_energy(c, MIN(energy, 1.0f));

    int cx = DISPLAY_WIDTH / 2;
    int cy = (DISPLAY_HEIGHT / 2) - 8;
    float hue = (float)((c->vis_tick * 3) % 512) / 512.0f;

    add_fill(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, vis_color(c, RGBA32(0x02, 0x03, 0x06, 0xFF)));

    // Expanding pulse rings (axis-aligned rectangles).
    for (int r = 0; r < 3; r++) {
        int phase = ((int)c->vis_tick * (3 + r)) + (r * 41);
        int radius = 20 + (phase % 180) + (int)(energy * 30.0f);
        int thick = 2 + r;
        color_t ring = vis_color(c, hsv_to_rgb(hue + 0.08f * r, 0.85f, 0.95f));
        add_fill(cx - radius, cy - radius, cx + radius, cy - radius + thick, ring);
        add_fill(cx - radius, cy + radius - thick, cx + radius, cy + radius, ring);
        add_fill(cx - radius, cy - radius, cx - radius + thick, cy + radius, ring);
        add_fill(cx + radius - thick, cy - radius, cx + radius, cy + radius, ring);
    }

    // Cardinal and diagonal "rays" approximated with rectangles / stepped quads.
    int ray = 50 + (int)(energy * 170.0f);
    color_t ray1 = vis_color(c, hsv_to_rgb(hue, 0.95f, 1.0f));
    color_t ray2 = vis_color(c, hsv_to_rgb(hue + 0.18f, 0.90f, 0.95f));
    color_t core = vis_color(c, hsv_to_rgb(hue + 0.08f, 0.35f, 1.0f));

    add_fill(cx - 10, cy - ray, cx + 10, cy + ray, ray1);
    add_fill(cx - ray, cy - 8, cx + ray, cy + 8, ray1);

    for (int s = 0; s < 5; s++) {
        int step = 12 + s * 14;
        int width = 10 - s;
        if (width < 3) width = 3;
        int len = ray - (s * 18);
        if (len < 12) len = 12;
        add_fill(cx + step, cy - step - width, cx + step + len/4, cy - step + width, ray2);
        add_fill(cx - step - len/4, cy - step - width, cx - step, cy - step + width, ray2);
        add_fill(cx + step, cy + step - width, cx + step + len/4, cy + step + width, ray2);
        add_fill(cx - step - len/4, cy + step - width, cx - step, cy + step + width, ray2);
    }

    // Center orb pulse.
    int core_r = 12 + (int)(energy * 22.0f);
    add_fill(cx - core_r - 2, cy - core_r - 2, cx + core_r + 2, cy + core_r + 2, vis_color(c, RGBA32(0x00, 0x00, 0x00, 0xFF)));
    add_fill(cx - core_r, cy - core_r, cx + core_r, cy + core_r, core);
    }

/** What the traces of the oscilloscope look like in this frame. */
typedef struct {
    uint32_t tick;
    int left, width, center_y, amp;
    float energy, peak;
    color_t colors[4];      // The last one is the bright trace on top
} scope_t;

/** Hundreds of small rectangles, so they are one command for the canvas. */
static void draw_scope(const void *arg, const area_t *part) {
    const scope_t *it = arg;
    rdpq_set_mode_fill(it->colors[0]);
    for (int lane = 0; lane < 4; lane++) {
        bool top = lane == 3;
        rdpq_set_fill_color(it->colors[lane]);
        float phase = (float)(it->tick * (2 + lane)) * 0.05f;
        float freq = top ? 0.03f + 0.05f * it->energy : 0.025f + (0.010f * lane) + (0.03f * it->energy);
        int prev_x = it->left;
        int prev_y = it->center_y;
        for (int x = 0; x < it->width; x += top ? 3 : 4) {
            float yv = top
                ? fast_sinf((x * freq) + ((float)it->tick * 0.12f)) * (0.65f + 0.30f * it->peak)
                : fast_sinf((x * freq) + phase) * (0.45f + 0.25f * lane)
                    + fast_sinf((x * (freq * 0.47f)) - (phase * 1.7f)) * (0.25f + 0.10f * it->energy);
            int y = it->center_y + (int)(yv * (float)it->amp);
            area_t line = { prev_x, MIN(prev_y, y), it->left + x + 2, MAX(prev_y, y) + 2 };
            // The scissor isn't enough: in fill mode the console loses pixels of a rectangle that begins left of it.
            if (area_intersect(&line, part)) {
                rdpq_fill_rectangle(line.x0, line.y0, line.x1, line.y1);
            }
            prev_x = it->left + x;
            prev_y = y;
        }
    }
}

static void draw_visualizer_oscilloscope(component_background_t *c, bool is_large) {
    float base = 0.0f, peak = 0.0f;
    bool have_meter = visualizer_get_meter(c, &base, &peak);

    const int left = 26;
    const int right = DISPLAY_WIDTH - 26;
    const int center_y = is_large ? DISPLAY_CENTER_Y : DISPLAY_HEIGHT - 72;
    if (is_large) {
        base = peak = follow_energy(c, peak);
    }
    const int amp = is_large ? 30 + (int)(peak * 80.0f) : 14 + (int)(peak * 42.0f);
    const int width = right - left;

    if (!is_large) {
        canvas_fill(0, center_y - 42, DISPLAY_WIDTH, center_y + 42, vis_color(c, RGBA32(0x03, 0x06, 0x0A, 0xFF)));
    }
    canvas_fill(left, center_y, right, center_y + (is_large ? 2 : 1), vis_color(c, RGBA32(0xB0, 0xD8, 0xFF, 0xFF)));

    float energy = peak * 0.75f + base * 0.25f;
    if (!have_meter) energy = 0.10f;

    scope_t scope = {
        .tick = c->vis_tick, .left = left, .width = width, .center_y = center_y, .amp = amp,
        .energy = energy, .peak = peak,
    };
    float hue = (float)c->vis_tick / 180.0f;
    for (int lane = 0; lane < 3; lane++) {
        scope.colors[lane] = vis_color(c, hsv_to_rgb(hue + lane * 0.08f, 0.9f, 1.0f));
    }
    scope.colors[3] = vis_color(c, hsv_to_rgb((float)c->vis_tick / 160.0f, 0.35f, 1.0f));
    area_t area = { left, center_y - (amp * 2), right + 2, center_y + (amp * 2) + 2 };
    canvas_custom(area, draw_scope, &scope, sizeof(scope));
}

/**
 * @brief Prepare the background image for display.
 *
 * @param c Pointer to the background component structure.
 * @param darken False if the pixels already have the dark overlay.
 */
static void prepare_background(component_background_t *c, bool darken) {
    if (darken) {
        rdpq_attach(c->image, NULL);
        rdpq_mode_push();
            rdpq_set_mode_standard();
            rdpq_set_prim_color(BACKGROUND_OVERLAY_COLOR);
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_fill_rectangle(0, 0, c->image->width, c->image->height);
        rdpq_mode_pop();
        rdpq_detach();
    }
    canvas_forget();
}

/** The previous frame may still be drawing the image. */
static void free_image(surface_t **image) {
    if (!*image) {
        return;
    }
    rspq_wait();
    canvas_free_picture(*image);
    free(*image);
    *image = NULL;
}

static void release_image(void) {
    free_image(&background->image);
}

static void release_main_image(void) {
    free_image(&background->main_image);
}

/** Show another image. The user's own is kept if there is memory, to go back without reading the card. */
static void set_image(surface_t *image, bool darken, bool is_main) {
    if (is_main) {
        release_main_image();
    } else if (background->image && background->image_is_main && is_memory_expanded()) {
        release_main_image();
        background->main_image = background->image;
        background->image = NULL;
    }
    release_image();
    background->image = image;
    background->image_is_main = is_main;
    prepare_background(background, darken);
}

static void io_cancel(void) {
    background_io_t *io = &background->io;
    if (io->file) {
        // An unfinished write has no valid header, so the next load ignores it.
        async_file_cancel(&io->async);
        fclose(io->file);
    }
    if (io->image) {
        canvas_free_picture(io->image);
        free(io->image);
    }
    free(io->path);
    memset(io, 0, sizeof(*io));
}

static void io_start_load(FILE *file, const async_file_t *async, surface_t *image, bool darkened, bool is_main) {
    background->io = (background_io_t){ .file = file, .async = *async, .image = image, .darkened = darkened, .is_main = is_main };
}

static void io_finish_save(bool ok) {
    background_io_t *io = &background->io;
    cache_metadata_t meta = {
        .magic = io->is_main ? DARK_CACHE_MAGIC : VARIANT_CACHE_MAGIC,
        .width = background->image->width,
        .height = background->image->height,
        .size = io->is_main ? surface_size(background->image) : io->source_size,
    };
    ok = ok && fseek(io->file, 0, SEEK_SET) == 0 && fwrite(&meta, sizeof(meta), 1, io->file) == 1;
    ok = (fclose(io->file) == 0) && ok;
    io->file = NULL;
    if (!ok) {
        file_delete(io->path);
    }
    if (io->is_main) {
        ok = ok && own_background_swap(background->cache_location, background->pictures, io->keep_old, io->save_name, io->save_name_arg);
        background->main_exists = ok || !file_is_missing(background->cache_location);
        background->save_failed = background->save_failed || !ok;
    }
    io_cancel();
}

/**
 * @brief Continue the cache read or write for a few milliseconds.
 * @param now Somebody waits for the end of the save: write in large blocks, also while the music needs the time.
 */
static void io_poll(bool now) {
    background_io_t *io = &background->io;
    uint64_t start_us = get_ticks_us();

    while (io->file && (get_ticks_us() - start_us) < CACHE_SLICE_US) {
        surface_t *image = io->saving ? background->image : io->image;
        size_t size = surface_size(image);
        size_t chunk = next_chunk_size(io->done, size, io->saving && !now ? SAVE_CHUNK_SIZE : CACHE_CHUNK_SIZE);

        if (io->saving) {
            if (!now && !sound_allows_card_work(&io->waited)) {
                return;
            }
            bool ok = (fwrite((uint8_t *)image->buffer + io->done, chunk, 1, io->file) == 1);
            io->done += chunk;
            if (!ok || io->done == size) {
                io_finish_save(ok);
            }
            continue;
        }

        io->reading = io->reading
            || async_file_read(&io->async, IMAGE_HEADER_SIZE + io->done, (uint8_t *)image->buffer + io->done, chunk);
        background_read_state_t state = io->reading ? async_file_poll(&io->async) : BACKGROUND_READ_RUNNING;
        if (state == BACKGROUND_READ_RUNNING) {
            return;
        }
        io->reading = false;
        if (state != BACKGROUND_READ_DONE) {
            background->load_failed = true;
            io_cancel();
            return;
        }
        io->done += chunk;
        if (io->done == size) {
            bool darkened = io->darkened;
            bool is_main = io->is_main;
            io->image = NULL;
            io_cancel();
            set_image(image, !darkened, is_main);
        }
    }
}

/** The file is still being written from the image that is about to go. */
static void finish_main_save(void) {
    while (background->io.file && background->io.saving && background->io.is_main) {
        io_poll(true);
        sound_poll_if_low();
    }
}

static void set_temporary_path(const char *path) {
    char *copy = path ? strdup(path) : NULL;       // It can be the same one
    free(background->temporary_path);
    background->temporary_path = copy;
}

/** Looks don't show it, so the memory is theirs. */
static void release_all(void) {
    if (background->io.file && background->io.saving) {
        return;     // It is saved from this memory, and goes afterwards
    }
    if (background->io.file) {
        io_cancel();
    }
    if (background->image || background->main_image) {
        release_image();
        release_main_image();
        canvas_forget();
    }
}

void ui_components_background_poll(void) {
    if (background && background->io.file) {
        io_poll(false);
    }
    // Also a new one, once it is saved
    if (background && look_is_active() && ui_clock_ticks() - background->look_changed_at >= RELEASE_TICKS) {
        release_all();
    }
}

void ui_components_background_keep_a_moment(void) {
    if (background) {
        background->look_changed_at = ui_clock_ticks();
    }
}

/** Read all of it now. */
static void finish_load(void) {
    while (background->io.file && !background->io.saving) {
        io_poll(true);
        sound_poll_if_low();
    }
}

/** @return whether a playlist's picture is on the card without the need to decode a PNG */
static bool has_copy(const char *source_path) {
    if (string_ends_with(source_path, OWN_BACKGROUND_EXTENSION)) {
        return is_good_own(source_path);
    }
    char *path = make_native_path(source_path);
    bool found = is_good_native(path);
    free(path);
    if (!found) {
        path = make_variant_cache_path(background->cache_location, source_path);
        found = is_good_copy(path, VARIANT_CACHE_MAGIC, (uint32_t)file_get_size((char *)source_path));
        free(path);
    }
    return found;
}

static bool start_again(void) {
    if (background->temporary_path) {
        return ui_components_background_load_temporary_cached(background->temporary_path);
    }
    ui_components_background_reload_cache();
    return background->io.file;
}

void ui_components_background_restore(void) {
    if (!background || background->image || background->io.file) {
        return;
    }
    if (background->temporary_path && !has_copy(background->temporary_path)) {
        set_temporary_path(NULL);       // The browser decodes it
    }
    if (!background->temporary_path && !(background->use_own && background->main_exists)) {
        return;
    }
    bool started = start_again();
    bool needs_room = !started && (background->temporary_path || is_good_own(background->cache_location));
    if (needs_room && !look_has_made_room() && look_make_room()) {
        started = start_again();
        finish_load();
        look_made_room();
    }
    if (!started && background->temporary_path) {
        ui_components_background_reload_cache();
    }
    finish_load();
}

/**
 * @brief Initialize the background component and load from cache.
 *
 * @param cache_location Path to the cache file location.
 * @param pictures Folder with the pictures one can choose.
 * @param use_own Whether to show the user's own background.
 */
void ui_components_background_init(const char *cache_location, const char *pictures, bool use_own) {
    if (!background) {
        background = calloc(1, sizeof(component_background_t));
        if (!background) {
            return;
        }
        background->cache_location = strdup(cache_location);
        background->pictures = strdup(pictures);
        if (!background->cache_location || !background->pictures) {
            free(background->cache_location);
            free(background->pictures);
            free(background);
            background = NULL;
            return;
        }
        background->use_own = use_own;
        if (use_own) {      // A safe start leaves the card alone. A change of the background looks again.
            own_background_recover(cache_location, pictures);
        }
        background->main_exists = !file_is_missing(cache_location);
        ui_components_background_reload_cache();
        finish_load();
    }
}

/**
 * @brief Free the background component and its resources.
 */
void ui_components_background_free(void) {
    if (background) {
        finish_main_save();
        io_cancel();
        release_image();
        release_main_image();
        free(background->temporary_path);
        free(background->cache_location);
        free(background->pictures);
        free(background);
        background = NULL;
    }
}

void ui_components_background_replace_image_temporary(surface_t *image) {
    if (!background) {
        canvas_free_picture(image);
        free(image);
        return;
    }
    finish_main_save();
    io_cancel();
    set_image(image, true, false);
}

/** Save the image that is shown now, a slice per frame. */
static void io_start_save(char *path, bool is_main, uint32_t source_size) {
    FILE *f = path && file_recreate(path) ? fopen(path, "wb") : NULL;
    if (!f) {
        free(path);
        background->save_failed = background->save_failed || is_main;
        return;
    }

    setbuf(f, NULL);
    // The real header is written last, over this one.
    cache_metadata_t blank = {0};
    fwrite(&blank, sizeof(blank), 1, f);

    background->io = (background_io_t){
        .file = f,
        .saving = true,
        .is_main = is_main,
        .path = path,
        .source_size = source_size,
    };
    // The RDP may still be darkening the pixels that get written.
    rspq_wait();
}

void ui_components_background_keep(bool keep_old, bool (*save_name)(void *arg, bool is_new), void *arg) {
    if (!background || !background->image || !background->cache_location) {
        return;
    }
    finish_main_save();
    io_cancel();
    release_main_image();
    set_temporary_path(NULL);
    background->image_is_main = true;
    background->use_own = true;
    if (!own_background_recover(background->cache_location, background->pictures)) {
        background->save_failed = true;
        return;
    }
    char path[256];
    own_background_new_path(background->cache_location, path);
    background->main_exists = true;
    io_start_save(strdup(path), true, 0);
    background->io.keep_old = keep_old;
    background->io.save_name = save_name;
    background->io.save_name_arg = arg;
}

bool ui_components_background_is_saving(void) {
    return background && background->io.file && background->io.saving && background->io.is_main;
}

void ui_components_background_finish_save(void) {
    if (background) {
        finish_main_save();
    }
}

bool ui_components_background_save_failed(void) {
    bool failed = background && background->save_failed;
    if (failed) {
        background->save_failed = false;
    }
    return failed;
}

void ui_components_background_hide(void) {
    if (background) {
        finish_main_save();
        io_cancel();
        set_image(NULL, false, false);
        set_temporary_path(NULL);
        background->load_failed = false;
    }
}

bool ui_components_background_move_to_pictures(void) {
    if (!background) {
        return true;
    }
    finish_main_save();
    bool moved = own_background_recover(background->cache_location, background->pictures)
        && own_background_move(background->cache_location, background->pictures);
    if (!moved) {
        own_background_recover(background->cache_location, background->pictures);
    }
    background->main_exists = background->main_exists && !moved;
    return moved;
}

void ui_components_background_remove(void) {
    if (background) {
        ui_components_background_hide();
        release_main_image();
        if (background->cache_location) {
            // Also a new one that waits for its place, or it would be back at the next start.
            bool ok = own_background_recover(background->cache_location, background->pictures)
                && (file_is_missing(background->cache_location) || file_delete(background->cache_location));
            background->main_exists = !ok;
            background->save_failed = background->save_failed || !ok;
        }
    }
}

bool ui_components_background_load_failed(void) {
    return background && background->load_failed;
}

bool ui_components_background_has_image(void) {
    return background && background->image;
}

bool ui_components_background_exists(void) {
    return background && background->main_exists;
}

bool ui_components_background_is_temporary(void) {
    return background && ((look_is_active() && background->temporary_path)
        || (background->image && !background->image_is_main)
        || (background->io.file && !background->io.saving && !background->io.is_main));
}

bool ui_components_background_is_main(void) {
    return ui_components_background_has_image() && background->image_is_main;
}

/**
 * @brief Start loading a playlist background without decoding a PNG.
 *
 * The image appears once ui_components_background_draw has read all of it.
 *
 * @param source_path Path of the PNG or native image.
 * @return false if only the PNG is available.
 */
bool ui_components_background_load_temporary_cached(const char *source_path) {
    if (!background || !background->cache_location || !source_path) {
        return false;
    }
    finish_main_save();
    io_cancel();
    background->load_failed = false;
    set_temporary_path(source_path);
    source_path = background->temporary_path;
    if (!source_path) {
        return false;
    }
    if (look_is_active()) {
        if (!has_copy(source_path)) {
            set_temporary_path(NULL);
            return false;
        }
        return true;        // Classic will show it
    }

    async_file_t async;
    surface_t *image = NULL;
    FILE *f = NULL;
    if (string_ends_with(source_path, OWN_BACKGROUND_EXTENSION)) {
        bool darkened = true;
        f = open_cache_file(source_path, DARK_CACHE_MAGIC, 0, &image, &async);
        if (!f) {
            darkened = false;
            f = open_cache_file(source_path, CACHE_METADATA_MAGIC, 0, &image, &async);
        }
        if (f) {
            io_start_load(f, &async, image, darkened, false);
        }
        return f != NULL;
    }
    char *native_path = make_native_path(source_path);
    f = is_good_native(native_path) ? native_image_open(native_path, DISPLAY_WIDTH, DISPLAY_HEIGHT, &image, &async) : NULL;
    free(native_path);
    if (f) {
        io_start_load(f, &async, image, false, false);
        return true;
    }

    char *cache_path = make_variant_cache_path(background->cache_location, source_path);
    if (!cache_path) {
        return false;
    }
    f = open_cache_file(cache_path, VARIANT_CACHE_MAGIC, (uint32_t)file_get_size((char *)source_path), &image, &async);
    free(cache_path);
    if (!f) {
        return false;
    }
    io_start_load(f, &async, image, true, false);
    return true;
}

png_err_t ui_components_background_decode(char *source_path, png_callback_t *callback) {
    png_err_t err = png_decoder_start(source_path, DISPLAY_WIDTH, DISPLAY_HEIGHT, callback, NULL);
    if (err == PNG_OK && look_is_active() && memory_left() < FREE_MEMORY_MIN) {
        png_decoder_abort();
        return PNG_ERR_OUT_OF_MEM;
    }
    return err;
}

/**
 * @brief Start saving the current image as the cached copy of a playlist background PNG.
 */
void ui_components_background_save_temporary_cache(const char *source_path) {
    if (!background || !background->cache_location || !source_path || !background->image) {
        return;
    }
    finish_main_save();
    io_cancel();
    set_temporary_path(source_path);
    io_start_save(make_variant_cache_path(background->cache_location, source_path), false, (uint32_t)file_get_size((char *)source_path));
}

/**
 * @brief Go back to the user's own background.
 */
/** @return false if there is none or too little memory for it */
static bool start_own(void) {
    async_file_t async;
    surface_t *image = NULL;
    bool darkened = true;
    FILE *f = open_cache_file(background->cache_location, DARK_CACHE_MAGIC, 0, &image, &async);
    if (!f) {
        darkened = false;
        f = open_cache_file(background->cache_location, CACHE_METADATA_MAGIC, 0, &image, &async);
    }
    if (f) {
        io_start_load(f, &async, image, darkened, true);
    }
    return f != NULL;
}

void ui_components_background_reload_cache(void) {
    if (!background) {
        return;
    }

    finish_main_save();
    io_cancel();
    set_temporary_path(NULL);
    if (look_is_active()) {
        release_all();
        return;
    }
    if (background->main_image) {
        release_image();
        background->image = background->main_image;
        background->image_is_main = true;
        background->main_image = NULL;
        return;
    }
    if (background->image && background->image_is_main) {
        return;
    }
    if (!is_memory_expanded()) {
        release_image();    // There is no room for two
    }
    bool has_own = background->cache_location && background->use_own;
    if (has_own && start_own()) {
        return;
    }
    if (background->image) {
        release_image();
        if (has_own) {
            start_own();    // Now there may be room
        }
    }
}

void ui_components_background_set_visualizer(bool enabled) {
    if (!background) {
        return;
    }
    background->visualizer_enabled = enabled;
    if (enabled) {
        visualizer_reset_state(background);
    }
}

void ui_components_background_set_visualizer_style(int style) {
    if (!background) {
        return;
    }
    if (style < UI_BACKGROUND_VISUALIZER_BARS || style > UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE) {
        style = UI_BACKGROUND_VISUALIZER_BARS;
    }
    if (background->visualizer_style != style) {
        background->visualizer_style = style;
        visualizer_reset_state(background);
    }
}

void ui_components_background_set_visualizer_intensity(int intensity) {
    if (!background) {
        return;
    }
    if (intensity < 0) intensity = 0;
    if (intensity > 2) intensity = 2;
    background->visualizer_intensity = intensity;
}

bool ui_components_background_is_animated(void) {
    return background && background->visualizer_enabled;
}

bool ui_components_background_is_busy(void) {
    return background && background->io.file;
}

/**
 * @brief Draw the background image or clear the screen if not available.
 */
void ui_components_background_draw(void) {
    fills.count = 0;
    if (look_is_active()) {
        look_draw_background();
        return;
    }
    if (background && background->visualizer_enabled) {
        background->vis_tick = ui_clock_ticks() & 0x7FFFu;
    }

    // Draw a visualizer in every frame: without it in between, the screen flashes.
    bool animated = background && background->visualizer_enabled;
    if (animated && background->visualizer_style == UI_BACKGROUND_VISUALIZER_PULSE_WASH) {
        draw_visualizer_pulse_wash(background);
    } else if (animated && background->visualizer_style == UI_BACKGROUND_VISUALIZER_SUNBURST) {
        draw_visualizer_sunburst(background);
    }
    if (fills.count > 0) {
        show_fills((area_t) { 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT }, 255);
        return;
    }

    if (background && background->image) {
        draw_image(background->image);
    } else {
        clear();
    }
    if (animated && background->visualizer_style == UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE) {
        draw_visualizer_oscilloscope(background, false);
    } else if (animated) {
        draw_visualizer_bars(background, false);
    }
}

void ui_components_visualizer_draw(ui_background_visualizer_style_t style) {
    static ui_background_visualizer_style_t last_style;
    fills.count = 0;
    if (!background) {
        clear();
        return;
    }
    if (style != last_style) {
        visualizer_reset_state(background);
        last_style = style;
    }
    int intensity = background->visualizer_intensity;
    background->visualizer_intensity = 2;
    background->vis_tick = ui_clock_ticks() & 0x7FFFu;
    if (style == UI_BACKGROUND_VISUALIZER_SUNBURST) {
        draw_visualizer_sunburst(background);
    } else {
        clear();
        if (style == UI_BACKGROUND_VISUALIZER_BARS) {
            draw_visualizer_bars(background, true);
        } else {
            draw_visualizer_oscilloscope(background, true);
        }
    }
    background->visualizer_intensity = intensity;
    if (fills.count > 0) {
        show_fills((area_t) { 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT }, 255);
        fills.count = 0;
    }
}
