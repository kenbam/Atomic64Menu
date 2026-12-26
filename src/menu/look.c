/**
 * @file look.c
 * @brief Test build: data, covers, springs and drawing that the three looks share
 * @ingroup menu
 */

#ifdef FEATURE_LOOK

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "browser_entry.h"
#include "browser_grid.h"
#include "cover_pack.h"
#include "game_name.h"
#include "look_internal.h"
#include "path.h"

#define COVERS (30)

typedef struct { int game; surface_t *image; uint32_t used; } cover_t;

static const struct { const char *name; } fonts[] = {
    [F_ANTON26] = { "anton26" }, [F_ANTON40] = { "anton40" }, [F_ANTON60] = { "anton60" },
    [F_BARLOW17] = { "barlow17" }, [F_BARLOW20] = { "barlow20" }, [F_BARLOWB22] = { "barlowb22" },
    [F_ROUND15] = { "round15" }, [F_ROUND17] = { "round17" }, [F_ROUND24] = { "round24" },
    [F_HAND22] = { "hand22" }, [F_PASSION21] = { "passion21" }, [F_PASSION30] = { "passion30" }, [F_ALFA16] = { "alfa16" },
};

static const look_t *const looks[] = { &look_atomic, &look_store, &look_poster };
static bool ready = false;
static rdpq_font_t *loaded[F_COUNT];
static cover_t covers[COVERS];
static uint32_t frame;
static uint16_t *colors;        // One of each game of the library, 0 if its cover was not read yet
static bool can_load;
static entry_t *known_list;
static int known_count;
static int *entry_games;
static uint32_t last_ticks;
float look_dt = 0.016f;
float look_time = 0.0f;

void look_init (menu_t *menu) {
    uint32_t now = TICKS_READ();
    look_dt = fminf(0.05f, TICKS_DISTANCE(last_ticks, now) / (float)TICKS_PER_SECOND);
    last_ticks = now;
    look_time += look_dt;
    frame++;
    can_load = true;
    cover_pack_open(menu->storage_prefix);
    if (ready) {
        return;
    }
    ready = true;
    for (int i = 0; i < COVERS; i++) {
        covers[i].game = -1;
    }
    colors = calloc(library_index_count() + 1, sizeof(*colors));
    for (int i = F_FIRST; i < F_COUNT; i++) {
        char path[48];
        snprintf(path, sizeof(path), "rom:/%s.font64", fonts[i].name);
        loaded[i] = rdpq_font_load(path);
        rdpq_font_style(loaded[i], C_WHITE, &(rdpq_fontstyle_t) { .color = RGBA32(255, 255, 255, 255) });
        rdpq_font_style(loaded[i], C_DARK, &(rdpq_fontstyle_t) { .color = RGBA32(22, 18, 24, 255) });
        rdpq_font_style(loaded[i], C_DIM, &(rdpq_fontstyle_t) { .color = RGBA32(178, 178, 190, 255) });
        rdpq_font_style(loaded[i], C_INK, &(rdpq_fontstyle_t) { .color = RGBA32(36, 52, 120, 255) });
        rdpq_font_style(loaded[i], C_RED, &(rdpq_fontstyle_t) { .color = RGBA32(200, 32, 36, 255) });
        rdpq_font_style(loaded[i], C_YELLOW, &(rdpq_fontstyle_t) { .color = RGBA32(255, 214, 64, 255) });
        rdpq_text_register_font(i, loaded[i]);
    }
}

void *look_asset (const char *name) {
    char path[48];
    snprintf(path, sizeof(path), "rom:/%s.tex", name);
    int size;
    void *cached = asset_load(path, &size);
    void *data = malloc_uncached_aligned(16, size);
    memcpy(data, cached, size);
    free(cached);
    return data;
}

color_t look_mix (color_t a, color_t b, float t) {
    return RGBA32(a.r + ((b.r - a.r) * t), a.g + ((b.g - a.g) * t), a.b + ((b.b - a.b) * t), 255);
}

color_t look_fade_to (color_t color) {
    static float now[3];
    static bool started = false;
    const float to[3] = { color.r, color.g, color.b };
    for (int i = 0; i < 3; i++) {
        now[i] = started ? now[i] + ((to[i] - now[i]) * fminf(1.0f, look_dt * 7.0f)) : to[i];
    }
    started = true;
    return RGBA32(now[0], now[1], now[2], 255);
}

float look_luma (color_t c) {
    return ((c.r * 0.30f) + (c.g * 0.59f) + (c.b * 0.11f)) / 255.0f;
}

