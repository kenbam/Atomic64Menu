/**
 * @file look_atomic.c
 * @brief Atomic: a see-through console with its circuit board. The plastic takes the color of the selected game.
 * @ingroup menu
 *
 * The shell is one picture with 256 shades. The trays of a page are drawn into a copy of it, which all has the same palette.
 * So a new color only takes a new palette, and the shell can melt from one color into the next with a step in every second frame.
 */

#include <malloc.h>
#include <math.h>
#include <string.h>

#include "../canvas.h"
#include "../player_tile.h"
#include "../strips.h"
#include "../ui_components/constants.h"
#include "look_draw.h"
#include "look_hue.h"
#include "look_labels.h"
#include "utils/memory.h"
#include "utils/utils.h"

enum { BODY, BIG, HUGE };
enum { QUIET = STL_DARK + 1, COLORS };
enum { SHELL, PARTS, CARTRIDGE, GLOW };

#define STRIP           (16)
#define CHUNK_WIDTH     (128)           // What fits in the texture memory at once
#define CHUNK_LINES     (16)            // Of the picture. The screen has twice as many.
#define MELT_RATE       (8.0f)          // Half of the way after 3.7 / 8 seconds, 90% after 6.7 / 8
#define MELT_WAIT       (0.20f)         // Until the color follows. Each step draws the whole screen, and a new page needs the time.
#define MELT_TAB_SECONDS (1.5f)         // The first color after another tab opened has arrived
#define MELT_WAIT_MAX   (0.30f)         // Until the color follows, even if the page of the game is still being read
#define RUN_WAIT        (0.50f)         // Faster steps than this are running through the games
#define SHINE_WIDTH     (120.0f)
#define SHINE_SPEED     (420.0f)
#define SHINE_EVERY     (9.0f)
#define LIGHTS          (6)             // The brightest one
#define PALETTES        (24)
#define TRAYS_MAX       (4)
#define KEEP_FREE       (256 * 1024)    // For the rest of the menu
#define KEEP_PIECE      (32 * 1024)
#define TRAY_RADIUS     (14)

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(0, 0, 0, 255);
static const color_t gold = RGBA32(216, 160, 30, 255), smoke = RGBA32(74, 78, 88, 255), paper = RGBA32(240, 238, 232, 255);

typedef enum { PLASTIC, WINDOW, DARK } glass_t;
/** How bright the shell is behind it: a part of the brightness, and what is added */
static const struct { uint8_t part, more; } glasses[] = { { 255, 0 }, { 148, 0 }, { 51, 14 } };

typedef struct {
    area_t area;                // At even lines
    uint8_t radius, glass;
} tray_t;

/** From the top down. */
enum { TABS_AND_PAGE = LOOK_SCREENS, SHELVES_ALONE, NOTHING, LAYOUTS };      // After look_screen_t
static const tray_t trays[LAYOUTS][TRAYS_MAX] = {
    [LOOK_PLAIN] = { { { 26, 20, 614, 404 }, 14, DARK } },
    [TABS_AND_PAGE] = { { { 30, 22, 574, 46 }, 12, DARK }, { { 26, 46, 614, 404 }, 14, DARK } },
    [LOOK_LIST] = { { { 30, 22, 574, 46 }, 12, DARK }, { { 422, 52, 614, 248 }, 14, WINDOW }, { { 26, 52, 408, 424 }, 14, DARK }, { { 422, 264, 614, 424 }, 14, DARK } },
    [LOOK_DISCOVER] = { { { 30, 22, 574, 46 }, 12, DARK }, { { 26, 52, 614, 206 }, 14, WINDOW }, { { 26, 214, 614, 368 }, 14, WINDOW }, { { 26, 376, 614, 424 }, 14, DARK } },
    [SHELVES_ALONE] = { { { 26, 52, 614, 206 }, 14, WINDOW }, { { 26, 214, 614, 368 }, 14, WINDOW }, { { 26, 376, 614, 424 }, 14, DARK } },
    [LOOK_GRID] = { { { 30, 22, 574, 46 }, 12, DARK }, { { 26, 52, 614, 424 }, 14, WINDOW } },
    [LOOK_GAME] = { { { 26, 52, 290, 424 }, 14, WINDOW }, { { 304, 52, 614, 424 }, 14, DARK } },
};

/** The rows, see look_atomic.list */
static const area_t list_area = { 34, 58, 400, 418 };

static struct {
    color_t color, to, wanted;
    look_hue_t at, speed;       // Of the color
    look_hue_t lead, lead_speed;
    bool melts, is_between;
    float pace;                 // 1 is full speed
    uint32_t game;              // Hash of its name
    float game_for;             // Seconds since it is selected
    bool runs;                  // One runs through the games
    float shine;                // Where it is, and how long until the next one if negative
    bool started;
} shell;

static int page = NOTHING;          // Of the last plain screen
static int drawn;
static bool has_page, has_tabs;
static float look_time, bar_y, knob_y;
static spring_t lamp;

/* The shell */

static color_t shade (color_t base, float v) {
    const float middle = 150 / 255.0f;
    color_t deep = RGBA32(base.r / 16, base.g / 16, base.b / 13, 255);
    return v < middle ? look_mix(deep, base, v / middle) : look_mix(base, white, fminf(1.0f, (v - middle) * 2.1f));
}

static uint16_t *pool = NULL;       // The colors of the palettes
static struct { uint32_t key, used; } palettes[PALETTES];

/** All shades of a color. They are kept, because a color is used for many strips and frames. */
static uint16_t *get_palette (color_t base, int light) {
    static uint32_t uses = 0;
    if (!pool) {
        pool = malloc_uncached_aligned(16, PALETTES * 256 * sizeof(uint16_t));
        if (!pool) {
            return NULL;
        }
    }
    uint32_t key = (color_to_packed32(base) & 0xFFFFFF00) | light | 0x80;
    int oldest = 0;
    for (int i = 0; i < PALETTES; i++) {
        if (palettes[i].key == key) {
            palettes[i].used = ++uses;
            return &pool[i * 256];
        }
        oldest = palettes[i].used < palettes[oldest].used ? i : oldest;
    }
    palettes[oldest].key = key;
    palettes[oldest].used = ++uses;
    uint16_t *palette = &pool[oldest * 256];
    // In 1/65536, with the same result as shade()
    const float more = light * 0.055f;
    const int step = (1.0f + more) * 65536 / 255, middle = 150 * 65536 / 255;
    int v = more * 0.25f * 65536;
    const color_t deep = shade(base, 0.0f);
    for (int i = 0; i < 256; i++, v += step) {
        bool lit = v > middle;
        color_t from = lit ? base : deep, to = lit ? white : base;
        int t = lit ? MIN(256, ((v - middle) * 34) >> 12) : (v * 435) >> 16;
        int red = from.r + (((to.r - from.r) * t) >> 8), green = from.g + (((to.g - from.g) * t) >> 8), blue = from.b + (((to.b - from.b) * t) >> 8);
        palette[i] = ((red >> 3) << 11) | ((green >> 3) << 6) | ((blue >> 3) << 1) | 1;
    }
    return palette;
}

typedef struct {
    color_t color;
    uint8_t layout, light;
    uint8_t unused[2];
} strip_t;

/** How far the edge is from the side, this far from the upper or lower end. */
static int round_edge (int radius, float line) {
    float up = radius - line;
    return up <= 0.0f ? 0 : lroundf(radius - sqrtf((radius * radius) - (up * up)));
}

static void set_picture (const surface_t *image, tex_format_t format) {
    rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), format, image->stride, image->height);
    rdpq_set_tile(TILE0, format, 0, CHUNK_WIDTH, NULL);
}

