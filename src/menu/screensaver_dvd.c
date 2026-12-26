/**
 * @file screensaver_dvd.c
 * @brief A logo that bounces around and changes color, like on DVD players
 * @ingroup menu
 */

#include <math.h>
#include <stdlib.h>

#include <libdragon.h>

#include "native_image.h"
#include "path.h"
#include "png_decoder.h"
#include "screensaver_dvd.h"
#include "screensaver_random.h"
#include "ui_components/constants.h"
#include "utils/fs.h"
#include "utils/utils.h"
#include "views/views.h"

#define NATIVE_SIDECAR      ".nimg"
#define BUILTIN_LOGO        "rom:/dvd_logo_builtin.nimg"
#define LOGO_SIZE_MAX       (1024)

#define SPEED               (120.0f)    /**< Two whole pixels per frame at 60 Hz, so that it moves evenly */
#define SPEED_VARIATION     (0.02f)
/** How far off a corner, as a part of the width, still gets bent into a hit. About one hit in two minutes. */
#define CORNER_AIM          (0.013f)
#define CORNER_SLACK        (3.0f)
#define PARTY_SECONDS       (1.5f)      /**< After a corner */
#define PARTY_COLORS        (10.0f)     /**< Per second */

/** Tints for a logo in white or gray. The others change color by themselves. */
static const color_t tints[] = {
    RGBA32(0x20, 0x80, 0xFF, 0xFF),
    RGBA32(0xFF, 0x30, 0x30, 0xFF),
    RGBA32(0xFF, 0xD0, 0x20, 0xFF),
    RGBA32(0x30, 0xE0, 0x50, 0xFF),
    RGBA32(0xFF, 0x50, 0xC0, 0xFF),
    RGBA32(0xFF, 0x80, 0x20, 0xFF),
    RGBA32(0xA0, 0x50, 0xFF, 0xFF),
    RGBA32(0x20, 0xE0, 0xE0, 0xFF),
};

static struct {
    surface_t *image;
    int left, top, width, height;       // What can be seen of the image
    bool gray;
    int tint;
    bool loading;
    bool search_done;
} logo;

static struct {
    float x, y;                         // Of the visible part, from the left and top wall
    float speed_x, speed_y;
    float max_x, max_y;
    int wall_x, wall_y;
    float party;                        // Seconds left
} motion;

static void logo_free(void) {
    if (logo.loading) {
        png_decoder_abort();
        logo.loading = false;
    }
    if (logo.image) {
        rspq_wait();
        surface_free(logo.image);
        free(logo.image);
        logo.image = NULL;
    }
}

/** Use an image as the logo. It bounces on what can be seen of it: logos often have transparent or black borders. */
static void set_logo(surface_t *image) {
    logo.image = image;
    if (!image) {
        return;
    }

    int left = image->width, right = -1, top = image->height, bottom = -1;
    int colored = 0;
    for (int y = 0; y < image->height; y++) {
        const uint16_t *row = (const uint16_t *)((const uint8_t *)image->buffer + (y * image->stride));
        for (int x = 0; x < image->width; x++) {
            if ((row[x] & 1) && row[x] != 1) {
                left = MIN(left, x);
                right = MAX(right, x);
                top = MIN(top, y);
                bottom = y;
                int r = row[x] >> 11, g = (row[x] >> 6) & 31, b = (row[x] >> 1) & 31;
                colored += (MAX(r, MAX(g, b)) - MIN(r, MIN(g, b))) > 4 ? 1 : -1;
            }
        }
    }
    bool visible = right >= 0;
    logo.left = visible ? left : 0;
    logo.top = visible ? top : 0;
    logo.width = MIN(visible ? right - left + 1 : image->width, display_get_width());
    logo.height = MIN(visible ? bottom - top + 1 : image->height, display_get_height());
    logo.gray = colored <= 0;
}

static void load_builtin_logo(void) {
    set_logo(native_image_load_rgba16_file(BUILTIN_LOGO, LOGO_SIZE_MAX, LOGO_SIZE_MAX));
}

static void logo_callback(png_err_t err, surface_t *image, void *data) {
    (void)data;
    logo.loading = false;
    if (err == PNG_OK) {
        set_logo(image);
        return;
    }
    if (image) {
        surface_free(image);
        free(image);
    }
    load_builtin_logo();
}

void screensaver_dvd_logo_try_load(menu_t *menu) {
    if (logo.loading || logo.image || logo.search_done || png_decoder_is_busy()) {
        return;
    }
    logo.search_done = true;

    char *file = menu->runtime_screensaver_logo_file ? menu->runtime_screensaver_logo_file : menu->settings.screensaver_logo_file;
    if (file && file[0] != '\0') {
        path_t *path = path_init(menu->storage_prefix, file);
        if (file_exists(path_get(path))) {
            set_logo(native_image_load_sidecar_rgba16(path_get(path), NATIVE_SIDECAR, LOGO_SIZE_MAX, LOGO_SIZE_MAX));
            logo.loading = !logo.image
                && png_decoder_start(path_get(path), LOGO_SIZE_MAX, LOGO_SIZE_MAX, logo_callback, NULL) == PNG_OK;
        }
        path_free(path);
    }
    if (!logo.loading && !logo.image) {
        load_builtin_logo();
    }
}

void screensaver_dvd_logo_reload(menu_t *menu) {
    uint64_t start_us = get_ticks_us();
    logo_free();
    logo.search_done = false;
    screensaver_dvd_logo_try_load(menu);
    browser_playlist_perf_note_screensaver_logo_reload((uint32_t)((get_ticks_us() - start_us) / 1000ULL));
}