uint32_t look_hash (const char *s) {
    uint32_t h = 2166136261u;
    while (*s) {
        h = (h ^ (uint8_t)*s++) * 16777619u;
    }
    return h ^ (h >> 13);
}

/** The color that stands out most: the fullest of 12 hues, weighted by how strong it is. */
static color_t find_color (const surface_t *image) {
    float sum[12][4] = { 0 };
    // American boxes all have the same red strip at the right
    int right = image->width > image->height ? image->width * 3 / 4 : image->width - 4;
    for (int y = 4; y < image->height - 4; y += 3) {
        const uint16_t *line = (uint16_t *)((uint8_t *)image->buffer + (y * image->stride));
        for (int x = 4; x < right; x += 3) {
            color_t c = color_from_packed16(line[x]);
            int high = MAX(c.r, MAX(c.g, c.b)), low = MIN(c.r, MIN(c.g, c.b)), range = high - low;
            if (range < 40) {
                continue;
            }
            float hue = high == c.r ? (float)(c.g - c.b) / range : high == c.g ? 2.0f + ((float)(c.b - c.r) / range) : 4.0f + ((float)(c.r - c.g) / range);
            int bin = ((int)((hue + 6.25f) * 2.0f)) % 12;
            float weight = range;
            sum[bin][0] += c.r * weight;
            sum[bin][1] += c.g * weight;
            sum[bin][2] += c.b * weight;
            sum[bin][3] += weight;
        }
    }
    int best = 0;
    for (int i = 1; i < 12; i++) {
        best = sum[i][3] > sum[best][3] ? i : best;
    }
    const float *s = sum[best];
    if (s[3] < 6000.0f) {
        return RGBA32(104, 110, 128, 255);
    }
    float r = s[0] / s[3], g = s[1] / s[3], b = s[2] / s[3];
    float high = fmaxf(r, fmaxf(g, b)), low = fminf(r, fminf(g, b));
    float scale = 196.0f / (high - (low * 0.6f));
    return RGBA32((r - (low * 0.6f)) * scale, (g - (low * 0.6f)) * scale, (b - (low * 0.6f)) * scale, 255);
}

surface_t *look_cover (int game) {
    if (game < 0) {
        return NULL;
    }
    cover_t *slot = &covers[0];
    for (int i = 0; i < COVERS; i++) {
        if (covers[i].game == game) {
            covers[i].used = frame;
            return covers[i].image;
        }
        if (covers[i].game < 0 || (slot->game >= 0 && covers[i].used < slot->used)) {
            slot = &covers[i];
        }
    }
    // One per frame, and never one that this frame or the one on the screen may still use
    if (!can_load || (slot->game >= 0 && slot->used + 4 > frame)) {
        return NULL;
    }
    can_load = false;
    if (slot->image) {
        browser_grid_cover_free(slot->image);
    }
    *slot = (cover_t) { .game = game, .used = frame, .image = cover_pack_load(library_index_text(library_index_get(game)->path)) };
    if (slot->image) {
        cover_pack_wait(slot->image);
    }
    if (!colors[game]) {
        colors[game] = slot->image ? color_to_packed16(find_color(slot->image)) : 1;
    }
    return slot->image;
}

color_t look_color (int game, const char *name) {
    if (game >= 0 && colors[game] > 1) {
        return color_from_packed16(colors[game]);
    }
    static const color_t plain[] = { { 118, 74, 190, 255 }, { 44, 128, 196, 255 }, { 46, 148, 96, 255 }, { 206, 96, 40, 255 }, { 190, 48, 70, 255 }, { 96, 104, 124, 255 } };
    return game >= 0 ? RGBA32(96, 100, 116, 255) : plain[look_hash(name) % 6];
}

int look_entry_game (menu_t *menu, int index) {
    if (known_list != menu->browser.list || known_count != menu->browser.entries) {
        known_list = menu->browser.list;
        known_count = menu->browser.entries;
        entry_games = realloc(entry_games, (known_count + 1) * sizeof(int));
        for (int i = 0; i < known_count; i++) {
            entry_games[i] = -1;
            if (browser_entry_is_game(&known_list[i])) {
                path_t *path = path_clone_push(menu->browser.directory, known_list[i].name);
                entry_games[i] = library_index_find(path_get(path), 0);
                path_free(path);
            }
        }
    }
    return entry_games[index];
}