/** A part of the picture, each line `scale` times. Wide chunks, because each line of a rectangle takes the RDP as long as many pixels. */
static void draw_pane (area_t a, int scale) {
    const int lines = CHUNK_LINES * scale;
    for (int y = a.y0, below; y < a.y1; y = below) {
        int t = y / lines * CHUNK_LINES;
        below = MIN(a.y1, (y / lines + 1) * lines);
        for (int x = a.x0, next; x < a.x1; x = next) {
            int s = x / CHUNK_WIDTH * CHUNK_WIDTH;
            next = MIN(a.x1, s + CHUNK_WIDTH);
            rdpq_load_tile(TILE0, s, t, s + CHUNK_WIDTH, t + CHUNK_LINES);
            if (below - y == 1) {
                rdpq_texture_rectangle(TILE0, x, y, next, below, x, y / scale);     // Half a line is outside of the tile
            } else {
                rdpq_texture_rectangle_scaled(TILE0, x, y, next, below, x, (float)y / scale, next, (float)below / scale);
            }
        }
    }
}

/** A part of the picture with parts. Its corners keep their size when the rest is stretched. */
typedef struct {
    int16_t s, t, w, h, corner_s, corner_t;
} part_t;
static const part_t frame = { 0, 0, 48, 48, 16, 16 }, gel = { 0, 48, 64, 24, 14, 0 }, knob = { 0, 72, 24, 24, 0, 0 }, screw = { 24, 72, 20, 20, 0, 0 };
static const part_t star = { 44, 72, 20, 20, 0, 0 }, ring = { 0, 96, 32, 32, 12, 12 }, led = { 32, 96, 16, 16, 0, 0 };

static void set_part (const surface_t *image, const part_t *p, color_t dark, color_t light) {
    rdpq_mode_begin();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (TEX0, 0, PRIM, 0)));
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_alphacompare(1);      // Otherwise the empty corners aren't see-through in the picture of a row
        rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_end();
    rdpq_set_prim_color(light);
    rdpq_set_env_color(dark);
    const tex_format_t format = surface_get_format(image);
    rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), format, TEX_FORMAT_BYTES2PIX(format, image->stride), image->height);
    rdpq_set_tile(TILE0, format, 0, (TEX_FORMAT_PIX2BYTES(format, p->w) + 7) & ~7, NULL);
}

/** The edge of a tray. A blended pixel takes the RDP five times as long as others, so what is soft is in the picture with the trays. */
enum { RIM = 1, SHADOW = 2 };

/** The palette and the picture are already set. `scale` is how many lines are one in the target. */
static void draw_edge (const area_t *a, int parts, bool is_raised, int scale) {
    const int w = a->x1 - a->x0, h = a->y1 - a->y0, corner = MIN(16, h / 2), rim = 4, soft = (corner * 3 / 4) & ~1;
    const float size = 16.0f / corner;
    // From the upper left corner. What is negative is from the other side.
    const struct { int8_t part, x0, y0, x1, y1; } pieces[] = {
        { RIM, 0, 0, corner, corner }, { RIM, -corner, 0, 0, corner }, { RIM, corner, 0, -corner, rim }, { SHADOW, corner, rim, -corner, soft },
        { SHADOW, 0, corner, soft, -corner }, { SHADOW, -soft, corner, 0, -corner },
        { RIM, 0, -corner, corner, 0 }, { RIM, -corner, -corner, 0, 0 }, { RIM, corner, -rim, -corner, 0 }, { SHADOW, corner, -soft, -corner, -rim },
    };
    int loaded = -1;
    for (int i = 0; i < (int)(sizeof(pieces) / sizeof(pieces[0])); i++) {
        const int band = i < 4 ? 0 : i < 6 ? 16 : 32;
        if (!(pieces[i].part & parts)) {
            continue;
        }
        if (loaded != band) {
            loaded = band;
            int from = is_raised ? 32 - band : band;
            rdpq_load_tile(TILE0, 0, from, frame.w, from + 16);
        }
        int x0 = pieces[i].x0, y0 = pieces[i].y0, x1 = pieces[i].x1, y1 = pieces[i].y1;
        float s0 = x0 < 0 ? 48 + (x0 * size) : x0 * size, s1 = x1 <= 0 ? 48 + (x1 * size) : x1 * size;
        float t0 = y0 < 0 ? 48 + (y0 * size) : y0 * size, t1 = y1 <= 0 ? 48 + (y1 * size) : y1 * size;
        x0 += x0 < 0 ? w : 0;
        x1 += x1 <= 0 ? w : 0;
        y0 += y0 < 0 ? h : 0;
        y1 += y1 <= 0 ? h : 0;
        rdpq_texture_rectangle_scaled(TILE0, a->x0 + x0, (a->y0 + y0) / scale, a->x0 + x1, (a->y0 + y1) / scale, s0, is_raised ? 48 - t0 : t0, s1, is_raised ? 48 - t1 : t1);
    }
}

static void draw_frame (const void *data, const area_t *clip) {
    const struct { area_t area; uint8_t parts, is_raised; } *it = data;
    const surface_t *image = look_image_get(PARTS);
    if (image) {
        set_part(image, &frame, black, white);
        draw_edge(&it->area, it->parts, it->is_raised, 1);
    }
}

/** The picture with the trays of a page */
static struct {
    surface_t image;
    int layout;
    rspq_block_t *whole;        // Draws all of it
    rspq_block_t *list;         // What is behind the rows of a list
    rspq_block_t *trays[LAYOUTS];       // Make the picture for a page
} baked;

static void free_baked (void) {
    if (baked.whole) {
        rspq_block_free(baked.whole);
        rspq_block_free(baked.list);
    }
    for (int i = 0; i < LAYOUTS; i++) {
        if (baked.trays[i]) {
            rspq_block_free(baked.trays[i]);
        }
    }
    if (baked.image.buffer) {
        free_uncached(baked.image.buffer);
    }
    memset(&baked, 0, sizeof(baked));
    if (pool) {
        free_uncached(pool);
    }
    pool = NULL;
    memset(palettes, 0, sizeof(palettes));
}

static void bake_pane (glass_t glass, int x0, int y0, int x1, int y1) {
    int part = glasses[glass].part, more = glasses[glass].more;
    rdpq_set_prim_color(RGBA32(part, part, part, 255));
    rdpq_set_env_color(RGBA32(more, more, more, 255));
    draw_pane((area_t) { x0, y0 / 2, x1, y1 / 2 }, 1);
}

/** Fills baked.image with the shell and the trays of this page. */
static void draw_trays (const surface_t *image, int layout) {
    static const uint8_t corner[] = { 0, 2, 4, 8, TRAY_RADIUS };     // The light on the edge covers the steps.
    rdpq_mode_begin();
        rdpq_set_mode_standard();       // Copying into 8 bits leaves out every second pixel.
        rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, ENV), (0, 0, 0, 1)));
        rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_mode_end();
    set_picture(image, FMT_I8);
    bake_pane(PLASTIC, 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    for (const tray_t *tray = trays[layout]; tray < &trays[layout][TRAYS_MAX] && tray->radius; tray++) {
        const area_t a = tray->area;
        for (int i = 0; i < 4; i++) {
            int from = corner[i], to = MIN(corner[i + 1], tray->radius);
            int edge = round_edge(tray->radius, (from + to) / 2.0f);
            bake_pane(tray->glass, a.x0 + edge, a.y0 + from, a.x1 - edge, a.y0 + to);
            bake_pane(tray->glass, a.x0 + edge, a.y1 - to, a.x1 - edge, a.y1 - from);
        }
        bake_pane(tray->glass, a.x0, a.y0 + tray->radius, a.x1, a.y1 - tray->radius);
    }
    if (look_image_get(PARTS)) {
        set_part(look_image_get(PARTS), &frame, black, white);
        for (const tray_t *tray = trays[layout]; tray < &trays[layout][TRAYS_MAX] && tray->radius; tray++) {
            draw_edge(&tray->area, SHADOW, false, 2);
        }
    }
}

