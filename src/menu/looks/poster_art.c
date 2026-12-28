/**
 * @file poster_art.c
 * @brief Large, turned pictures for Poster
 * @ingroup menu
 *
 * A cover has at most 138x106 pixels and is shown up to three times as large, which looks soft with
 * the filter of the RDP alone. So once it stays on the screen, the CPU makes a picture of twice the
 * size from it with a steep cubic curve, and the RDP only has to enlarge that a bit.
 */

#include <malloc.h>
#include <math.h>
#include <string.h>

#include "../canvas.h"
#include "../strips.h"
#include "look_draw.h"
#include "poster_art.h"
#include "poster_type.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define PIXELS_MAX      (17800)     // Of a cover. The large picture takes 142 KB.
#define LARGE_SIZE      (PIXELS_MAX * 4 * 2)
#define KEEP_FREE       (160 * 1024)
#define WIDTH_MAX       (160)
#define WAIT_SECONDS    (0.35f)     // Everything else has stopped, and no frame that is still being drawn has the last picture
#define RETRY_SECONDS   (5.0f)
#define SLICE_US        (2500)      // In each frame

typedef struct { int16_t rgb[3]; } sample_t;
typedef sample_t samples_t[WIDTH_MAX * 2];

static struct {
    surface_t image;
    uint32_t source;                // Pixels of the cover it is made from
    uint32_t number;                // All pictures get the same memory, so count them
    int row;                        // Of the cover, the next one
    float wait;
} large;
static uint8_t *memory;            // The large picture, then the 5 lines it is made from

static uint32_t sample_pixels (const surface_t *cover) {
    uint32_t hash = (cover->width << 16) | cover->height;
    for (int i = 1; i < 8; i++) {
        // Lines of a picture with an odd width aren't aligned to 4 bytes.
        const uint16_t *line = UncachedAddr((uint8_t *)cover->buffer + ((cover->height * i / 8) * cover->stride));
        hash = (hash ^ line[MIN(6 + (i * 6), cover->width - 1)]) * 0x9E3779B1;
        hash ^= hash >> 15;
    }
    return hash;
}

/** A quarter of the way from `near` to `far`. It stays close to the range of both, so there are no bright edges. */
static inline int between (int before, int near, int far, int after) {
    const int more = 8;
    int value = ((near * 62) + (far * 19) - (before * 12) - (after * 5)) >> 6;
    int low = near < far ? near : far, high = near < far ? far : near;
    return value < low - more ? low - more : value > high + more ? high + more : value;
}

static inline sample_t unpack (uint16_t c) {
    return (sample_t) { { (c >> 8) & 0xF8, (c >> 3) & 0xF8, (c << 2) & 0xF8 } };
}

/** One line of the cover, twice as wide. */
static void widen (sample_t *out, const surface_t *cover, int y) {
    static uint32_t words[(WIDTH_MAX / 2) + 1];
    const uint16_t *line = (uint16_t *)words;
    const int width = cover->width;
    y = MAX(0, MIN(y, cover->height - 1));
    memcpy(words, UncachedAddr((uint8_t *)cover->buffer + (y * cover->stride)), (width * 2 + 3) & ~3);
    sample_t a = unpack(line[0]), b = a, c = a, d = unpack(line[1]);    // x - 2 to x + 1
    for (int x = 0; x < width; x++) {
        sample_t e = unpack(line[MIN(x + 2, width - 1)]);
        for (int i = 0; i < 3; i++) {
            out[x * 2].rgb[i] = between(d.rgb[i], c.rgb[i], b.rgb[i], a.rgb[i]);
            out[(x * 2) + 1].rgb[i] = between(b.rgb[i], c.rgb[i], d.rgb[i], e.rgb[i]);
        }
        a = b;
        b = c;
        c = d;
        d = e;
    }
}

static inline int pack (int value) {
    return value < 0 ? 0 : value > 255 ? 31 : value >> 3;
}

static void make_rows (const surface_t *cover) {
    samples_t *kept = (samples_t *)(memory + LARGE_SIZE);
    static int kept_row[5];
    const int width = cover->width * 2;
    const uint64_t start = get_ticks_us();
    if (large.row == 0) {
        memset(kept_row, 0xFF, sizeof(kept_row));
    }
    while (large.row < cover->height && get_ticks_us() - start < SLICE_US) {
        const int y = large.row++;
        const sample_t *lines[5];       // y - 2 to y + 2
        for (int i = 0; i < 5; i++) {
            const int slot = (y + i) % 5;
            if (kept_row[slot] != y + i) {
                widen(kept[slot], cover, y + i - 2);
                kept_row[slot] = y + i;
            }
            lines[i] = kept[slot];
        }
        for (int half = 0; half < 2; half++) {
            uint16_t *out = CachedAddr((uint8_t *)large.image.buffer + (((y * 2) + half) * large.image.stride));
            const sample_t *before = lines[half ? 1 : 3], *near = lines[2], *far = lines[half ? 3 : 1], *after = lines[half ? 4 : 0];
            for (int x = 0; x < width; x++) {
                int c[3];
                for (int i = 0; i < 3; i++) {
                    c[i] = pack(between(before[x].rgb[i], near[x].rgb[i], far[x].rgb[i], after[x].rgb[i]));
                }
                out[x] = (c[0] << 11) | (c[1] << 6) | (c[2] << 1) | 1;
            }
        }
        data_cache_hit_writeback_invalidate(CachedAddr((uint8_t *)large.image.buffer + (y * 2 * large.image.stride)), 2 * large.image.stride);
    }
}