void look_step (spring_t *s, float target, float stiffness, float damping) {
    // Small steps, so that it moves the same at 30 and 60 fps
    if (!s->started) {
        *s = (spring_t) { .value = target, .started = true };
    }
    for (float left = look_dt; left > 0.0f; left -= 0.004f) {
        float dt = fminf(left, 0.004f);
        s->speed += (((target - s->value) * stiffness) - (s->speed * damping)) * dt;
        s->value += s->speed * dt;
    }
}

float look_scroll (spring_t *scroll, int count, int selected, float row, float height) {
    static int top;
    int visible = height / row;
    if (selected < top + 2) {
        top = selected - 2;
    }
    if (selected > top + visible - 3) {
        top = selected - visible + 3;
    }
    top = MAX(0, MIN(top, count - visible));
    if (fabsf(scroll->value - (top * row)) > height) {
        scroll->started = false;
    }
    look_step(scroll, top * row, 420.0f, 41.0f);
    return scroll->value;
}

void look_text (int font, int color, rdpq_align_t align, float x, float y, int width, const char *text) {
    char *escaped = ui_components_text_escape(text);
    const char *shown = escaped ? escaped : text;
    int length = strlen(shown);
    rdpq_paragraph_t *p = rdpq_paragraph_build(&(rdpq_textparms_t) {
        .style_id = color, .width = width, .align = align, .disable_aa_fix = true,
    }, font, shown, &length);
    if (p->bbox.x1 - p->bbox.x0 > width) {
        rdpq_paragraph_free(p);
        length = strlen(shown);
        p = rdpq_paragraph_build(&(rdpq_textparms_t) {
            .style_id = color, .width = width, .wrap = WRAP_ELLIPSES, .disable_aa_fix = true,
        }, font, shown, &length);
    }
    rdpq_paragraph_render(p, floorf(x), floorf(y));
    rdpq_paragraph_free(p);
    free(escaped);
}

void look_textf (int font, int color, rdpq_align_t align, float x, float y, int width, const char *format, ...) {
    char text[160];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    look_text(font, color, align, x, y, width, text);
}

int look_text_wrap (int font, int color, rdpq_align_t align, float x, float y, int width, int height, int spacing, const char *text) {
    char *escaped = ui_components_text_escape(text);
    const char *shown = escaped ? escaped : text;
    int length = strlen(shown);
    // One line that fits needs no room for the three dots
    bool one_line = look_width(font, shown) <= width;
    rdpq_paragraph_t *p = rdpq_paragraph_build(&(rdpq_textparms_t) {
        .style_id = color, .width = width, .height = height, .align = align, .wrap = one_line ? WRAP_NONE : WRAP_WORD, .line_spacing = spacing, .disable_aa_fix = true,
    }, font, shown, &length);
    if (x >= 0) {
        rdpq_paragraph_render(p, floorf(x), floorf(y));
    }
    int below = p->bbox.y1;
    rdpq_paragraph_free(p);
    free(escaped);
    return below;
}

int look_width (int font, const char *text) {
    int length = strlen(text);
    rdpq_paragraph_t *p = rdpq_paragraph_build(&(rdpq_textparms_t) { 0 }, font, text, &length);
    int width = p->advance_x;
    rdpq_paragraph_free(p);
    return width;
}

void look_rect (float x0, float y0, float x1, float y1, color_t color) {
    rdpq_set_mode_fill(color);
    rdpq_fill_rectangle((int)x0, (int)y0, (int)x1, (int)y1);
}

void look_glass (float x0, float y0, float x1, float y1, color_t color) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(color);
    rdpq_fill_rectangle(x0, y0, x1, y1);
}

void look_quad (const float p[8], color_t a, color_t b, color_t c, color_t d) {
    float v[4][6];
    color_t colors4[4] = { a, b, c, d };
    for (int i = 0; i < 4; i++) {
        v[i][0] = p[i * 2];
        v[i][1] = p[(i * 2) + 1];
        v[i][2] = colors4[i].r / 255.0f;
        v[i][3] = colors4[i].g / 255.0f;
        v[i][4] = colors4[i].b / 255.0f;
        v[i][5] = colors4[i].a / 255.0f;
    }
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_dithering(DITHER_BAYER_BAYER);
    if (a.a < 255 || b.a < 255 || c.a < 255 || d.a < 255) {
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    } else {
        rdpq_mode_antialias(AA_NONE);
    }
    rdpq_triangle(&TRIFMT_SHADE, v[0], v[1], v[2]);
    rdpq_triangle(&TRIFMT_SHADE, v[0], v[2], v[3]);
}