/** The rest of the menu needs no large piece. After a manual the memory can be in pieces for a long time. */
static bool has_room (size_t bytes) {
    return (bytes == 0 || memory_is_free(bytes)) && memory_is_free_in_pieces(KEEP_FREE + bytes, KEEP_PIECE);
}

static void bake (int layout) {
    const surface_t *image = look_image_get(SHELL);
    if (!image || (baked.image.buffer && baked.layout == layout)) {
        return;
    }
    if (!baked.image.buffer) {
        const size_t bytes = image->width * image->height;
        void *pixels = has_room(bytes) ? malloc_uncached_aligned(64, bytes) : NULL;
        if (!pixels) {
            return;
        }
        baked.image = surface_make(pixels, FMT_CI8, image->width, image->height, image->width);
        rspq_block_begin();
            set_picture(&baked.image, FMT_CI8);
            draw_pane((area_t) { 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT }, 2);
        baked.whole = rspq_block_end();
        rspq_block_begin();
            set_picture(&baked.image, FMT_CI8);
            draw_pane(list_area, 2);
        baked.list = rspq_block_end();
        canvas_forget();        // Until now it was drawn in one color.
    }
    baked.layout = layout;
    if (!baked.trays[layout] && has_room(0)) {
        // Directly in the queue, which is short, it would wait for the RDP.
        rspq_block_begin();
        draw_trays(image, layout);
        baked.trays[layout] = rspq_block_end();
    }
    rdpq_attach(&baked.image, NULL);
    if (baked.trays[layout]) {
        rspq_block_run(baked.trays[layout]);
    } else {
        draw_trays(image, layout);
    }
    rdpq_detach();
}

/** Up to the middle as shade(), and brighter parts go on like that. */
static color_t shade_evenly (color_t base, float v) {
    const color_t deep = shade(base, 0.0f);
    const float t = v * 255 / 150;
    #define CHANNEL(c) (uint8_t)fminf(255.0f, deep.c + ((base.c - deep.c) * t))
    return RGBA32(CHANNEL(r), CHANNEL(g), CHANNEL(b), 255);
    #undef CHANNEL
}

static void draw_directly (const strip_t *strip, glass_t glass, area_t area, const area_t *clip) {
    if (!area_intersect(&area, clip)) {
        return;
    }
    const float light = (1.0f + (strip->light * 0.055f)) / 255;
    rdpq_set_env_color(shade_evenly(strip->color, glasses[glass].more * light));
    rdpq_set_prim_color(shade_evenly(strip->color, (glasses[glass].more + glasses[glass].part) * light));
    draw_pane(area, 2);
}

static void draw_strip (const void *data, const area_t *clip) {
    const strip_t *strip = data;
    uint16_t *palette = baked.image.buffer ? get_palette(strip->color, strip->light) : NULL;
    const surface_t *image = look_image_get(SHELL);
    if (!palette && image) {
        // Slower, and without the soft edges of the trays
        rdpq_mode_begin();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, 1)));
            rdpq_mode_dithering(DITHER_NONE_NONE);
        rdpq_mode_end();
        set_picture(image, FMT_I8);
        draw_directly(strip, PLASTIC, (area_t) { 0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT }, clip);
        for (const tray_t *tray = trays[strip->layout]; tray < &trays[strip->layout][TRAYS_MAX] && tray->radius; tray++) {
            draw_directly(strip, tray->glass, tray->area, clip);
        }
        return;
    }
    if (!palette) {
        color_t color = shade(strip->color, 0.34f);
        rdpq_set_mode_fill(color);
        look_fill(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, color, clip);
        for (const tray_t *tray = trays[strip->layout]; tray < &trays[strip->layout][TRAYS_MAX] && tray->radius; tray++) {
            look_fill(tray->area.x0, tray->area.y0, tray->area.x1, tray->area.y1, shade(strip->color, tray->glass == DARK ? 0.10f : 0.18f), clip);
        }
        return;
    }
    rdpq_mode_begin();
        canvas_set_copy_mode(clip, false);      // Four pixels in a clock
        rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_mode_end();
    rdpq_tex_upload_tlut(palette, 0, 256);
    if (clip->x0 == 0 && clip->y0 == 0 && clip->x1 == DISPLAY_WIDTH && clip->y1 == DISPLAY_HEIGHT) {
        rspq_block_run(baked.whole);
        rdpq_sync_pipe();       // Back to the own buffer, like in draw_whole of the canvas
    } else if (memcmp(clip, &list_area, sizeof(list_area)) == 0) {
        rspq_block_run(baked.list);     // In each frame while the list scrolls
        rdpq_sync_pipe();
    } else {
        set_picture(&baked.image, FMT_CI8);
        draw_pane(*clip, 2);
        rdpq_sync_pipe();       // See canvas_set_copy_mode()
    }
}

static void add_strip (int layout, int x0, int x1, int y0, int y1, int light) {
    strip_t strip;
    memset(&strip, 0, sizeof(strip));
    strip.color = shell.color;
    strip.layout = layout;
    strip.light = light;
    canvas_custom((area_t) { x0, y0, x1, y1 }, draw_strip, &strip, sizeof(strip));
}

static void draw_shell (int layout) {
    drawn = layout;
    bake(layout);
    add_strip(layout, 0, DISPLAY_WIDTH, 0, DISPLAY_HEIGHT, 0);
    if (shell.shine <= 0.0f) {
        return;
    }
    for (int x = 0; x < DISPLAY_WIDTH; x += STRIP) {
        float t = 1.0f - (fabsf(x + (STRIP / 2) - shell.shine + (SHINE_WIDTH / 2)) / (SHINE_WIDTH / 2));
        int light = t > 0.0f ? lroundf(t * t * (3.0f - (2.0f * t)) * LIGHTS / 2) : 0;
        int done = 0;
        for (const tray_t *tray = trays[layout]; light > 0 && tray < &trays[layout][TRAYS_MAX] && tray->radius; tray++) {
            // The light only falls on the plastic. What is on the trays would be drawn again too.
            const area_t a = tray->area;
            if (x + STRIP > a.x0 && x < a.x1) {
                add_strip(layout, x, x + STRIP, done, a.y0, light);
                if (x < a.x0 || x + STRIP > a.x1) {
                    add_strip(layout, x < a.x0 ? x : a.x1, x < a.x0 ? a.x0 : x + STRIP, a.y0, a.y1, light);
                }
                done = a.y1;
            }
        }
        if (light > 0) {
            add_strip(layout, x, x + STRIP, done, DISPLAY_HEIGHT, light);
        }
    }
}

static bool is_same (color_t a, color_t b) {
    return color_to_packed32(a) == color_to_packed32(b);
}

static void follow (float *at, float *speed, float target) {
    for (float time = look_dt * shell.pace; time > 0.0f; time -= 0.01f) {
        float dt = fminf(time, 0.01f);
        *speed += (((target - *at) * MELT_RATE * MELT_RATE) - (*speed * 2.0f * MELT_RATE)) * dt;
        *at += *speed * dt;
    }
}

