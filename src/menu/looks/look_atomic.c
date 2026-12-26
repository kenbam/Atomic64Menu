/**
 * @file look_atomic.c
 * @brief Atomic: a see-through console with its circuit board. The plastic takes the color of the selected game.
 * @ingroup menu
 *
 * The shell is one picture with 256 shades and a palette. It is drawn in narrow strips, each with its own color, so
 * a new color flows out of the cover over the shell, and each frame only redraws the strips it goes through.
 * Large trays change at once: the windows when it starts, the dark ones with the texts one by one when it is over.
 */

#include <malloc.h>
#include <math.h>
#include <string.h>

#include "../canvas.h"
#include "../ui_components/constants.h"
#include "look_draw.h"
#include "utils/utils.h"

enum { BODY, BIG, HUGE };
enum { QUIET = STL_DARK + 1, COLORS };
enum { SHELL, PARTS, CARTRIDGE, GLOW };

#define STRIP           (16)
#define STRIPS          (DISPLAY_WIDTH / STRIP)
#define CHUNK           (240)           // Lines that fit in the texture memory at once
#define TALL            (100)           // Trays from this height change their color at once, because there is a lot on them
#define TRAY_FRAMES     (3)             // Between two of them. Each buffer of the screen has to be drawn again.
#define FLOW_WIDTH      (32.0f)         // The bright edge of the new color. More steps would draw each strip more often.
#define FLOW_SPEED      (2400.0f)       // More strips in a frame would take longer than the frame.
#define FLOW_DT_MAX     (0.02f)         // A slow frame must not make the next one slower
#define FLOW_WAIT       (0.12f)         // Until the color follows a single step
#define PALETTES_WAIT   (0.04f)
#define FLOW_WAIT_BUSY  (0.50f)         // While one goes through the games it stays, so moving is fast
#define BUSY            (0.80f)
#define SHINE_WIDTH     (120.0f)
#define SHINE_SPEED     (420.0f)
#define SHINE_EVERY     (9.0f)
#define LIGHTS          (6)             // The brightest one
#define PALETTES        (48)
#define TRAYS_MAX       (4)
#define TRAY_RADIUS     (14)

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(0, 0, 0, 255);
static const color_t gold = RGBA32(216, 160, 30, 255), smoke = RGBA32(74, 78, 88, 255), paper = RGBA32(240, 238, 232, 255);

typedef enum { PLASTIC, WINDOW, DARK, GLASSES } glass_t;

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
    [LOOK_GAME] = { { { 26, 52, 290, 424 }, 14, WINDOW }, { { 304, 52, 614, 424 }, 14, DARK } },
};

static struct {
    color_t color[STRIPS], tray[TRAYS_MAX];
    int tray_wait;              // Frames
    uint8_t touches[STRIPS];    // The tall trays behind it, one bit for each
    uint8_t light[STRIPS];
    color_t from, to, wanted;
    float wanted_for, wait;     // Seconds
    float flow, origin, wanted_origin;
    float shine;                // Where it is, and how long until the next one if negative
    bool started, moved;
} shell;

static int page = NOTHING;          // Of the last plain screen
static int drawn;
static bool has_page, has_tabs;
static float look_time, bar_y;
static spring_t lamp;

/* The shell */

static color_t shade (color_t base, float v) {
    const float middle = 150 / 255.0f;
    color_t deep = RGBA32(base.r / 16, base.g / 16, base.b / 13, 255);
    return v < middle ? look_mix(deep, base, v / middle) : look_mix(base, white, fminf(1.0f, (v - middle) * 2.1f));
}

/** The shades behind this glass. They are kept, because a color is used for many strips and frames. */
static uint16_t *get_palette (color_t base, glass_t glass, int light) {
    static uint16_t *pool = NULL;
    static struct { uint32_t key, used; } palettes[PALETTES];
    static uint32_t uses = 0;
    if (!pool) {
        pool = malloc_uncached_aligned(16, PALETTES * 256 * sizeof(uint16_t));
        if (!pool) {
            return NULL;
        }
    }
    uint32_t key = (color_to_packed32(base) & 0xFFFFFF00) | (glass << 4) | light | 0x80;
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
    const float scale = glass == DARK ? 0.20f : glass == WINDOW ? 0.58f : 1.0f, more = light * 0.055f;
    const int step = (1.0f + more) * scale * 65536 / 255, middle = 150 * 65536 / 255;
    int v = ((more * 0.25f * scale) + (glass == DARK ? 0.055f : 0.0f)) * 65536;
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
    int16_t x0, x1, y0, y1;     // At even lines
    uint8_t layout, light, unused[2];
    color_t base, tray[TRAYS_MAX];
} strip_t;