void look_image (const surface_t *image, float x, float y, float width, float height, float angle) {
    // Around the center. Small enough to fit is not needed, the scissor cuts it.
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_tex_blit(image, x, y, &(rdpq_blitparms_t) {
        .cx = image->width / 2, .cy = image->height / 2, .theta = angle, .filtering = true,
        .scale_x = width / image->width, .scale_y = height / image->height,
    });
}

void look_tint (const surface_t *image, float x, float y, float sx, float sy, color_t dark, color_t light) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, TEX0)));
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_set_prim_color(light);
    rdpq_set_env_color(dark);
    rdpq_tex_blit(image, x, y, &(rdpq_blitparms_t) { .scale_x = sx, .scale_y = sy, .filtering = true });
}

void look_box (const surface_t *image, color_t color, float x, float y, float width_px, float yaw, float pitch, float roll) {
    float w = image ? image->width : 138, h = image ? image->height : 100;
    float hx = width_px / 480.0f, hy = hx * h / w, hz = hx * 0.17f;
    pose_t pose = scene3d_pose(yaw, pitch, roll, scene3d_from_screen(x, y), 1.0f);
    scene3d_set_material(&(material_t) { .ambient = 0.46f, .diffuse = 0.62f, .shine = 0.12f, .sharpness = 5 });
    scene3d_begin_plain();
    color_t side = look_mix(color, RGBA32(0, 0, 0, 255), 0.18f);
    #define SIDE(nx, ny, nz, ...) scene3d_polygon(&pose, (vec3_t[]) { __VA_ARGS__ }, 4, (vec3_t) { nx, ny, nz }, side)
    SIDE(-1, 0, 0, { -hx, hy, -hz }, { -hx, -hy, -hz }, { -hx, -hy, hz }, { -hx, hy, hz });
    SIDE(1, 0, 0, { hx, hy, hz }, { hx, -hy, hz }, { hx, -hy, -hz }, { hx, hy, -hz });
    SIDE(0, 1, 0, { -hx, hy, -hz }, { -hx, hy, hz }, { hx, hy, hz }, { hx, hy, -hz });
    SIDE(0, -1, 0, { -hx, -hy, hz }, { -hx, -hy, -hz }, { hx, -hy, -hz }, { hx, -hy, hz });
    if (!image) {
        SIDE(0, 0, 1, { -hx, hy, hz }, { -hx, -hy, hz }, { hx, -hy, hz }, { hx, hy, hz });
        return;
    }
    #undef SIDE
    scene3d_begin_images();
    scene3d_image(&pose, (vec3_t[]) { { -hx, hy, hz }, { hx, hy, hz }, { -hx, -hy, hz } }, (vec3_t) { 0, 0, 1 }, image, 0, 0, w, h);
}

void look_facts (int game, char *out, size_t size) {
    const library_game_t *info = library_index_get(game);
    int length = info->year ? snprintf(out, size, "%d", info->year) : 0;
    if (info->players_max) {
        length += snprintf(out + length, size - length, info->players_max > 1 ? "%s%d-%d players" : "%s%d player",
            length ? " " : "", info->players_min, info->players_max);
    }
    out[length] = '\0';
}

void look_kind (int game, char *out, size_t size) {
    const library_game_t *info = library_index_get(game);
    const char *genres = library_index_text(info->genres), *developer = library_index_text(info->developer);
    snprintf(out, size, "%s%s%s", genres, genres[0] && developer[0] ? " by " : "", developer);
}

int look_open_game (menu_t *menu) {
    return library_index_find(path_get(menu->load.rom_path), menu->load.rom_info.check_code);
}

void look_draw_list (menu_t *menu, surface_t *display) {
    look_init(menu);
    rdpq_attach(display, NULL);
    look_screen_list(looks[FEATURE_LOOK - 1], menu);
    rdpq_detach_show();
}

void look_draw_discover (menu_t *menu, surface_t *display, const look_row_t *rows, int count, int selected) {
    look_init(menu);
    rdpq_attach(display, NULL);
    look_screen_discover(looks[FEATURE_LOOK - 1], rows, count, selected);
    rdpq_detach_show();
}

void look_draw_game (menu_t *menu, surface_t *display) {
    look_init(menu);
    rdpq_attach(display, NULL);
    look_screen_game(looks[FEATURE_LOOK - 1], look_open_game(menu));
    rdpq_detach_show();
}

#endif