/** A step to the color of the game. A new one in between only bends the way. */
static void melt (void) {
    // It comes to rest while there is other work: each step draws the whole screen.
    bool rests = shell.game_for < (shell.runs ? RUN_WAIT : look_is_busy() ? MELT_WAIT_MAX : MELT_WAIT);
    if (!rests && !is_same(shell.wanted, shell.to)) {
        shell.to = shell.wanted;
        shell.melts = true;
    }
    shell.pace += ((rests ? 0.0f : 1.0f) - shell.pace) * fminf(1.0f, look_dt * 16.0f);
    if (rests && look_tab_for < MELT_WAIT) {
        shell.pace = 0.0f;      // Nobody sees that it stops at once while the whole page is new
    }
    if (!shell.melts || (rests && shell.pace < 0.05f)) {
        return;
    }
    if (shell.at.chroma < LOOK_HUE_GRAY) {
        shell.at.hue = shell.lead.hue = look_hue_from(shell.to).hue;
    }
    // The color follows one that follows the wanted one, which makes it soft at both ends.
    const look_hue_t to = look_hue_near(look_hue_from(shell.to), shell.at);
    follow(&shell.lead.lightness, &shell.lead_speed.lightness, to.lightness);
    follow(&shell.lead.chroma, &shell.lead_speed.chroma, to.chroma);
    follow(&shell.lead.hue, &shell.lead_speed.hue, to.hue);
    follow(&shell.at.lightness, &shell.speed.lightness, shell.lead.lightness);
    follow(&shell.at.chroma, &shell.speed.chroma, shell.lead.chroma);
    follow(&shell.at.hue, &shell.speed.hue, shell.lead.hue);
    // In the frames between, the canvas copies the last one, which takes half as long. A list that stands has the time without that.
    shell.is_between = !shell.is_between && (drawn != LOOK_LIST || look_tab_for < MELT_TAB_SECONDS);
    if (!shell.is_between) {
        shell.color = look_hue_to_color(shell.at);
    }
    float left = fabsf(to.lightness - shell.at.lightness) + fabsf(to.chroma - shell.at.chroma) + (fabsf(to.hue - shell.at.hue) * to.chroma);
    if (left < 0.006f) {
        shell.color = shell.to;
        shell.at = to;
        shell.melts = false;
        shell.lead = shell.at;
        shell.speed = shell.lead_speed = (look_hue_t) { 0 };
        lamp.speed += 14.0f;
    }
}

/** Where the light and the color are now. */
static void move_colors (void) {
    if (!shell.started) {
        // A new console is still switched off.
        shell.started = true;
        shell.color = shell.to = shell.wanted = smoke;
        shell.at = look_hue_from(smoke);
        shell.shine = -3.0f;
    }
    shell.game_for += look_dt;
    melt();
    if (shell.melts) {
        shell.shine = -SHINE_EVERY;
    } else if (shell.shine > 0.0f) {
        shell.shine += look_dt * SHINE_SPEED;
        shell.shine = shell.shine > DISPLAY_WIDTH + SHINE_WIDTH ? -SHINE_EVERY : shell.shine;
    } else {
        shell.shine = shell.shine + look_dt >= 0.0f ? 0.001f : shell.shine + look_dt;
    }
}

/** The plastic of games without a cover, and of folders: the colors one could buy. */
static color_t pick_color (int game, const char *name, color_t color) {
    static const color_t sold[] = {
        { 0, 140, 92, 255 }, { 0, 146, 206, 255 }, { 116, 56, 168, 255 }, { 236, 104, 16, 255 }, { 74, 78, 88, 255 }, { 218, 38, 70, 255 },
    };
    if (strstr(name, "Zelda")) {
        return gold;
    }
    return look_has_cover_color(game) ? color : sold[look_hash(name) % (sizeof(sold) / sizeof(sold[0]))];
}

static void note_game (uint32_t game) {
    if (game != shell.game) {
        shell.game = game;
        shell.runs = shell.game_for < RUN_WAIT;
        shell.game_for = 0.0f;
    }
}

static void want_color (const look_art_t *art) {
    note_game(look_hash(art->name));
    if (is_same(art->color, RGBA32(96, 100, 116, 255))) {
        // Its cover is still being read. The color of the last game isn't wanted any more.
        shell.wanted = shell.to;
        return;
    }
    shell.wanted = pick_color(art->game, art->name, art->color);
}

/* Parts on the shell */

typedef struct {
    area_t area;
    part_t part;
    color_t dark, light;        // The alpha of the light is for everything
    int16_t corner;             // Its size on the screen
    bool is_hollow;
} piece_t;

static void draw_part (const void *data, const area_t *clip) {
    const piece_t *it = data;
    const area_t *a = &it->area;
    const part_t *p = &it->part;
    const surface_t *image = look_image_get(PARTS);
    if (!image) {
        if (!it->is_hollow) {
            color_t color = look_mix(it->dark, it->light, 0.7f);
            rdpq_set_mode_fill(color);
            look_fill(a->x0, a->y0, a->x1, a->y1, color, clip);
        }
        return;
    }
    set_part(image, p, it->dark, it->light);
    const int cx = p->corner_s ? it->corner : 0, cy = p->corner_t ? it->corner : 0;
    const int x[] = { a->x0, a->x0 + cx, a->x1 - cx, a->x1 }, y[] = { a->y0, a->y0 + cy, a->y1 - cy, a->y1 };
    const int s[] = { 0, p->corner_s, p->w - p->corner_s, p->w }, t[] = { 0, p->corner_t, p->h - p->corner_t, p->h };
    for (int row = 0; row < 3; row++) {
        int height = t[row + 1] - t[row];
        bool is_loaded = false;
        for (int column = 0; column < 3 && height && y[row] < clip->y1 && y[row + 1] > clip->y0; column++) {
            bool is_seen = x[column] < x[column + 1] && x[column] < clip->x1 && x[column + 1] > clip->x0;
            if (!is_seen || (it->is_hollow && row == 1 && column == 1)) {
                continue;
            }
            if (!is_loaded) {
                rdpq_load_tile(TILE0, p->s, p->t + t[row], p->s + p->w, p->t + t[row] + height);
                is_loaded = true;
            }
            rdpq_texture_rectangle_scaled(TILE0, x[column], y[row], x[column + 1], y[row + 1],
                p->s + s[column], p->t + t[row], p->s + s[column + 1], p->t + t[row + 1]);
        }
    }
}

static void add_part (const part_t *part, area_t area, int corner, color_t dark, color_t light) {
    piece_t it;
    memset(&it, 0, sizeof(it));
    it.area = area;
    it.part = *part;
    it.dark = dark;
    it.light = light;
    it.corner = MIN(corner, MIN(area.x1 - area.x0, area.y1 - area.y0) / 2);
    it.is_hollow = part == &frame || part == &ring;
    canvas_custom(area, draw_part, &it, sizeof(it));
}

typedef struct {
    area_t area;
    uint8_t parts, is_raised, unused[2];
} edge_t;

static void add_frame (area_t area, bool is_raised) {
    edge_t it;
    memset(&it, 0, sizeof(it));
    it.area = area;
    it.parts = RIM | (is_raised || !baked.image.buffer ? SHADOW : 0);
    it.is_raised = is_raised;
    // Without the middle, where nothing is drawn, names could be drawn alone. But all of them change together anyway.
    canvas_custom(area, draw_frame, &it, sizeof(it));
}

static void add_gel (area_t area, color_t dark, color_t light) {
    add_part(&gel, area, (area.y1 - area.y0) * 7 / 12, dark, light);
}

static void add_screw (float x, float y) {
    add_part(&screw, look_area(x - 9, y - 9, 18, 18), 0, black, RGBA32(216, 216, 226, 255));
}

typedef struct {
    area_t area;
} contacts_t;

/** The end of the board that goes into the slot. */
static void draw_contacts (const void *data, const area_t *clip) {
    const area_t *a = &((const contacts_t *)data)->area;
    const color_t board = RGBA32(12, 12, 14, 255);
    rdpq_set_mode_fill(board);
    look_fill(a->x0, a->y0, a->x1, a->y1, board, clip);
    const struct { int x, y0, y1, width; color_t color; } lines[] = {
        { 2, 2, 0, 8, RGBA32(204, 146, 34, 255) }, { 2, 2, 0, 2, RGBA32(255, 224, 128, 255) }, { 8, 2, 0, 2, RGBA32(128, 82, 14, 255) }, { 2, 2, 4, 8, RGBA32(255, 236, 160, 255) },
    };
    for (int i = 0; i < 4; i++) {
        for (int x = a->x0; x + 12 <= a->x1; x += 12) {
            look_fill(x + lines[i].x, a->y0 + lines[i].y0, x + lines[i].x + lines[i].width, lines[i].y1 ? a->y0 + lines[i].y1 : a->y1, lines[i].color, clip);
        }
    }
}