typedef struct {
    int16_t x0, y0, x1, y1;
    uint8_t glass;
    int8_t tray;                // Of the tall one, or -1
} pane_t;

/** How far the edge is from the side, this far from the upper or lower end. */
static int round_edge (int radius, float line) {
    float up = radius - line;
    return up <= 0.0f ? 0 : lroundf(radius - sqrtf((radius * radius) - (up * up)));
}

static bool is_tall (const tray_t *tray) {
    return tray->area.y1 - tray->area.y0 >= TALL;
}

static int add_pane (pane_t *panes, int count, const strip_t *strip, const tray_t *tray, int x0, int y0, int x1, int y1) {
    x0 = MAX(x0, strip->x0);
    x1 = MIN(x1, strip->x1);
    y0 = MAX(y0, strip->y0);
    y1 = MIN(y1, strip->y1);
    if (x0 < x1 && y0 < y1) {
        panes[count++] = (pane_t) { x0, y0, x1, y1, tray ? tray->glass : PLASTIC, tray && is_tall(tray) ? tray - trays[strip->layout] : -1 };
    }
    return count;
}

/** What can be seen in a strip, from the back to the front. */
static int find_panes (const strip_t *strip, pane_t *panes) {
    static const uint8_t corner[] = { 0, 2, 4, 8, TRAY_RADIUS };     // The light on the edge covers the steps.
    const tray_t *first = trays[strip->layout], *end = first + TRAYS_MAX;
    int count = 0, done = strip->y0;
    for (const tray_t *tray = first; tray < end && tray->radius; tray++) {
        if (strip->x0 >= tray->area.x0 + tray->radius && strip->x1 <= tray->area.x1 - tray->radius) {
            count = add_pane(panes, count, strip, NULL, strip->x0, done, strip->x1, tray->area.y0);
            done = MAX(done, tray->area.y1);
        }
    }
    count = add_pane(panes, count, strip, NULL, strip->x0, done, strip->x1, strip->y1);
    for (const tray_t *tray = first; tray < end && tray->radius; tray++) {
        area_t a = tray->area;
        if (strip->x1 <= a.x0 || strip->x0 >= a.x1) {
            continue;
        }
        bool has_corner = strip->x0 < a.x0 + tray->radius || strip->x1 > a.x1 - tray->radius;
        int round = has_corner ? tray->radius : 0;
        for (int i = 0; i < 4 && has_corner; i++) {
            int from = corner[i], to = MIN(corner[i + 1], round);
            int edge = round_edge(round, (from + to) / 2.0f);
            count = add_pane(panes, count, strip, tray, a.x0 + edge, a.y0 + from, a.x1 - edge, a.y0 + to);
            count = add_pane(panes, count, strip, tray, a.x0 + edge, a.y1 - to, a.x1 - edge, a.y1 - from);
        }
        count = add_pane(panes, count, strip, tray, a.x0, a.y0 + round, a.x1, a.y1 - round);
    }
    return count;
}