void screensaver_dvd_deinit(void) {
    logo_free();
}

/** Trade red, green and blue. That gives another color, but keeps the light and dark parts of a logo with several. */
static void change_color(void) {
    logo.tint = (logo.tint + 1 + random_int(sizeof(tints) / sizeof(tints[0]) - 1)) % (sizeof(tints) / sizeof(tints[0]));
    if (logo.gray) {
        return;
    }
    rspq_wait();
    bool rotate = random_int(3) > 0;
    int swap = random_int(3);
    for (int y = logo.top; y < logo.top + logo.height; y++) {
        uint16_t *row = (uint16_t *)((uint8_t *)logo.image->buffer + (y * logo.image->stride)) + logo.left;
        for (int x = 0; x < logo.width; x++) {
            int c = row[x];
            int r = c >> 11, g = (c >> 6) & 31, b = (c >> 1) & 31;
            if (rotate) {
                c = (g << 11) | (b << 6) | (r << 1) | (c & 1);
            } else if (swap == 0) {
                c = (g << 11) | (r << 6) | (b << 1) | (c & 1);
            } else if (swap == 1) {
                c = (b << 11) | (g << 6) | (r << 1) | (c & 1);
            } else {
                c = (r << 11) | (b << 6) | (g << 1) | (c & 1);
            }
            row[x] = c;
        }
        data_cache_hit_writeback(row, logo.width * sizeof(uint16_t));
    }
}

static bool hits_wall(float position, float speed, float max, float slack) {
    return speed > 0.0f ? position >= max - slack : position <= slack;
}

/** Pick a slightly different angle at a side wall, or the path always repeats. Near misses of a corner become hits. */
static void vary_angle(void) {
    float speed = SPEED * random_float(1.0f - SPEED_VARIATION, 1.0f + SPEED_VARIATION);
    if (motion.max_x > 0.0f && motion.max_y > 0.0f) {
        // Distance to travel up or down until the other side, and the nearest one that ends in a corner
        float travel = motion.max_x * speed / SPEED;
        float to_edge = motion.speed_y > 0.0f ? motion.max_y - motion.y : motion.y;
        float to_corner = to_edge + (fmaxf(0.0f, roundf((travel - to_edge) / motion.max_y)) * motion.max_y);
        if (fabsf(travel - to_corner) < motion.max_x * CORNER_AIM) {
            speed = to_corner * SPEED / motion.max_x;
        }
    }
    motion.speed_y = copysignf(speed, motion.speed_y);
}

static void move(float dt) {
    motion.x += motion.speed_x * dt;
    motion.y += motion.speed_y * dt;

    bool side = hits_wall(motion.x, motion.speed_x, motion.max_x, 0.0f);
    bool end = hits_wall(motion.y, motion.speed_y, motion.max_y, 0.0f);
    if (side) {
        end = hits_wall(motion.y, motion.speed_y, motion.max_y, CORNER_SLACK);
    } else if (end) {
        side = hits_wall(motion.x, motion.speed_x, motion.max_x, CORNER_SLACK);
    }
    if (end) {
        motion.y = motion.speed_y > 0.0f ? motion.max_y : 0.0f;
        motion.speed_y = -motion.speed_y;
    }
    if (side) {
        motion.x = motion.speed_x > 0.0f ? motion.max_x : 0.0f;
        motion.speed_x = -motion.speed_x;
        vary_angle();
    }

    float party = motion.party;
    motion.party = side && end ? PARTY_SECONDS : fmaxf(0.0f, party - dt);
    if (side || end || (int)(party * PARTY_COLORS) != (int)(motion.party * PARTY_COLORS)) {
        change_color();
    }
}

void screensaver_dvd_start(const menu_t *menu) {
    motion.wall_x = menu->settings.screensaver_crt_border ? OVERSCAN_WIDTH : 0;
    motion.wall_y = menu->settings.screensaver_crt_border ? OVERSCAN_HEIGHT : 0;
    motion.max_x = 0.0f; // The logo may still be loading
    motion.party = 0.0f;
}

static void start_motion(void) {
    motion.max_x = MAX(1, (int)display_get_width() - (2 * motion.wall_x) - logo.width);
    motion.max_y = MAX(1, (int)display_get_height() - (2 * motion.wall_y) - logo.height);
    motion.x = random_float(0.0f, motion.max_x);
    motion.y = random_float(0.0f, motion.max_y);
    motion.speed_x = random_int(2) ? SPEED : -SPEED;
    motion.speed_y = random_int(2) ? SPEED : -SPEED;
    change_color();
}

void screensaver_dvd_draw(surface_t *display, float dt) {
    rdpq_attach_clear(display, NULL);
    if (logo.image) {
        if (motion.max_x == 0.0f) {
            start_motion();
        } else {
            move(dt);
        }
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
        rdpq_mode_alphacompare(1);
        rdpq_set_prim_color(logo.gray ? tints[logo.tint] : RGBA32(0xFF, 0xFF, 0xFF, 0xFF));
        rdpq_tex_blit(logo.image, motion.wall_x + (int)roundf(motion.x), motion.wall_y + (int)roundf(motion.y), &(rdpq_blitparms_t){
            .s0 = logo.left,
            .t0 = logo.top,
            .width = logo.width,
            .height = logo.height,
        });
    }
    rdpq_detach_show();
}