static void add_contacts (int x0, int y0, int count, int height) {
    contacts_t it = { { x0, y0, x0 + (count * 12), y0 + height } };
    canvas_custom(it.area, draw_contacts, &it, sizeof(it));
}

/** A row of slots to let the warm air out */
static void draw_vents (const void *data, const area_t *clip) {
    const area_t *a = data;
    static const struct { int x0, y0, x1, y1; color_t color; } parts[] = {
        { 2, 0, 22, 6, RGBA32(6, 5, 8, 255) }, { 0, 1, 24, 5, RGBA32(6, 5, 8, 255) }, { 2, 6, 22, 7, RGBA32(190, 190, 200, 255) },
    };
    rdpq_set_mode_fill(parts[0].color);
    for (int i = 0; i < 3; i++) {
        for (int x = a->x0; x + 24 <= a->x1; x += 29) {
            look_fill(x + parts[i].x0, a->y0 + parts[i].y0, x + parts[i].x1, a->y0 + parts[i].y1, parts[i].color, clip);
        }
    }
}

static void add_vents (int x0, int y0, int count) {
    area_t area = { x0, y0, x0 + (count * 29), y0 + 7 };
    canvas_custom(area, draw_vents, &area, sizeof(area));
}

/** The power light. It flares up when a new game gives the shell its color. */
static void add_lamp (void) {
    look_step(&lamp, 1.0f, 60, 7);
    int bright = lroundf(fmaxf(0.3f, fminf(1.6f, lamp.value)) * 10);
    look_light(look_image_get(GLOW), look_area(592 - 20, 34 - 20, 40, 40), RGBA32(255, 30, 20, MIN(255, bright * 15)));
    add_part(&led, look_area(592 - 7, 34 - 7, 14, 14), 0, look_mix(black, RGBA32(150, 0, 0, 255), MIN(10, bright) / 10.0f), RGBA32(255, 90, 70, 255));
}

static void add_details (int layout) {
    for (const tray_t *tray = trays[layout]; tray < &trays[layout][TRAYS_MAX] && tray->radius; tray++) {
        add_frame(tray->area, false);
    }
    switch (layout) {
        case LOOK_LIST:
            add_vents(433, 253, 6);
            add_contacts(434, 232, 14, 14);
            break;
        case SHELVES_ALONE:
        case LOOK_GAME:
            for (int i = 0; i < 2; i++) {
                add_vents(44, 28 + (i * 10), 8);
            }
            add_screw(297, 34);
            if (layout == LOOK_GAME) {
                add_contacts(50, 406, 18, 16);
            }
            break;
        default:
            break;
    }
}

static void background (look_screen_t screen) {
    move_colors();
    look_time = fmodf(look_time + look_dt, 1000.0f);
    // Whether a plain screen has a page, or a screen has tabs, is only known when it is drawn, but it is mostly like in the last frame.
    page = has_page || screen != LOOK_PLAIN ? page : NOTHING;
    has_page = false;
    int layout = screen == LOOK_PLAIN ? page : screen == LOOK_DISCOVER && !has_tabs ? SHELVES_ALONE : (int)screen;
    has_tabs = false;
    draw_shell(layout);
    if (screen != LOOK_PLAIN) {
        add_details(layout);
        add_lamp();
    }
}

static void panel (area_t area, look_panel_t kind) {
    switch (kind) {
        case PANEL_PAGE:
            has_page = true;
            page = area.y0 > VISIBLE_AREA_Y0 ? TABS_AND_PAGE : LOOK_PLAIN;
            if (drawn != page) {
                draw_shell(page);
            }
            add_details(page);
            if (page == TABS_AND_PAGE) {
                add_lamp();
            }
            break;
        case PANEL_DIALOG:
        case PANEL_ERROR: {
            color_t color = kind == PANEL_ERROR ? RGBA32(255, 30, 24, 255) : shell.color;
            area_t a = { area.x0 - 8, area.y0 - 8, area.x1 + 8, area.y1 + 8 };
            look_glass((area_t) { a.x0 + 8, a.y1 - 8, a.x1 - 8, a.y1 + 5 }, RGBA32(0, 0, 0, 110));
            look_glass((area_t) { a.x0 + 14, a.y1 + 5, a.x1 - 14, a.y1 + 9 }, RGBA32(0, 0, 0, 70));
            look_rect((area_t) { a.x0 + 8, a.y0 + 2, a.x1 - 8, a.y0 + 8 }, shade(color, 0.16f));
            look_rect((area_t) { a.x0 + 2, a.y0 + 8, a.x1 - 2, a.y1 - 8 }, shade(color, 0.16f));
            look_rect((area_t) { a.x0 + 8, a.y1 - 8, a.x1 - 8, a.y1 - 2 }, shade(color, 0.16f));
            add_frame(a, true);
            break;
        }
        default:
            break;
    }
}

/* What is selected, and the buttons */

static void tab (area_t area, bool selected) {
    has_tabs = true;
    if (selected) {
        add_gel(area, shade(shell.color, 0.34f), white);
    }
}

static void draw_folder_icon (const void *data, const area_t *clip) {
    const area_t *a = data;
    const color_t light = RGBA32(255, 226, 130, 255), front = RGBA32(236, 176, 44, 255);
    int w = a->x1 - a->x0, tab = (w + 7) / 8, line = MAX(2, w / 16);
    rdpq_set_mode_fill(light);
    look_fill(a->x0, a->y0, a->x0 + (w * 2 / 5), a->y0 + tab, light, clip);
    look_fill(a->x0, a->y0 + (tab * 2), a->x1, a->y0 + (tab * 2) + line, light, clip);
    look_fill(a->x0, a->y0 + tab, a->x1, a->y0 + (tab * 2), front, clip);
    look_fill(a->x0, a->y0 + (tab * 2) + line, a->x1, a->y1, front, clip);
}

static void draw_folder (float x, float y, float w) {
    area_t area = look_area(x, y, w, w * 0.8f);
    canvas_custom(area, draw_folder_icon, &area, sizeof(area));
}

static void draw_star (float x, float y, float size) {
    add_part(&star, look_area(x - (size / 2), y - (size / 2), size, size), 0, look_mix(gold, black, 0.4f), RGBA32(255, 226, 120, 255));
}

/** The bar covers what is in the selected row. */
static struct { bool is_folder, is_favorite; float x, y; } on_bar;

static void draw_row_signs (bool is_folder, bool is_favorite, float x, float y) {
    if (is_folder) {
        draw_folder(x, y - 7, 17);
    }
    if (is_favorite) {
        draw_star(x - 8, y, 12);
    }
}

static void selection (area_t area, float speed) {
    bar_y = (area.y0 + area.y1) / 2.0f;
    add_gel(area, shade(shell.color, 0.36f), white);
    // Only once, because pop-ups have a bar too
    draw_row_signs(on_bar.is_folder, on_bar.is_favorite, on_bar.x, on_bar.y);
    on_bar.is_folder = on_bar.is_favorite = false;
}

static void button (area_t area, bool selected) {
    color_t color = shell.color;
    add_gel(area, selected ? shade(color, 0.36f) : black, selected ? white : look_mix(color, black, 0.42f));
}