static void draw_strip (const void *data, const area_t *clip) {
    const strip_t *strip = data;
    pane_t panes[1 + (TRAYS_MAX * 10)];
    int count = find_panes(strip, panes);
    const surface_t *image = look_image_get(SHELL);
    if (image) {
        rdpq_mode_begin();
            rdpq_set_mode_standard();
            rdpq_mode_combiner(RDPQ_COMBINER_TEX);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_mode_end();
        rdpq_set_tile(TILE0, FMT_CI8, 0, STRIP, NULL);
    }
    color_t plain_color = black;
    int glass = -1, tray = -1, loaded_to = -1, loaded_from = 0, loaded_x = 0;
    for (const pane_t *pane = panes; pane < &panes[count]; pane++) {
        if (pane->y1 <= clip->y0 || pane->y0 >= clip->y1 || pane->x1 <= clip->x0 || pane->x0 >= clip->x1) {
            continue;
        }
        if (pane->glass != glass || pane->tray != tray) {
            glass = pane->glass;
            tray = pane->tray;
            color_t base = tray >= 0 ? strip->tray[tray] : strip->base;
            uint16_t *palette = image ? get_palette(base, glass, glass == DARK || tray >= 0 ? 0 : strip->light) : NULL;
            if (!palette) {
                static const float plain[GLASSES] = { 0.34f, 0.18f, 0.10f };
                plain_color = shade(base, plain[glass]);
                rdpq_set_mode_fill(plain_color);
                image = NULL;
            } else {
                rdpq_tex_upload_tlut(palette, 0, 256);
                rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), FMT_CI8, image->stride, image->height);
            }
        }
        if (!image) {
            look_fill(pane->x0, pane->y0, pane->x1, pane->y1, plain_color, clip);
            continue;
        }
        for (int x0 = MAX(pane->x0, clip->x0 & ~(STRIP - 1)), x1; x0 < MIN(pane->x1, clip->x1); x0 = x1) {
            int left = x0 & ~(STRIP - 1);
            x1 = MIN(pane->x1, left + STRIP);
            for (int y0 = MAX(pane->y0, clip->y0 & ~1), y1; y0 < MIN(pane->y1, clip->y1); y0 = y1) {
                if (left != loaded_x || y0 < loaded_from || y0 >= loaded_to) {
                    loaded_x = left;
                    loaded_from = y0;
                    loaded_to = MIN(MIN(strip->y1, (clip->y1 + 1) & ~1), y0 + CHUNK);
                    rdpq_load_tile(TILE0, left, y0 / 2, left + STRIP, MIN(image->height, (loaded_to / 2) + 1));
                }
                y1 = MIN(pane->y1, loaded_to);
                rdpq_texture_rectangle_scaled(TILE0, x0, y0, x1, y1, x0, y0 / 2, x1, y1 / 2);
            }
        }
    }
}

static void add_strip (int layout, int first, int count, int y0, int y1) {
    strip_t strip;
    memset(&strip, 0, sizeof(strip));
    strip.x0 = first * STRIP;
    strip.x1 = (first + count) * STRIP;
    strip.y0 = y0;
    strip.y1 = y1;
    strip.layout = layout;
    // Only the colors that it shows
    for (int i = 0; i < TRAYS_MAX && shell.touches[first] >> i; i++) {
        const tray_t *tray = &trays[layout][i];
        if ((shell.touches[first] & (1 << i)) && y1 > tray->area.y0 && y0 < tray->area.y1) {
            strip.tray[i] = shell.tray[i];
        }
    }
    if (count == 1) {
        strip.light = shell.light[first];
        strip.base = shell.color[first];
    }
    if (y0 < y1) {
        canvas_custom((area_t) { strip.x0, y0, strip.x1, y1 }, draw_strip, &strip, sizeof(strip));
    }
}

/** On another page all of it is drawn again anyway. */
static void finish_flow (void) {
    shell.flow = 0.0f;
    for (int i = 0; i < STRIPS; i++) {
        shell.color[i] = shell.to;
    }
    for (int i = 0; i < TRAYS_MAX; i++) {
        shell.tray[i] = shell.to;
    }
}

static void find_touches (int layout) {
    memset(shell.touches, 0, sizeof(shell.touches));
    for (int i = 0; i < TRAYS_MAX * STRIPS; i++) {
        const tray_t *tray = &trays[layout][i / STRIPS];
        int x = (i % STRIPS) * STRIP;
        bool touches = tray->radius && is_tall(tray) && x + STRIP > tray->area.x0 && x < tray->area.x1;
        shell.touches[i % STRIPS] |= touches << (i / STRIPS);
    }
}

static void draw_shell (int layout) {
    if (drawn != layout) {
        finish_flow();
        find_touches(layout);
    }
    drawn = layout;
    int done[STRIPS] = { 0 };
    for (const tray_t *tray = trays[layout]; tray < &trays[layout][TRAYS_MAX] && tray->radius; tray++) {
        if (!is_tall(tray)) {
            continue;
        }
        int first = (tray->area.x0 + tray->radius + STRIP - 1) / STRIP, end = (tray->area.x1 - tray->radius) / STRIP;
        for (int i = first; i < end; i++) {
            add_strip(layout, i, 1, done[i], tray->area.y0);
            done[i] = tray->area.y1;
        }
        add_strip(layout, first, end - first, tray->area.y0, tray->area.y1);
    }
    for (int i = 0; i < STRIPS; i++) {
        add_strip(layout, i, 1, done[i], DISPLAY_HEIGHT);
    }
}