/** NULL until it is ready. */
static const surface_t *get_large (const surface_t *cover, uint32_t source, bool has_time) {
    if (large.source != source) {
        large.source = source;
        large.row = 0;
        large.wait = 0.0f;
    }
    if (cover->width * cover->height > PIXELS_MAX || cover->width > WIDTH_MAX || surface_get_format(cover) != FMT_RGBA16) {
        return NULL;
    }
    large.wait += look_dt;
    if (large.wait < WAIT_SECONDS) {
        return NULL;
    }
    if (large.row == 0) {
        if (!memory && memory_is_free(LARGE_SIZE + KEEP_FREE)) {
            memory = memalign(16, LARGE_SIZE + (5 * sizeof(samples_t)));
        }
        if (!memory) {
            large.wait = -RETRY_SECONDS;
            return NULL;
        }
        large.image = surface_make(memory, FMT_RGBA16, cover->width * 2, cover->height * 2, cover->width * 4);
        large.number++;
    }
    if (large.row < cover->height && has_time) {
        make_rows(cover);
    }
    return large.row == cover->height ? &large.image : NULL;
}

void poster_art_free (void) {
    free(memory);
    memory = NULL;
    large.source = 0;
}

typedef struct {
    surface_t image;
    uint32_t pixels;
    float x, y, w, h, angle;
} picture_t;

/** The same pixels as rdpq_tex_blit with `filtering`, which draws triangles at any angle. Rectangles would be cheaper, but they round where a picture begins. */
static void draw_strips (const picture_t *it) {
    const surface_t *image = &it->image;
    int lines = strips_begin(image, image->width);
    float c = cosf(it->angle), s = sinf(it->angle), scale_x = it->w / image->width, scale_y = it->h / image->height;
    float right[2] = { c * scale_x, -s * scale_x }, down[2] = { s * scale_y, c * scale_y };
    int middle_s = image->width / 2, middle_t = image->height / 2;
    float left_x = it->x - ((middle_s * right[0]) + (middle_t * down[0])), left_y = it->y - ((middle_s * right[1]) + (middle_t * down[1]));
    float wide_x = right[0] * image->width, wide_y = right[1] * image->width;
    for (int t = 0; t < image->height;) {
        // The filter needs a line above and one below.
        int first = MAX(t - 1, 0), last = MIN(first + lines, image->height), end = last == image->height ? last : last - 1;
        float x0 = left_x + (down[0] * t), y0 = left_y + (down[1] * t), x1 = left_x + (down[0] * end), y1 = left_y + (down[1] * end);
        float corners[4][5] = {
            { x0, y0, 0, t, 1 }, { x0 + wide_x, y0 + wide_y, image->width, t, 1 }, { x1 + wide_x, y1 + wide_y, image->width, end, 1 }, { x1, y1, 0, end, 1 },
        };
        rdpq_load_tile(TILE0, 0, first, image->width, last);
        rdpq_triangle(&TRIFMT_TEX, corners[0], corners[1], corners[2]);
        rdpq_triangle(&TRIFMT_TEX, corners[0], corners[2], corners[3]);
        t = end;
    }
}

static void draw_picture (const void *data, const area_t *clip) {
    const picture_t *it = data;
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_filter(FILTER_BILINEAR);
    if (PhysicalAddr(it->image.buffer) % 8 == 0 && strips_can_draw(&it->image)) {
        draw_strips(it);
        return;
    }
    rdpq_tex_blit(&it->image, it->x, it->y, &(rdpq_blitparms_t) {
        .cx = it->image.width / 2, .cy = it->image.height / 2, .theta = it->angle, .filtering = true,
        .scale_x = it->w / it->image.width, .scale_y = it->h / it->image.height,
    });
}

void poster_picture (const surface_t *cover, bool stays, bool has_time, float x, float y, float w, float h, float angle) {
    const uint32_t source = sample_pixels(cover);
    const surface_t *ready = stays ? get_large(cover, source, has_time) : NULL;
    picture_t it;
    memset(&it, 0, sizeof(it));
    it.image = ready ? *ready : *cover;
    it.pixels = ready ? large.number : source;
    it.x = x;
    it.y = y;
    it.w = w;
    it.h = h;
    it.angle = angle;
    float corners[8];
    poster_turn(corners, x, y, w + 4, h + 4, angle);
    canvas_custom(poster_bounds(corners), draw_picture, &it, sizeof(it));
}