static void key (area_t area, color_t color, bool round) {
    color_t dark = look_mix(color, black, 0.62f), light = look_mix(color, white, 0.30f);
    if (round) {
        add_part(&knob, area, 0, dark, light);
    } else {
        add_gel(area, dark, light);
    }
}

/** Folders, favorites and the time that was played. */
static void row (look_row_t *r) {
    float y = r->y + (r->h / 2);
    if (r->selected) {
        on_bar.is_folder = r->is_folder;
        on_bar.is_favorite = r->is_favorite;
        on_bar.x = r->text_x;
        on_bar.y = y;
    } else {
        draw_row_signs(r->is_folder, r->is_favorite, r->text_x, y);
    }
    r->text_x += r->is_folder ? 24 : 0;
    r->hide_detail |= r->is_folder;     // It only says "Folder".
    if (r->bar > 0.0f) {
        float width = fmaxf(4.0f, r->bar * (r->text_right - r->text_x));
        look_rect(look_area(r->text_x, r->y + r->h - 3, width, 2), gold);
        r->drawn_to = r->text_x + width;
    }
}

/* Games */

#define LABEL_LINE  (16)
#define NAME_WAIT   (0.1f)          // Seconds. Laying out the name of each game that one passes takes too long.

static void draw_label_text (area_t label, const char *name) {
    static const type_t type = LOOK_TYPE(BODY, STL_DARK, .align = ALIGN_CENTER);
    look_text_label(&type, STL_DARK, (area_t) { label.x0 + 1, label.y0, label.x1 - 1, label.y1 }, LABEL_LINE, name);
}

static void draw_label (area_t label, const char *name, color_t paper_color, color_t stripe) {
    look_rect((area_t) { label.x0 + 2, label.y0, label.x1 - 2, label.y1 }, paper_color);
    look_rect((area_t) { label.x0, label.y0 + 2, label.x1, label.y1 - 2 }, paper_color);
    look_rect((area_t) { label.x0, label.y0 + 3, label.x1, label.y0 + 7 }, stripe);
    label.y0 += 7;
    draw_label_text(label, name);
}

/** From a picture, which is made the first time. */
static void draw_kept_label (area_t label, const char *name, color_t stripe) {
    int width = label.x1 - label.x0, height = label.y1 - label.y0;
    uint32_t key = (look_hash(name) ^ (color_to_packed32(stripe) * 0x9E3779B1)) + (width * 0x85EBCA6B) + (height * 0xC2B2AE35);
    if (look_label_show(key, label)) {
        return;
    }
    if (look_label_begin(key, width, height)) {
        draw_label((area_t) { 0, 0, width, height }, name, paper, stripe);
        look_label_end();
        look_label_show(key, label);
    } else {
        draw_label(label, name, paper, stripe);
    }
}

/** Without a cover: its name on the label of a see-through one. `is_kept` is for one that stands still. */
static void draw_cartridge (const look_art_t *a, const char *label_text, float x, float y, float w, float light, bool is_kept) {
    float h = w * 76 / 112;
    area_t label = look_area(x - (w * 0.335f), y - (h * 0.355f), w * 0.67f, h * 0.71f);
    color_t color = pick_color(a->game, a->name, a->color);
    look_tint_around(look_image_get(CARTRIDGE), look_area(x - (w / 2), y - (h / 2), w, h), (area_t) { label.x0, label.y0 + 2, label.x1, label.y1 - 2 }, shade(color, 0.08f * light), look_mix(black, look_mix(color, white, 0.30f), light));
    color_t label_color = look_mix(black, paper, light);
    if (is_kept) {
        draw_kept_label(label, label_text, shade(color, 0.5f));
        return;
    }
    draw_label(label, a->is_folder ? "" : label_text, label_color, shade(color, 0.5f * light));
    if (a->is_folder) {
        draw_folder(x - (w * 0.17f), y - (h * 0.14f), w * 0.34f);
    }
}

/** Of another system, in the color of the shell. x and bottom are the middle of the lower edge. */
static void draw_other_cartridge (const look_art_t *a, const char *label_text, float x, float bottom, float w) {
    color_t color = pick_color(a->game, a->name, a->color);
    draw_label_text(look_draw_cartridge(a->cartridge, x, bottom, w, shade(color, 0.5f), paper), label_text);
}

static void draw_grid_cartridge (const look_art_t *a) {
    draw_other_cartridge(a, a->name, a->x, a->y, a->w);
}

static void add_shadow (float x, float y, float w, float h, int strength) {
    look_light(look_image_get(GLOW), look_area(x - (w / 2), y - (h / 2), w, h), RGBA32(0, 0, 0, strength));
}

/** The best games of a folder. They stand still, because three boxes that move take too long. */
static void draw_pile (const look_art_t *a) {
    static const float x[] = { 0.0f, -0.27f, 0.28f }, y[] = { 0.0f, 0.17f, 0.20f }, yaw[] = { -0.12f, 0.5f, -0.5f };
    for (int i = LOOK_PILE - 1; i >= 0; i--) {
        const surface_t *cover = a->pile[i];
        if (cover) {
            float h = fminf(a->w * 0.66f * cover->height / cover->width, 82.0f), w = h * cover->width / cover->height;
            look_box(cover, smoke, a->x + (x[i] * a->w), a->y - (h / 2) - (y[i] * h), w, yaw[i] - (a->turn * 0.7f), 0.10f + (a->kick * 0.5f), 0.0f);
        }
    }
}

static void art (const look_art_t *a, look_screen_t screen) {
    static uint32_t last_name = 0;
    static float name_for = 0.0f;
    uint32_t name = look_hash(a->name);
    name_for = name == last_name ? name_for + look_dt : 0.0f;
    last_name = name;
    want_color(a);
    float h = a->w * (a->cover ? (float)a->cover->height / a->cover->width : 76 / 112.0f);
    float y = a->y - (h / 2) + (sinf(look_time * 1.3f) * 3.0f);
    add_shadow(a->x + 4, a->y + 10, a->w * 1.15f, 26, 190);
    if (a->pile[0]) {
        draw_pile(a);
    } else if (a->cover) {
        look_box(a->cover, a->color, a->x, y, a->w, -0.30f + (sinf(look_time * 0.8f) * 0.13f) - (a->turn * 1.1f), 0.10f + (a->kick * 0.5f), 0.02f);
    } else if (a->cartridge) {
        float w = fminf(a->w * 0.94f, (screen == LOOK_GAME ? 200 : look_atomic.list_art.h) / look_cartridge_height(a->cartridge)) * (1.0f - (a->turn * 0.12f));
        draw_other_cartridge(a, name_for <= NAME_WAIT ? "" : a->is_folder ? a->inside : a->name, a->x, a->y + (sinf(look_time * 1.3f) * 3.0f), w);
    } else {
        draw_cartridge(a, name_for > NAME_WAIT ? a->name : "", a->x, y + (a->kick * 20), a->w * (1.0f - (a->turn * 0.12f)), 1.0f, false);
    }
}

/** A label on the plastic with the kind of game, and a star for a favorite */
static void sign (const char *genre, bool is_favorite) {
    static const type_t type = LOOK_TYPE(BODY, STL_DARK);
    if (genre[0]) {
        area_t area = look_area(42, 66, look_text_width(&type, genre) + 18, 22);
        look_rect((area_t) { area.x0 + 2, area.y0, area.x1 - 2, area.y1 }, paper);
        look_rect((area_t) { area.x0, area.y0 + 2, area.x1, area.y1 - 2 }, paper);
        look_text(&type, STL_DARK, area.x0 + 9, area.y0 + 16, area.x1 - area.x0 - 9, genre);
    }
    if (is_favorite) {
        draw_star(262, 78, 28);
    }
}