/** The color of the shell at this place, without the light. */
static color_t shell_at (float x) {
    return shell.color[MAX(0, MIN(STRIPS - 1, (int)x / STRIP))];
}

static bool is_same (color_t a, color_t b) {
    return color_to_packed32(a) == color_to_packed32(b);
}

static void change_trays (bool flows) {
    shell.tray_wait -= shell.tray_wait > 0;
    for (int i = 0; i < TRAYS_MAX && shell.tray_wait == 0; i++) {
        const tray_t *tray = &trays[drawn][i];
        if (tray->radius && is_tall(tray) && !is_same(shell.tray[i], shell.to) && !(flows && tray->glass == DARK)) {
            shell.tray[i] = shell.to;
            shell.tray_wait = TRAY_FRAMES;
        }
    }
}

/** Where the light and the color are now. */
static void move_colors (void) {
    if (!shell.started) {
        // A new console is still switched off.
        shell.started = true;
        shell.from = shell.to = shell.wanted = smoke;
        shell.shine = -3.0f;
        finish_flow();
        find_touches(drawn);
    }
    bool flows = shell.flow > 0.0f;
    shell.wanted_for += look_dt;
    if (!is_same(shell.wanted, shell.to) && shell.wanted_for > PALETTES_WAIT) {
        // One in each frame, because the first frames of the flow have enough to do.
        static const struct { uint8_t glass, light; } first[] = { { WINDOW, 0 }, { PLASTIC, LIGHTS }, { PLASTIC, 0 }, { DARK, 0 } };
        static int next = 0;
        next = (next + 1) % 4;
        get_palette(shell.wanted, first[next].glass, first[next].light);
    }
    if (!flows && !is_same(shell.wanted, shell.to) && shell.wanted_for > shell.wait) {
        shell.from = shell.to;
        shell.to = shell.wanted;
        shell.origin = shell.wanted_origin;
        flows = true;
    }
    change_trays(flows);
    shell.flow = flows ? shell.flow + (fminf(look_dt, FLOW_DT_MAX) * FLOW_SPEED) : 0.0f;
    if (flows || shell.shine >= 0.0f) {
        shell.shine = flows ? -SHINE_EVERY : shell.shine + (look_dt * SHINE_SPEED);
        shell.shine = shell.shine > DISPLAY_WIDTH + SHINE_WIDTH ? -SHINE_EVERY : shell.shine;
    } else {
        shell.shine = shell.shine + look_dt >= 0.0f ? 0.001f : shell.shine + look_dt;
    }
    bool done = true;
    bool moves = flows || shell.shine > 0.0f;
    if (!moves && !shell.moved) {
        return;
    }
    shell.moved = moves;
    // It reaches both ends at the same time, so fewer strips change in a frame.
    const float way = fmaxf(shell.origin, DISPLAY_WIDTH - shell.origin);
    for (int i = 0; i < STRIPS; i++) {
        float x = (i + 0.5f) * STRIP, light = 0.0f;
        if (flows) {
            float side = x < shell.origin ? shell.origin : DISPLAY_WIDTH - shell.origin;
            float behind = shell.flow - (fabsf(x - shell.origin) * way / side);
            shell.color[i] = behind > 0.0f ? shell.to : shell.from;
            light = behind > 0.0f && behind < FLOW_WIDTH ? 1.0f : 0.0f;
            done = done && behind >= FLOW_WIDTH;
        } else if (shell.shine > 0.0f) {
            float t = 1.0f - (fabsf(x - shell.shine + (SHINE_WIDTH / 2)) / (SHINE_WIDTH / 2));
            light = t > 0.0f ? t * t * (3.0f - (2.0f * t)) * 0.5f : 0.0f;
        }
        shell.light[i] = lroundf(light * LIGHTS);
    }
    if (flows && done) {
        shell.flow = 0.0f;
        shell.tray_wait = TRAY_FRAMES;
        lamp.speed += 14.0f;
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

static void want_color (const look_art_t *art, float x) {
    if (!art->cover && is_same(art->color, RGBA32(96, 100, 116, 255))) {
        // Its cover is still being read. The color of the last game isn't wanted any more.
        shell.wanted = shell.to;
        return;
    }
    color_t color = pick_color(art->game, art->name, art->color);
    if (!is_same(color, shell.wanted)) {
        shell.wanted = color;
        shell.wait = shell.wanted_for < BUSY ? FLOW_WAIT_BUSY : FLOW_WAIT;
        shell.wanted_for = 0.0f;
    }
    shell.wanted_origin = x;
}

/* Parts on the shell */

/** A part of the picture with parts. Its corners keep their size when the rest is stretched. */
typedef struct {
    int16_t s, t, w, h, corner_s, corner_t;
} part_t;
static const part_t frame = { 0, 0, 48, 48, 16, 16 }, gel = { 0, 48, 64, 24, 14, 0 }, knob = { 0, 72, 24, 24, 0, 0 }, screw = { 24, 72, 20, 20, 0, 0 };
static const part_t star = { 44, 72, 20, 20, 0, 0 }, ring = { 0, 96, 32, 32, 12, 12 }, led = { 32, 96, 16, 16, 0, 0 };

typedef struct {
    area_t area;
    part_t part;
    color_t dark, light;        // The alpha of the light is for everything
    int16_t corner;             // Its size on the screen
    bool is_hollow;
    bool is_upside_down;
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
    rdpq_mode_begin();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (TEX0, 0, PRIM, 0)));
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_alphacompare(1);      // Otherwise the empty corners aren't see-through in the picture of a row
        rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_end();
    rdpq_set_prim_color(it->light);
    rdpq_set_env_color(it->dark);
    const tex_format_t format = surface_get_format(image);
    rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), format, TEX_FORMAT_BYTES2PIX(format, image->stride), image->height);
    rdpq_set_tile(TILE0, format, 0, (TEX_FORMAT_PIX2BYTES(format, p->w) + 7) & ~7, NULL);
    const int cx = p->corner_s ? it->corner : 0, cy = p->corner_t ? it->corner : 0;
    const int x[] = { a->x0, a->x0 + cx, a->x1 - cx, a->x1 }, y[] = { a->y0, a->y0 + cy, a->y1 - cy, a->y1 };
    const int s[] = { 0, p->corner_s, p->w - p->corner_s, p->w }, t[] = { 0, p->corner_t, p->h - p->corner_t, p->h };
    for (int row = 0; row < 3; row++) {
        int from = it->is_upside_down ? 2 - row : row;
        int height = t[from + 1] - t[from];
        bool is_loaded = false;
        for (int column = 0; column < 3 && height && y[row] < clip->y1 && y[row + 1] > clip->y0; column++) {
            bool is_seen = x[column] < x[column + 1] && x[column] < clip->x1 && x[column + 1] > clip->x0;
            if (!is_seen || (it->is_hollow && row == 1 && column == 1)) {
                continue;
            }
            if (!is_loaded) {
                rdpq_load_tile(TILE0, p->s, p->t + t[from], p->s + p->w, p->t + t[from] + height);
                is_loaded = true;
            }
            rdpq_texture_rectangle_scaled(TILE0, x[column], y[row], x[column + 1], y[row + 1],
                p->s + s[column], p->t + t[it->is_upside_down ? from + 1 : from], p->s + s[column + 1], p->t + t[it->is_upside_down ? from : from + 1]);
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

static void add_frame (area_t area, bool is_raised) {
    piece_t it;
    memset(&it, 0, sizeof(it));
    it.area = area;
    it.part = frame;
    it.dark = black;
    it.light = white;
    it.corner = MIN(16, (area.y1 - area.y0) / 2);
    it.is_hollow = true;
    it.is_upside_down = is_raised;
    // Without the middle, where nothing is drawn, names could be drawn alone. But all of them change together anyway.
    canvas_custom(area, draw_part, &it, sizeof(it));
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
    if (shell.flow == 0.0f) {
        look_step(&lamp, 1.0f, 60, 7);
    }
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
    // The box keeps still while the color flows, which is enough to draw.
    look_time = shell.flow > 0.0f ? look_time : fmodf(look_time + look_dt, 1000.0f);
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
            color_t color = kind == PANEL_ERROR ? RGBA32(255, 30, 24, 255) : shell_at(DISPLAY_CENTER_X);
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
        add_gel(area, shade(shell_at(area.x0), 0.34f), white);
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
    add_gel(area, shade(shell_at(area.x0), 0.36f), white);
    // Only once, because pop-ups have a bar too
    draw_row_signs(on_bar.is_folder, on_bar.is_favorite, on_bar.x, on_bar.y);
    on_bar.is_folder = on_bar.is_favorite = false;
}

static void button (area_t area, bool selected) {
    color_t color = shell_at(area.x0);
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
    r->hide_detail = r->is_folder;      // It only says "Folder".
    if (r->bar > 0.0f) {
        look_rect(look_area(r->text_x, r->y + r->h - 3, fmaxf(4.0f, r->bar * (r->text_right - r->text_x)), 2), gold);
    }
}

/* Games */

#define LABEL_LINE  (17)
#define NAME_WAIT   (0.1f)          // Seconds. Laying out the name of each game that one passes takes too long.

/** Words that are too long for the label are cut, so the others stay. */
static void draw_label_text (area_t label, const char *name) {
    static const type_t type = LOOK_TYPE(BODY, STL_DARK, .align = ALIGN_CENTER);
    char lines[3][64];
    int width = label.x1 - label.x0 - 6, most = MIN(3, (label.y1 - label.y0) / LABEL_LINE), count = 0;
    for (const char *rest = name; *rest && count < most; count++) {
        char *line = lines[count];
        size_t used = 0;
        for (size_t length = 0; rest[used]; used = length) {
            length = used + strspn(rest + used, " ");
            length += strcspn(rest + length, " ");
            length = MIN(length, sizeof(lines[0]) - 1);
            snprintf(line, sizeof(lines[0]), "%.*s", (int)length, rest);
            if (used > 0 && (length == used || look_text_width(&type, line) > width)) {
                break;
            }
        }
        if (count < most - 1) {
            snprintf(line, sizeof(lines[0]), "%.*s", (int)used, rest);
        } else {
            snprintf(line, sizeof(lines[0]), "%s", rest);
        }
        rest += used + strspn(rest + used, " ");
    }
    int y = (label.y0 + label.y1 - (count * LABEL_LINE)) / 2;
    for (int i = 0; i < count; i++) {
        look_text(&type, STL_DARK, label.x0 + 3, y + 13 + (i * LABEL_LINE), width, lines[i]);
    }
}

/** Without a cover: its name on the label of a see-through one. */
static void draw_cartridge (const look_art_t *a, const char *label_text, float x, float y, float w, float light) {
    float h = w * 76 / 112;
    color_t color = pick_color(a->game, a->name, a->color);
    look_tint(look_image_get(CARTRIDGE), look_area(x - (w / 2), y - (h / 2), w, h), false, shade(color, 0.08f * light), look_mix(black, look_mix(color, white, 0.30f), light));
    color_t label_color = look_mix(black, paper, light);
    area_t label = look_area(x - (w * 0.335f), y - (h * 0.355f), w * 0.67f, h * 0.71f);
    look_rect((area_t) { label.x0 + 2, label.y0, label.x1 - 2, label.y1 }, label_color);
    look_rect((area_t) { label.x0, label.y0 + 2, label.x1, label.y1 - 2 }, label_color);
    look_rect((area_t) { label.x0, label.y0 + 3, label.x1, label.y0 + 7 }, shade(color, 0.5f * light));
    label.y0 += 7;
    if (a->is_folder) {
        draw_folder(x - (w * 0.17f), y - (h * 0.14f), w * 0.34f);
    } else {
        draw_label_text(label, label_text);
    }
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
    want_color(a, a->x);
    float h = a->w * (a->cover ? (float)a->cover->height / a->cover->width : 76 / 112.0f);
    float y = a->y - (h / 2) + (sinf(look_time * 1.3f) * 3.0f);
    add_shadow(a->x + 4, a->y + 10, a->w * 1.15f, 26, 190);
    if (a->pile[0]) {
        draw_pile(a);
    } else if (a->cover) {
        look_box(a->cover, a->color, a->x, y, a->w, -0.30f + (sinf(look_time * 0.8f) * 0.13f) - (a->turn * 1.1f), 0.10f + (a->kick * 0.5f), 0.02f);
    } else {
        draw_cartridge(a, name_for > NAME_WAIT ? a->name : "", a->x, y + (a->kick * 20), a->w * (1.0f - (a->turn * 0.12f)), 1.0f);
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
    want_color(&song, DISPLAY_CENTER_X);
    look_text(&type, STL_DEFAULT, 50, 72, 540, name);
    add_contacts(DISPLAY_CENTER_X - 102, 262, 17, 16);
    add_shadow(DISPLAY_CENTER_X, 262, 220, 24, 220 - (int)(up * 90));
    draw_cartridge(&song, name, DISPLAY_CENTER_X, 178 - (up * 9), 226, 1.0f);
}

static int selected_shelf_y;

static void shelf (int y, bool selected, int label_width) {
    selected_shelf_y = selected ? y : selected_shelf_y;
}

static void tile (const look_art_t *t, float lift, bool selected) {
    float w = (t->cover ? t->cover->width : t->w) * 0.92f, h = t->cover ? t->cover->height * 0.92f : w * 76 / 112;
    float s = selected ? 1.0f + (0.06f * lift) : 1.0f;
    float x = t->x, y = t->y - (h / 2);
    area_t area = look_area(x - (w * s / 2), y - (h * s / 2), w * s, h * s);
    bool is_dim = !selected && (t->y < selected_shelf_y || t->y > selected_shelf_y + 158);
    if (selected) {
        want_color(t, x);
        color_t color = pick_color(t->game, t->name, t->color);
        look_light(look_image_get(GLOW), (area_t) { area.x0 - 30, area.y0 - 26, area.x1 + 30, area.y1 + 26 }, RGBA32(MIN(255, color.r + 70), MIN(255, color.g + 70), MIN(255, color.b + 70), 220));
    }
    if (!t->cover) {
        draw_cartridge(t, t->name, x, y, w * s, is_dim ? 0.67f : 1.0f);
    } else {
        canvas_image(t->cover, area.x0, area.y0, &(rdpq_blitparms_t) { .scale_x = (float)(area.x1 - area.x0) / t->cover->width, .scale_y = (float)(area.y1 - area.y0) / t->cover->height, .filtering = true });
    }
    if (selected) {
        add_part(&ring, (area_t) { area.x0 - 7, area.y0 - 7, area.x1 + 7, area.y1 + 7 }, 12, shade(shell_at(x), 0.3f), white);
    } else if (is_dim && t->cover) {
        look_glass(area, RGBA32(0, 0, 0, 84));
    }
}

/** A drop of gel at the bar */
static void letter (char c) {
    static const type_t type = LOOK_TYPE(HUGE, STL_DARK, .align = ALIGN_CENTER);
    area_t area = look_area(338, fmaxf(60, fminf(362, bar_y - 28)), 56, 56);
    add_part(&knob, area, 0, shade(shell_at(366), 0.36f), white);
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
    .row_ground = { 14, 12, 16, 255 }, .is_ground_seen = true, .has_text_rows = true,
    .dialog_shade = 80, .dialog_selected_color = STL_DARK, .never_played = "Never played",
    .background = background, .panel = panel, .tab = tab, .row = row, .selection = selection, .key = key, .button = button,
    .shelf = shelf, .tile = tile, .art = art, .sign = sign, .music = music, .letter = letter,

    .tabs = { 32, 23, 540, 22 }, .tab_gap = 2, .actions_y = 432,
    .list = { 34, 58, 366, 360 }, .row_height = 24, .row_indent = 15, .row_base = 6,
    .list_art = { 518, 212, 158, 130 }, .list_about = { 436, 272, 166, 144 },
    .discover_about = { 42, 380, 556, 42 }, .shelf_y = 52, .shelf_height = 162, .tile_y = 134, .heading_x = 42, .heading_base = 24,
    .game_art = { 158, 366, 226, 270 }, .game_about = { 318, 64, 284, 224 }, .buttons = { 316, 296, 286, 34 },
    .fact_gap = 4, .body_gap = 6, .session_height = 21,

    .page_title = LOOK_TYPE(BODY, STL_YELLOW), .title_rise = 5,
    .tab_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER), .tab_selected_color = STL_DARK,
    .title = LOOK_TYPE(BIG, STL_DEFAULT, .spacing = -8), .big_title = LOOK_TYPE(HUGE, STL_DEFAULT, .spacing = -8),
    .row_text = LOOK_TYPE(BODY, STL_DEFAULT), .row_selected_text = LOOK_TYPE(BODY, STL_DEFAULT), .row_selected_color = STL_DARK, .detail = LOOK_TYPE(BODY, QUIET),
    .heading = LOOK_TYPE(BODY, QUIET), .heading_selected_color = STL_DEFAULT,
    .session = LOOK_TYPE(BODY, QUIET),
    .fact = LOOK_TYPE(BODY, STL_YELLOW, .spacing = -4), .body = LOOK_TYPE(BODY, STL_DEFAULT, .spacing = -4),
    .button_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER), .button_selected_color = STL_DARK,
    .bar_stiffness = 640, .bar_damping = 33, .bar_over_text = true,
};