/** The song is a cartridge in its slot. It dances while it plays. */
static void music (const char *name, float progress, float turn) {
    static const type_t type = LOOK_TYPE(BIG, STL_DEFAULT, .align = ALIGN_CENTER);
    look_art_t song = { .game = -1, .name = name };
    float up = fabsf(sinf(turn));
    want_color(&song);
    look_text(&type, STL_DEFAULT, 50, 72, 540, name);
    add_contacts(DISPLAY_CENTER_X - 102, 262, 17, 16);
    add_shadow(DISPLAY_CENTER_X, 262, 220, 24, 220 - (int)(up * 90));
    draw_cartridge(&song, name, DISPLAY_CENTER_X, 178 - (up * 9), 226, 1.0f, false);
}

static int selected_shelf_y;

static void shelf (int y, bool selected, int label_width) {
    selected_shelf_y = selected ? y : selected_shelf_y;
}

typedef struct {
    surface_t image;
    int game;                   // Another cover can get the memory of one that was freed.
    uint8_t light, unused[3];
    area_t area;
} cover_tile_t;

/** Darker ones in one go, because blending black over them takes as long as everything else in the shelf. */
static void draw_cover (const void *data, const area_t *clip) {
    const cover_tile_t *it = data;
    rdpq_mode_begin();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (0, 0, 0, 1)));
        rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_end();
    rdpq_set_prim_color(RGBA32(it->light, it->light, it->light, 255));
    strips_draw(&it->image, it->area.x0, it->area.y0, it->area.x1, it->area.y1);
}

static void tile (const look_art_t *t, float lift, bool selected) {
    float w = (t->cover ? t->cover->width : t->w) * 0.92f, h = t->cover ? t->cover->height * 0.92f : w * 76 / 112;
    float s = selected ? 1.0f + (0.06f * lift) : 1.0f;
    float x = t->x, y = t->y - (h / 2);
    area_t area = look_area(x - (w * s / 2), y - (h * s / 2), w * s, h * s);
    bool is_dim = !selected && (t->y < selected_shelf_y || t->y > selected_shelf_y + 158);
    if (selected) {
        want_color(t);
        color_t color = pick_color(t->game, t->name, t->color);
        look_light(look_image_get(GLOW), (area_t) { area.x0 - 30, area.y0 - 26, area.x1 + 30, area.y1 + 26 }, RGBA32(MIN(255, color.r + 70), MIN(255, color.g + 70), MIN(255, color.b + 70), 220));
    }
    if (!t->cover) {
        draw_cartridge(t, t->name, x, y, w * s, is_dim ? 0.67f : 1.0f, false);
    } else if (strips_can_draw(t->cover)) {
        cover_tile_t it;
        memset(&it, 0, sizeof(it));
        it.image = *t->cover;
        it.game = t->game;
        it.light = is_dim ? 171 : 255;
        it.area = area;
        is_dim = false;
        canvas_custom(area, draw_cover, &it, sizeof(it));
    } else {
        canvas_image(t->cover, area.x0, area.y0, &(rdpq_blitparms_t) { .scale_x = (float)(area.x1 - area.x0) / t->cover->width, .scale_y = (float)(area.y1 - area.y0) / t->cover->height, .filtering = true });
    }
    if (selected) {
        add_part(&ring, (area_t) { area.x0 - 7, area.y0 - 7, area.x1 + 7, area.y1 + 7 }, 12, shade(shell.color, 0.3f), white);
    } else if (is_dim && t->cover) {
        look_glass(area, RGBA32(0, 0, 0, 84));
    }
}

/** A folder is a see-through box in its own color with its name on the lid. */
static void add_box (const look_grid_tile_t *t, bool over) {
    static const type_t type = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER);
    color_t color = pick_color(-1, t->name, black);
    area_t a = look_area(t->place.x, t->place.y, t->place.width, t->place.height);
    if (!over) {
        look_rect((area_t) { a.x0 + 3, a.y0 + 3, a.x1 - 3, a.y1 - 3 }, shade(color, 0.22f));
        if (t->cover.width <= 0 && t->cartridge) {
            float h = a.y1 - a.y0 - 38;
            look_draw_cartridge(t->cartridge, (a.x0 + a.x1) / 2.0f, a.y1 - 8, h / look_cartridge_height(t->cartridge), shade(color, 0.5f), paper);
        } else if (t->cover.width <= 0) {
            draw_folder((a.x0 + a.x1 - 44) / 2, a.y0 + 45, 44);
        }
        return;
    }
    add_part(&frame, a, 12, black, look_mix(color, white, 0.5f));
    add_gel((area_t) { a.x0, a.y0, a.x1, a.y0 + 22 }, t->is_selected ? shade(color, 0.36f) : shade(color, 0.24f), t->is_selected ? white : look_mix(color, white, 0.12f));
    look_text(&type, t->is_selected ? STL_DARK : STL_DEFAULT, a.x0 + 7, a.y0 + 16, a.x1 - a.x0 - 14, t->name);
}

static void grid_tile (const look_grid_tile_t *t, bool over) {
    static const type_t text = LOOK_TYPE(BODY, STL_DEFAULT), kind = LOOK_TYPE(BODY, STL_DARK, .align = ALIGN_CENTER);
    bool has_cover = t->cover.width > 0;
    area_t a = has_cover && !t->is_folder ? look_area(t->cover.x, t->cover.y, t->cover.width, t->cover.height) : look_area(t->place.x, t->place.y, t->place.width, t->place.height);
    look_art_t game = { .game = t->game, .name = t->name, .color = look_color(t->game, t->name) };
    if (!over) {
        if (t->is_selected) {
            want_color(&game);
        }
        if (t->is_folder) {
            add_box(t, false);
        } else if (t->is_loading) {
            look_rect((area_t) { a.x0 + 1, a.y0 + 1, a.x1 - 1, a.y1 - 1 }, look_active->row_ground);
        } else if (!has_cover && t->cartridge) {
            game.cartridge = t->cartridge;
            game.x = (a.x0 + a.x1) / 2.0f;
            game.y = a.y1 - 1;         // Its outline is one pixel outside.
            game.w = look_cartridge_grid_width(t->cartridge);
            look_label_keep(look_cartridge_area(&game), color_to_packed32(game.color), draw_grid_cartridge, &game);
        } else if (!has_cover) {
            draw_cartridge(&game, t->name, (a.x0 + a.x1) / 2.0f, (a.y0 + a.y1) / 2.0f, a.x1 - a.x0, 1.0f, !t->is_selected);
            if (t->kind[0]) {
                area_t label = { a.x1 - 4 - MAX(50, look_text_width(&kind, t->kind) + 14), a.y1 - 24, a.x1 - 4, a.y1 - 4 };
                add_gel(label, look_mix(gold, black, 0.5f), look_mix(gold, white, 0.4f));
                look_text(&kind, STL_DARK, label.x0, label.y0 + 15, label.x1 - label.x0, t->kind);
            }
        }
        return;
    }
    if (t->is_folder) {
        add_box(t, true);
    }
    if (!t->is_selected) {
        return;
    }
    add_part(&ring, (area_t) { a.x0 - 5, a.y0 - 5, a.x1 + 5, a.y1 + 5 }, 12, shade(shell.color, 0.3f), white);
    if (!t->is_folder) {
        int note = t->note[0] ? look_text_width(&text, t->note) + 10 : 0;
        int width = MIN(560, look_text_width(&text, t->name) + note + 24);
        int x = MAX(34, MIN(((a.x0 + a.x1) - width) / 2, 598 - width));
        add_gel((area_t) { x, a.y1 - 6, x + width, a.y1 + 16 }, shade(shell.color, 0.36f), white);
        look_text_note(&text, STL_DARK, x + 11, a.y1 + 10, width - 20, t->name, t->note);
    }
}

typedef struct {
    area_t bar, knob;
    color_t color;
} scrollbar_t;

static void draw_scrollbar (const void *data, const area_t *clip) {
    const scrollbar_t *it = data;
    const area_t *b = &it->bar, *k = &it->knob;
    const color_t slot = RGBA32(6, 5, 8, 255), dark = shade(it->color, 0.45f), light = look_mix(it->color, white, 0.6f);
    rdpq_set_mode_fill(slot);
    look_fill(b->x0 + 1, b->y0, b->x1 - 1, b->y1, slot, clip);
    look_fill(b->x0, b->y0 + 1, b->x1, b->y1 - 1, slot, clip);
    look_fill(k->x0 + 1, k->y0, k->x1 - 1, k->y1, dark, clip);
    look_fill(k->x0, k->y0 + 1, k->x1, k->y1 - 1, dark, clip);
    look_fill(k->x0 + 1, k->y0 + 1, k->x1 - 2, k->y1 - 2, light, clip);
}

static void scrollbar (area_t bar, area_t knob) {
    knob_y = (knob.y0 + knob.y1) / 2.0f;
    scrollbar_t it;
    memset(&it, 0, sizeof(it));
    it.bar = bar;
    it.knob = knob;
    it.knob.y1 = MAX(knob.y1, MIN(bar.y1, knob.y0 + 8));
    it.color = shell.color;
    canvas_custom(bar, draw_scrollbar, &it, sizeof(it));
}

/** The whole console takes the color of the player. */
static void player (const look_player_t *p) {
    static const type_t name = LOOK_TYPE(BODY, QUIET, .align = ALIGN_CENTER);
    area_t area = { p->x, p->y, p->x + p->w, p->y + p->h };
    float light = p->selected || !p->is_named ? 1.0f : 0.62f;
    color_t color = look_mix(black, p->color, light), top = look_mix(black, look_mix(p->color, white, 0.45f), light);
    int middle = p->y + (p->h / 3);
    if (p->selected || !p->is_named) {
        note_game(look_hash(p->name));
        shell.wanted = p->is_new ? smoke : p->color;
    }
    look_gradient((area_t) { area.x0 + 2, area.y0, area.x1 - 2, middle }, top, color);
    look_gradient((area_t) { area.x0 + 2, middle, area.x1 - 2, area.y1 }, color, look_mix(color, black, 0.32f));
    // Corners that are a little round
    look_gradient((area_t) { area.x0, area.y0 + 2, area.x0 + 2, area.y1 - 2 }, top, color);
    look_gradient((area_t) { area.x1 - 2, area.y0 + 2, area.x1, area.y1 - 2 }, top, color);
    if (p->selected) {
        add_part(&ring, (area_t) { area.x0 - 7, area.y0 - 7, area.x1 + 7, area.y1 + 7 }, 12, shade(shell.color, 0.3f), white);
    }
    player_letter_draw(p->x + (p->w / 2), p->y + (p->h / 2), p->h < PLAYER_TILE_HEIGHT ? 8 : 10, p->name, p->is_new);
    if (p->is_named) {
        look_text(&name, p->selected ? STL_DEFAULT : QUIET, p->x - 6, p->y + p->h + 25, p->w + 12, p->name);
    }
}

/** A drop of gel at the bar */
static void letter (char c) {
    static const type_t type = LOOK_TYPE(HUGE, STL_DARK, .align = ALIGN_CENTER);
    bool is_grid = look_is_screen(LOOK_GRID);
    area_t area = look_area(is_grid ? 540 : 338, fmaxf(60, fminf(362, (is_grid ? knob_y : bar_y) - 28)), 56, 56);
    add_part(&knob, area, 0, shade(shell.color, 0.36f), white);
    look_text(&type, STL_DARK, area.x0, area.y0 + 37, 56, (char[]) { c, '\0' });
}

const look_t look_atomic = {
    .name = "Atomic",
    .fonts = { "gel17", "gel20", "gel26" },
    .colors = {
        [STL_DEFAULT] = { 255, 255, 255, 255 }, [STL_GREEN] = { 140, 240, 150, 255 }, [STL_BLUE] = { 160, 212, 255, 255 },
        [STL_YELLOW] = { 255, 212, 72, 255 }, [STL_ORANGE] = { 255, 172, 84, 255 }, [STL_RED] = { 255, 140, 130, 255 },
        [STL_GRAY] = { 156, 154, 168, 255 }, [STL_DARK] = { 26, 16, 26, 255 }, [QUIET] = { 206, 204, 214, 255 },
    },
    .color_count = COLORS,
    .images = { "shell", "parts", "cartridge", "glow" },
    .palette = {
        .border = { 208, 208, 220, 255 }, .progress_done = { 226, 40, 34, 255 }, .progress_bg = { 24, 20, 28, 255 },
        .scrollbar_bg = { 26, 22, 30, 255 }, .scrollbar_inactive = { 26, 22, 30, 255 }, .scrollbar_position = { 220, 220, 230, 255 },
        .dialog_bg = { 30, 26, 34, 255 }, .file_list_highlight = { 84, 88, 92, 255 }, .context_menu_highlight = { 84, 88, 92, 255 },
        .tab_inactive_border = { 60, 58, 70, 255 }, .tab_active_border = { 230, 230, 240, 255 },
        .tab_inactive_bg = { 30, 26, 34, 255 }, .tab_active_bg = { 84, 88, 92, 255 },
    },
    .row_ground = { 14, 12, 16, 255 }, .is_ground_seen = true, .is_background_fast = true, .has_text_rows = true,
    .dialog_shade = 80, .dialog_selected_color = STL_DARK, .never_played = "Never played",
    .background = background, .panel = panel, .tab = tab, .row = row, .scrollbar = scrollbar, .selection = selection, .key = key, .button = button,
    .shelf = shelf, .tile = tile, .player = player, .art = art, .sign = sign, .music = music, .letter = letter, .grid_tile = grid_tile, .has_grid_letter = true, .close = free_baked,

    .tabs = { 32, 23, 540, 22 }, .tab_gap = 2, .actions_y = 432,
    .list = { 34, 58, 366, 360 }, .row_height = 24, .new_rows = 4, .detail_rows = 2, .row_indent = 15, .row_base = 6,
    .list_art = { 518, 212, 158, 130 }, .list_about = { 436, 267, 168, 155 },
    .discover_about = { 42, 380, 556, 42 }, .shelf_y = 52, .shelf_height = 162, .tile_y = 134, .heading_x = 42, .heading_base = 24,
    .game_art = { 158, 366, 226, 270 }, .game_about = { 318, 64, 284, 224 }, .buttons = { 316, 296, 286, 34 },
    .grid = { 33, 58, 140, 122 }, .fact_gap = 2, .body_gap = 1, .session_height = 21,

    .page_title = LOOK_TYPE(BODY, STL_YELLOW), .title_rise = 5,
    .tab_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER), .tab_selected_color = STL_DARK,
    .title = LOOK_TYPE(BIG, STL_DEFAULT, .spacing = -8), .big_title = LOOK_TYPE(HUGE, STL_DEFAULT, .spacing = -8),
    .row_text = LOOK_TYPE(BODY, STL_DEFAULT), .row_selected_text = LOOK_TYPE(BODY, STL_DEFAULT), .row_selected_color = STL_DARK, .detail = LOOK_TYPE(BODY, QUIET),
    .heading = LOOK_TYPE(BODY, QUIET), .heading_selected_color = STL_DEFAULT,
    .session = LOOK_TYPE(BODY, QUIET),
    .fact = LOOK_TYPE(BODY, STL_YELLOW, .spacing = -4), .body = LOOK_TYPE(BODY, STL_DEFAULT, .spacing = -4),
    .button_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER), .button_selected_color = STL_DARK,
    .bar_stiffness = 1200, .bar_damping = 70, .bar_over_text = true,
};
