/**
 * @file look_poster.c
 * @brief Poster: huge type on flat color from the cover, with the art tilted off the edge
 * @ingroup menu
 */

#include <ctype.h>
#include <math.h>
#include <string.h>

#include "../canvas.h"
#include "../cover_pack.h"
#include "../library_index.h"
#include "../player_tile.h"
#include "../ui_components/constants.h"
#include "look_draw.h"
#include "look_labels.h"
#include "poster_art.h"
#include "poster_type.h"
#include "utils/utils.h"

enum { BODY, NARROW, TITLE, LARGE };
enum { QUIET_ON_BRIGHT = STL_DARK + 1, QUIET_ON_COLOR, STYLES };
enum { AUTO = STYLES, AUTO_FACT, AUTO_QUIET, ON_BAR };     // See ink()

#define FOOTER_Y        (424)
#define DISCOVER_Y      (368)       // The black part of Discover
#define HEAD_Y          (48)        // Plain screens are black below this
#define STRIP_Y         (20)        // Above pages without a title
#define EDGE_LEAN       (104)       // The black side starts further left at the footer than at the top
#define EDGE_LIST       (508)
#define EDGE_GAME       (396)
#define TILT            (0.10f)
#define GRID_Y          (52)
#define GRID_NAME_Y     (420)       // Lower edge of the name below the grid
#define PAPER           (12)        // White around the art, both sides
#define BAND            (48)        // The ground changes its color in bands from the top down
#define SWAP_SECONDS    (0.13f)
#define SWAP_WAIT       (0.20f)     // While scrolling, the color stays. With the time above, there are at most 3 changes per second.

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(16, 8, 16, 255), charcoal = RGBA32(56, 48, 64, 255);

static look_screen_t screen = LOOK_SCREENS;
static float screen_for;            // Seconds since it was opened
static const color_t red = RGBA32(200, 32, 24, 255);        // As in the palette
static color_t ground = red, next;
static float swap_y = -1.0f;        // Above this is the next color already
static float wanted_for;
static bool list_moves;
static spring_t edge = { .value = EDGE_LIST };

/* Colors */

static float channel (int c) {
    float v = c / 255.0f;
    return v * v;       // Close enough to the curve of a screen
}

/** From 1, the same, to 21. */
static float contrast (color_t a, color_t b) {
    float la = (0.2126f * channel(a.r)) + (0.7152f * channel(a.g)) + (0.0722f * channel(a.b)) + 0.05f;
    float lb = (0.2126f * channel(b.r)) + (0.7152f * channel(b.g)) + (0.0722f * channel(b.b)) + 0.05f;
    return la > lb ? la / lb : lb / la;
}

/** Needs black text. One of both is always readable. */
static bool is_bright (color_t c) {
    return contrast(c, white) < 4.2f;
}

/** As strong as print. A bright color stays bright. */
static color_t print_color (color_t c) {
    if (!is_bright(c)) {
        return c;
    }
    float scale = 240.0f / MAX(c.r, MAX(c.g, c.b));
    return RGBA32(c.r * scale, c.g * scale, c.b * scale, 255);
}

static bool is_same (color_t a, color_t b) {
    return color_to_packed32(a) == color_to_packed32(b);
}

/** The cover isn't read yet, so its color isn't known. */
static bool is_waiting (int game, const surface_t *cover, color_t color) {
    return game >= 0 && !cover && is_same(color, RGBA32(96, 100, 116, 255));
}

static color_t get_ground (float y) {
    return y < swap_y ? next : ground;
}

static color_t get_ink (float y) {
    return is_bright(get_ground(y)) ? black : white;
}

/** The shared parts have the color of the poster too. */
static void set_palette (void) {
    ui_theme_palette_t palette = look_poster.palette;
    bool bright = is_bright(ground);
    color_t dark = bright ? RGBA32(88, 80, 96, 255) : ground;       // For white text
    palette.file_list_highlight = palette.context_menu_highlight = palette.tab_active_bg = dark;
    palette.progress_done = palette.scrollbar_position = bright ? ground : white;
    ui_components_set_palette(&palette);
}

/** The next poster is put over the old one once the selection stays. */
static void want_color (color_t cover, bool is_known) {
    color_t color = print_color(cover);
    if (!is_known || is_same(color, ground) || swap_y >= 0.0f) {
        wanted_for = 0.0f;
        return;
    }
    wanted_for = is_same(color, next) ? wanted_for + look_dt : 0.0f;
    next = color;
    if (wanted_for > SWAP_WAIT) {
        swap_y = 0.0f;
    }
}

static void end_swap (void) {
    if (swap_y >= 0.0f) {
        ground = next;
        swap_y = -1.0f;
        set_palette();
    }
}

/* Shapes */

typedef struct {
    float corners[8];
    color_t color;
} slab_t;

static void draw_slab (const void *data, const area_t *clip) {
    const slab_t *it = data;
    const float *c = it->corners;
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_set_prim_color(it->color);
    rdpq_triangle(&TRIFMT_FILL, &c[0], &c[2], &c[4]);
    rdpq_triangle(&TRIFMT_FILL, &c[0], &c[4], &c[6]);
}

/** Four corners, clockwise from the upper left one. */
static void slab (float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, color_t color) {
    slab_t it = { { x0, y0, x1, y1, x2, y2, x3, y3 }, color };
    canvas_custom(poster_bounds(it.corners), draw_slab, &it, sizeof(it));
}

/** The right side is slanted, the left one too if `both`. */
static void bar (area_t a, float lean, bool both, color_t color) {
    slab(a.x0 + (both ? lean : 0), a.y0, a.x1 + lean, a.y0, a.x1, a.y1, a.x0, a.y1, color);
}

/** Turned around its middle. */
static void sheet (float x, float y, float w, float h, float angle, color_t color) {
    slab_t it = { .color = color };
    poster_turn(it.corners, x, y, w, h, angle);
    canvas_custom(poster_bounds(it.corners), draw_slab, &it, sizeof(it));
}

typedef struct {
    float outer[8], inner[8];
} rim_t;

static void draw_rim (const void *data, const area_t *clip) {
    const rim_t *it = data;
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_set_prim_color(white);
    for (int i = 0; i < 4; i++) {
        const int a = i * 2, b = (i + 1) % 4 * 2;
        rdpq_triangle(&TRIFMT_FILL, &it->outer[a], &it->outer[b], &it->inner[b]);
        rdpq_triangle(&TRIFMT_FILL, &it->outer[a], &it->inner[b], &it->inner[a]);
    }
}

/** The white paper around a picture of this size. What the picture covers isn't drawn, apart from a small edge. */
static void rim (float x, float y, float w, float h, float paper, float angle) {
    const float edge = 6;
    rim_t it;
    poster_turn(it.outer, x, y, w + paper, h + paper, angle);
    poster_turn(it.inner, x, y, w - edge, h - edge, angle);
    canvas_custom(poster_bounds(it.outer), draw_rim, &it, sizeof(it));
}

typedef struct {
    float x, y, size;
    color_t color;
} star_t;

static void draw_star (const void *data, const area_t *clip) {
    const star_t *it = data;
    static float shape[10][2];      // With a size of 1
    if (shape[0][1] == 0.0f) {
        for (int i = 0; i < 10; i++) {
            float r = i & 1 ? 0.42f : 1.0f, a = i * (float)M_PI / 5;
            shape[i][0] = sinf(a) * r;
            shape[i][1] = -cosf(a) * r;
        }
    }
    float middle[2] = { it->x, it->y }, points[10][2];
    for (int i = 0; i < 10; i++) {
        points[i][0] = it->x + (shape[i][0] * it->size);
        points[i][1] = it->y + (shape[i][1] * it->size);
    }
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_set_prim_color(it->color);
    for (int i = 0; i < 10; i++) {
        rdpq_triangle(&TRIFMT_FILL, middle, points[i], points[(i + 1) % 10]);
    }
}

static void star (float x, float y, float size, color_t color) {
    star_t it = { x, y, size, color };
    canvas_custom(look_area(x - size - 1, y - size - 1, (size * 2) + 2, (size * 2) + 2), draw_star, &it, sizeof(it));
}

static void draw_poster_name (const char *name, float x, float y, float w, float h, float angle, float visible, bool is_dark) {
    const poster_block_t *block = poster_lay_out(name, visible - (w * 0.12f), h * 0.84f, h * 0.5f);
    if (block) {
        poster_block(block, x + (w * 0.06f) - (w / 2), y - (block->height / 2), x, y, 1.0f, angle, is_dark ? black : white, POSTER_LINES);
    } else {
        const type_t *type = w > 150 ? &look_poster.title : &look_poster.body;
        look_text_block(type, is_dark ? STL_DARK : STL_DEFAULT, x - (w / 2) + 12, y - (h / 2) + 12, visible - 24, h - 24, name);
    }
}

/** Without a cover, the name makes the poster. `visible` is how much of the width is on the screen. */
static void draw_name_poster (const char *name, color_t color, float x, float y, float w, float h, float angle, float visible) {
    color = print_color(color);
    bool bright = is_bright(color);
    color = look_mix(color, black, bright ? 0.16f : 0.25f);     // Not the color of the ground
    sheet(x, y, w, h, angle, color);
    if (screen == LOOK_GAME) {
        return;     // The name is printed over it
    }
    draw_poster_name(name, x, y, w, h, angle, visible, bright);
}

/* Screens */

static void draw_ground (int width, int height) {
    for (int y = 0; y < height; y += BAND) {
        look_rect((area_t) { 0, y, width, MIN(y + BAND, height) }, get_ground(y));
    }
}

static void background (look_screen_t which) {
    screen_for += look_dt;
    if (which != screen) {
        screen = which;
        screen_for = 0.0f;
        if (which == LOOK_PLAIN) {
            end_swap();
        }
    }
    if (swap_y >= 0.0f) {
        swap_y += look_dt * 480.0f / SWAP_SECONDS;
        if (swap_y >= 480.0f) {
            end_swap();
        }
    }
    switch (which) {
        case LOOK_LIST:
        case LOOK_GAME:
            look_step(&edge, which == LOOK_LIST ? EDGE_LIST : EDGE_GAME, 700, 53);
            const int x = edge.value;
            draw_ground(EDGE_LIST, FOOTER_Y);
            slab(x, 0, x, 0, x, FOOTER_Y, x - EDGE_LEAN, FOOTER_Y, black);
            look_rect((area_t) { x, 0, 640, FOOTER_Y }, black);
            look_rect((area_t) { 0, FOOTER_Y, 640, 480 }, black);
            break;
        case LOOK_GRID:
            draw_ground(640, FOOTER_Y);
            look_rect((area_t) { 0, FOOTER_Y, 640, 480 }, black);
            break;
        case LOOK_DISCOVER:
            draw_ground(640, DISCOVER_Y + 8);
            slab(0, DISCOVER_Y + 8, 640, DISCOVER_Y - 8, 640, DISCOVER_Y + 8, 0, DISCOVER_Y + 8, black);
            look_rect((area_t) { 0, DISCOVER_Y + 8, 640, 480 }, black);
            break;
        default:
            look_rect((area_t) { 0, 0, 640, 480 }, black);
            break;
    }
}

static bool is_on_black (float x, float y) {
    switch (screen) {
        case LOOK_LIST:
        case LOOK_GAME: return y >= FOOTER_Y || x >= edge.value - (y * EDGE_LEAN / FOOTER_Y);
        case LOOK_GRID: return y >= FOOTER_Y;
        case LOOK_DISCOVER: return y >= DISCOVER_Y;
        default: return y >= HEAD_Y;
    }
}

static bool yellow_can_be_read (float x, float y) {
    return is_on_black(x, y) || contrast(get_ground(y), look_poster.colors[STL_YELLOW]) >= 4.5f;
}

/** Text on the ground is black or white, whatever can be read. */
static int ink (int color, float x, float y) {
    if (color < AUTO) {
        return color;
    }
    bool bright = !is_on_black(x, y) && is_bright(get_ground(y));
    switch (color) {
        case AUTO: return bright ? STL_DARK : STL_DEFAULT;
        case AUTO_FACT: return bright ? STL_DARK : yellow_can_be_read(x, y) ? STL_YELLOW : STL_DEFAULT;
        case AUTO_QUIET: return bright ? QUIET_ON_BRIGHT : is_on_black(x, y) ? STL_GRAY : QUIET_ON_COLOR;
        default: return bright ? STL_DEFAULT : STL_DARK;
    }
}

static void panel (area_t a, look_panel_t kind) {
    switch (kind) {
        case PANEL_PAGE:
            // Below tabs. Without them, the title draws it.
            look_rect((area_t) { 0, 0, 640, a.y0 < HEAD_Y ? STRIP_Y : HEAD_Y }, ground);
            break;
        case PANEL_ACTIONS:
            look_rect((area_t) { 0, a.y0 - 2, 640, a.y0 }, charcoal);
            break;
        case PANEL_DIALOG: {
            const float x0 = a.x0 - 8, x1 = a.x1 + 18, y0 = a.y0 - 12, y1 = a.y1 + 10, lean = 12;
            slab(x0 + 10, y0 + 10, x1 + 10, y0 + 10, x1 + 10 - lean, y1 + 10, x0 + 10 - lean, y1 + 10, ground);
            slab(x0 - 8, y0, x1, y0, x1 - lean, y1, x0 - 8 - lean, y1, white);
            slab(x0, y0, x1, y0, x1 - lean, y1, x0 - lean, y1, black);
            break;
        }
        case PANEL_ERROR:
            slab(0, a.y0 - 20, 640, a.y0 - 44, 640, a.y1 + 20, 0, a.y1 + 44, RGBA32(248, 200, 32, 255));
            break;
        default:
            break;
    }
}

static void tab (area_t a, bool selected) {
    if (selected) {
        look_rect((area_t) { a.x0, a.y1 - 4, a.x1, a.y1 - 1 }, get_ink(a.y1));
    }
}

static void selection (area_t a, float speed) {
    bar((area_t) { a.x0 - 6, a.y0, a.x1 - 2, a.y1 }, 5, true, white);
}

static void row (look_row_t *r) {
    list_moves = r->moves;
    float middle = r->y + (r->h / 2);
    color_t under = get_ground(middle), on = get_ink(middle);
    if (r->selected) {
        // The name and the time always fit in it.
        float h = fmaxf(34, r->h);
        bar(look_area(-20, middle - (h / 2), r->x + r->w + 28 - (8 * fmaxf(0.0f, 1.0f - r->out)), h), 10, false, on);
        r->detail_color = ON_BAR;
        r->ground = on;
    } else if (r->bar > 0) {
        bar(look_area(-8, r->y + 1, 8 + r->x + (r->w * r->bar), r->h - 3), 6, false, look_mix(under, is_bright(under) ? white : black, 0.28f));
    }
    if (r->is_favorite) {
        star(r->text_x + 8, middle, 9, r->selected ? under : on);
        r->text_x += 22;
    }
}

/** While the list scrolls, and after that until the next color. */
static color_t get_row_ground (const look_row_t *r) {
    static color_t scrolled;
    if (r->moves) {
        scrolled = ground;
    }
    return swap_y < 0.0f && r->bar <= 0 && is_same(scrolled, ground) ? ground : RGBA32(0, 0, 0, 0);
}

static void key (area_t a, color_t color, bool round) {
    static const uint8_t edge[] = { 6, 4, 3, 2, 1, 1 };
    color_t below = get_ground(a.y0);
    if (a.y0 < FOOTER_Y && abs(color.r - below.r) + abs(color.g - below.g) + abs(color.b - below.b) < 120) {
        color = look_mix(color, black, 0.55f);      // START on red
    }
    if (!round) {
        bar((area_t) { a.x0 - 1, a.y0, a.x1 - 1, a.y1 }, 3, true, color);
        return;
    }
    const int edges = sizeof(edge);
    for (int i = 0; i < edges; i++) {
        look_rect((area_t) { a.x0 + edge[i], a.y0 + i, a.x1 - edge[i], a.y0 + i + 1 }, color);
        look_rect((area_t) { a.x0 + edge[i], a.y1 - i - 1, a.x1 - edge[i], a.y1 - i }, color);
    }
    look_rect((area_t) { a.x0, a.y0 + edges, a.x1, a.y1 - edges }, color);
}

/** From `distance` to 0 when a screen opens, faster and faster. */
static float fly_in (float after, float distance) {
    float done = fmaxf(0.0f, fminf(1.0f, (screen_for - after) / 0.12f));
    return distance * (1.0f - (done * done));
}

static void button (area_t a, bool selected) {
    float x = fly_in((a.y0 - look_poster.buttons.y) * 0.0006f, 320);
    bar(look_area(a.x0 + x, a.y0, a.x1 - a.x0 - 8, a.y1 - a.y0), 8, true, selected ? white : charcoal);
}

typedef struct {
    cartridge_t cartridge;
    float x, y, w, h, angle, dim;
    color_t color;
} plates_t;

static void draw_plates (const void *data, const area_t *clip) {
    const plates_t *it = data;
    const look_shape_t *shape = look_cartridge_shape(it->cartridge);
    float w = fminf(it->w * 0.86f, it->h * 0.94f / shape->height), h = w * shape->height, c = cosf(it->angle), s = sinf(it->angle);
    slab_t slab = { .color = look_mix(it->color, black, 0.55f + it->dim) };
    poster_turn(slab.corners, it->x, it->y, it->w, it->h, it->angle);
    draw_slab(&slab, clip);
    for (int i = 0; i < shape->count; i++) {
        const look_plate_t *p = &shape->plates[i];
        slab.color = look_mix(it->color, black, (p->kind == PLATE_BODY ? 0.25f : 0.42f) + it->dim);
        for (int j = 0; j < MAX(1, p->repeat); j++) {
            float dx = (((p->x0 + p->x1) / 200.0f) - 0.5f) * w, dy = (((p->y0 + p->y1) / 200.0f) + (j * p->step / 100.0f) - 0.5f) * h;
            poster_turn(slab.corners, it->x + (dx * c) + (dy * s), it->y + (dy * c) - (dx * s), (p->x1 - p->x0) * w / 100, (p->y1 - p->y0) * h / 100, it->angle);
            if (p->kind == PLATE_ARROW) {
                slab.corners[4] = slab.corners[6] = (slab.corners[4] + slab.corners[6]) / 2;
                slab.corners[5] = slab.corners[7] = (slab.corners[5] + slab.corners[7]) / 2;
            }
            draw_slab(&slab, clip);
        }
    }
}

/** Only the shape, because the name is printed over it. `dim` makes it darker. */
static void draw_other_cartridge (const look_art_t *a, float x, float y, float w, float h, float angle, float dim) {
    plates_t it = { a->cartridge, x, y, w, h, angle, dim, print_color(a->color) };
    float corners[8];
    poster_turn(corners, x, y, w, h, angle);
    canvas_custom(poster_bounds(corners), draw_plates, &it, sizeof(it));
}

static void draw_grid_cartridge (const look_art_t *a) {
    draw_other_cartridge(a, a->x, a->y, COVER_PACK_WIDTH, COVER_PACK_HEIGHT, 0.0f, 0.25f);
    draw_poster_name(a->name, a->x, a->y, COVER_PACK_WIDTH, COVER_PACK_HEIGHT, 0.0f, COVER_PACK_WIDTH, false);
}

/** Posters of games in the folder, the best one in front. */
static void draw_pile (const look_art_t *a, float slide) {
    static const struct { int16_t x, y; float angle; } places[LOOK_PILE] = { { -46, -58, TILT }, { 34, -134, -0.07f }, { -54, -126, 0.12f } };
    for (int i = LOOK_PILE - 1; i >= 0; i--) {
        const surface_t *cover = a->pile[i];
        if (!cover) {
            continue;
        }
        float x = a->x + places[i].x + (slide * (1.0f + (i * 0.3f))), y = a->y + places[i].y;
        float s = fminf(160.0f / cover->width, 116.0f / cover->height), w = cover->width * s, h = cover->height * s;
        rim(x, y, w, h, 9, places[i].angle);
        poster_picture(cover, false, false, x, y, w, h, places[i].angle);
    }
}

static void art (const look_art_t *a, look_screen_t where) {
    static float waiting_for = 0.0f;
    bool waits = is_waiting(a->game, a->cover, a->color);
    waiting_for = waits ? waiting_for + look_dt : 0.0f;
    want_color(a->color, !waits);
    // It hits its place and stays there.
    float slide = where == LOOK_GAME ? fly_in(0.0f, 1.0f) : fmaxf(0.0f, a->turn);
    float angle = TILT - (slide * 0.12f), x = a->x + (slide * 150), w = a->w;
    float h = a->cover ? w * a->cover->height / a->cover->width : w * 0.74f;
    if (where == LOOK_LIST && h > w) {
        x += 36;        // A tall box would cover a tab.
    }
    if (a->cover) {
        // The side of a box is so low that the name would cover it.
        float y = where == LOOK_GAME && h < 150 ? 104 : a->y - (h / 2);
        rim(x, y, w, h, PAPER, angle);
        poster_picture(a->cover, slide <= 0.0f, !list_moves, x, y, w, h, angle);
    } else if (a->pile[0]) {
        draw_pile(a, slide * 150);
    } else if (a->cartridge) {
        rim(x, a->y - (h / 2), w, h, PAPER, angle);
        draw_other_cartridge(a, x, a->y - (h / 2), w, h, angle, 0.0f);
    } else if (!waits || waiting_for > 0.4f) {
        draw_name_poster(a->name, a->color, x, a->y - (h / 2), w, h, angle, fminf(w, 616 - a->x + (w / 2)));
    }
    list_moves = false;
}

/** A poster with only the letter, over the art. */
static void letter (char c) {
    static const box_t middle = { 320, 326, 220, 220 };
    const box_t *place = screen == LOOK_GRID ? &middle : &look_poster.list_art;
    const char text[2] = { c, '\0' };
    float h = place->h + PAPER + 2, y = place->y - (place->h / 2), size = 176;
    color_t on = is_bright(ground) ? black : white;
    sheet(place->x, y, place->w + PAPER + 2, h, TILT, ground);
    poster_line(text, place->x - (screen == LOOK_GRID ? 0 : 38) - (poster_width(text) * size / 2), y - (size / 2), place->x, y, size, TILT, on);
}

/** Huge, dark, and cut by the edge of the screen: it is only there to look at. */
static void draw_behind (const char *text) {
    const poster_block_t *block = poster_lay_out(text, 2000, 150, 150);
    if (!block || block->count > 1) {
        return;
    }
    float size = fmaxf(80.0f, fminf(150.0f, 150.0f * 660 / (poster_width(block->lines[0].text) * 150)));
    canvas_set_clip(0, HEAD_Y + 8, 640, LAYOUT_ACTIONS_SEPARATOR_Y);
    poster_line(block->lines[0].text, 652 - (poster_width(block->lines[0].text) * size), LAYOUT_ACTIONS_SEPARATOR_Y + 8 - size, 0, 0, size, 0.0f, look_mix(black, ground, 0.18f));
    canvas_reset_clip();
}

static void head (const char *text) {
    look_rect((area_t) { 0, STRIP_Y, 640, HEAD_Y }, ground);
    draw_behind(text);
    const float x = VISIBLE_AREA_X0 + 4, width = VISIBLE_AREA_WIDTH - 8;
    const poster_block_t *block = poster_lay_out(text, width, 20, 20);
    if (block && block->count == 1 && block->height > 15) {
        poster_block(block, x, 44 - block->height, 0, 0, 1.0f, 0.0f, get_ink(0), POSTER_LINES);
    } else {
        type_t type = look_poster.tab_text;
        type.align = ALIGN_LEFT;
        look_text(&type, AUTO, x, 42, width, text);
    }
}

/** The name lands on the poster. */
static void game_name (const look_game_t *game) {
    const box_t *box = &look_poster.game_title;
    float bottom = box->y + box->h, left = fmaxf(0.0f, 1.0f - (screen_for / 0.11f)), scale = 1.0f + (0.5f * left * left);
    color_t under = get_ground(bottom), on = get_ink(bottom);
    bool bright = is_bright(under);
    const poster_block_t *block = poster_lay_out(game->title, box->w, box->h, 104);
    float height = 0;
    if (block) {
        height = block->height * scale;
        // Smooth letters of this size take the RDP most of a frame, so they come once nothing moves behind them, one line at a time.
        static float still_for = 0.0f;
        still_for = scale > 1.0f || fabsf(edge.value - EDGE_GAME) >= 1.0f ? 0.0f : still_for + look_dt;
        int rough_from = still_for / 0.06f;
        // White letters have a black edge, and black ones are on a strip of the ground. Both can be read on any art.
        for (int i = 0; bright && i < block->count; i++) {
            float y = bottom - height + (block->lines[i].y * scale), size = block->lines[i].size * scale;
            float right = box->x + (poster_width(block->lines[i].text) * size) + 16;
            slab(0, y - 8, right + 10, y - 8, right, y + size + 7, 0, y + size + 7, under);
        }
        if (!bright && scale <= 1.0f) {
            poster_block(block, box->x - 2, bottom - height - 2, 0, 0, scale, 0.0f, black, rough_from);
        }
        if (!bright && scale < 1.15f) {
            poster_block(block, box->x + 4, bottom - height + 4, 0, 0, scale, 0.0f, black, rough_from);
        }
        poster_block(block, box->x, bottom - height, 0, 0, scale, 0.0f, on, rough_from);
    } else {
        const type_t *type = &look_poster.big_title;
        height = look_text_block(type, AUTO, -1, 0, box->w, box->h, game->title);
        look_text_block(type, bright ? STL_DEFAULT : STL_DARK, box->x + 2, bottom - height + 2, box->w, box->h, game->title);
        look_text_block(type, AUTO, box->x, bottom - height, box->w, box->h, game->title);
    }
    if (game->is_favorite) {
        star(box->x + 16, bottom - height - 22, 17, on);
    }
    if (game->is_emulated && game->genre) {
        static const type_t system = LOOK_TYPE(NARROW, AUTO, .upper = true);
        look_text(&system, AUTO, box->x + (game->is_favorite ? 40 : 0), bottom - height - 12, box->w, game->genre);
    }
}

/** On a black corner it can be seen on any art. */
static void corner_star (float left, float bottom) {
    const float corner = 34;
    slab(left, bottom - corner, left, bottom - corner, left + corner, bottom, left, bottom, black);
    star(left + 11, bottom - 10, 9, look_poster.colors[STL_YELLOW]);
}

/* Discover: the selected cover is more than twice as large, and the others make room. */

#define TILE_WIDTH      (100)
#define TILE_HEIGHT     (74)
#define TILE_GAP        (8)         // Half of a cover is cut by the edge of the screen, not a small piece
#define TILE_GROWS      (1.2f)

static void draw_tile (int game, float x, float bottom, float grown, bool selected) {
    const char *name = library_index_text(library_index_get(game)->title);
    const surface_t *cover = look_cover(game);
    color_t color = look_color(game, name);
    // Whole pixels, so that it stands still at the end of a motion
    x = roundf(x);
    bottom = roundf(bottom);
    grown = roundf(grown * TILE_WIDTH) / TILE_WIDTH;
    float w = TILE_WIDTH * (1 + (TILE_GROWS * grown)), h = TILE_HEIGHT * (1 + (TILE_GROWS * grown));
    float angle = 0.03f * grown, middle = x + (w / 2);
    if (cover) {
        float s = fminf(w / cover->width, h / cover->height);
        w = cover->width * s;
        h = cover->height * s;
        if (selected) {
            rim(middle, bottom - (h / 2), w, h, 10, angle);
        }
        poster_picture(cover, selected && grown > 0.99f, true, middle, bottom - (h / 2), w, h, angle);
    } else if (look_cover_is_coming(game)) {
        sheet(middle, bottom - (h / 2), w, h, angle, look_mix(get_ground(bottom), black, 0.3f));
    } else {
        draw_name_poster(name, color, middle, bottom - (h / 2), w, h, angle, w);
    }
    if (look_is_favorite(game) && !selected) {
        // The large one has its star next to the facts.
        corner_star(middle - (w / 2), bottom);
    }
}

static float get_step (float grown) {
    return (TILE_WIDTH * (1 + (TILE_GROWS * grown))) + TILE_GAP + (6 * grown);
}

static float get_grown (float open, int index, float at) {
    return open * fmaxf(0.0f, 1.0f - fabsf(index - at));
}

/** In the free place over the small covers. */
static void draw_big_name (const char *name, float y) {
    const float x = 36 + get_step(1.0f), width = 604 - x, height = 76;
    const poster_block_t *block = poster_lay_out(name, width, height, 76);
    if (block) {
        poster_block(block, x, y + height - block->height, 0, 0, 1.0f, 0.0f, get_ink(y), POSTER_LINES);
    } else {
        look_text_block(&look_poster.big_title, AUTO, x, y, width, height, name);
    }
}

static void shelves (const look_shelf_t *shelves, int count, int first, int selected) {
    static spring_t open[2], scroll[2];
    static uint32_t shown[2];
    static const type_t small = LOOK_TYPE(NARROW, AUTO_QUIET);
    const look_t *look = &look_poster;
    float y = 54;
    int game = -1;
    for (int i = 0; i < count && i < 2; i++) {
        const look_shelf_t *shelf = &shelves[i];
        bool on = first + i == selected;
        uint32_t id = look_hash(shelf->title);
        if (shown[i] != id || screen_for == 0.0f) {
            scroll[i].started = false;      // Another shelf
            shown[i] = id;
        }
        look_step(&open[i], on, 1600, 76);
        look_step(&scroll[i], shelf->selected, 1600, 76);
        float is_open = fmaxf(0.0f, open[i].value), at = fmaxf(0.0f, scroll[i].value);
        float bottom = y + 32 + (TILE_HEIGHT * (1 + (TILE_GROWS * is_open)));
        char position[16];
        snprintf(position, sizeof(position), "%d/%d", shelf->selected + 1, shelf->count);
        int width = look_text(&look->heading, AUTO, 36, y + 24, 480, shelf->title);
        if (shelf->count > 0) {
            look_text(&small, AUTO_QUIET, 36 + width + 12, y + 24, 80, position);
        } else if (on) {
            draw_big_name(shelf->nothing, y + 34);
            look_text(&small, AUTO_QUIET, 36 + get_step(1.0f), y + 134, 604 - 36 - get_step(1.0f), shelf->nothing_more);
        }

        // The selected one is at the left, and the one before it leaves the screen there.
        int k = at;
        float x = 36 - ((at - k) * get_step(get_grown(is_open, k, at)));
        if (k > 0) {
            x -= get_step(0.0f);
            k--;
        }
        for (; k < shelf->count && x < 640; k++) {
            float grown = get_grown(is_open, k, at);
            draw_tile(shelf->games[k], x, bottom, grown, on && k == shelf->selected);
            x += get_step(grown);
        }
        if (on && shelf->count > 0) {
            game = shelf->games[shelf->selected];
            draw_big_name(library_index_text(library_index_get(game)->title), y + 34);
        }
        y = bottom + 10;
    }
    if (game < 0) {
        return;
    }
    const library_game_t *info = library_index_get(game);
    const char *name = library_index_text(info->title);
    color_t color = look_color(game, name);
    want_color(color, !is_waiting(game, look_cover(game), color));
    char facts[96];
    look_format_facts(facts, sizeof(facts), game);
    const char *genres = library_index_text(info->genres);
    size_t used = strlen(facts);
    snprintf(facts + used, sizeof(facts) - used, "%s%s", used && genres[0] ? ", " : "", genres);
    const box_t *about = &look->discover_about;
    int indent = 0;
    if (look_is_favorite(game)) {
        star(about->x + 8, about->y + 14, 9, look_poster.colors[STL_YELLOW]);
        indent = 22;
    }
    look_text(&look->fact, STL_YELLOW, about->x + indent, about->y + 22, about->w - indent, facts);
    look_text(&look->body, STL_DEFAULT, about->x, about->y + 44, about->w, library_index_text(info->hook));
}

/* The grid: covers in their own size on the color of the selected one, which comes out. */

#define GRID_TILES      (12)
#define STEP_WAIT       (0.2f)

static void draw_grid_cover (const look_grid_tile_t *tile, float x, float bottom, float out) {
    const surface_t *cover = tile->image;
    const float width = COVER_PACK_WIDTH, height = COVER_PACK_HEIGHT;
    float fit = fminf(width / cover->width, height / cover->height), s = fit * (1.0f + (0.17f * out));
    float w = roundf(cover->width * s), h = roundf(cover->height * s), angle = tile->is_gone ? 0.0f : 0.045f * out;
    float y = bottom - (height / 2);
    y = fmaxf(y, y + ((GRID_Y + (h / 2) - y + 4) * out));     // Below the tabs
    if (tile->is_selected) {
        rim(x, y, w, h, 10, angle);
    }
    poster_picture(cover, tile->is_selected && out >= 1.0f, true, x, y, w, h, angle);
    if (tile->is_gone) {
        look_glass(look_area(x - (w / 2), y - (h / 2), w, h), RGBA32(16, 8, 16, 176));
    }
    if (!tile->is_selected && look_is_favorite(tile->game)) {
        corner_star(x - (w / 2), y + (h / 2));
    }
}

static void draw_grid_name (const look_grid_tile_t *tile) {
    static const type_t small = LOOK_TYPE(BODY, AUTO_QUIET, .align = ALIGN_RIGHT);
    const int right = 602, height = 34;
    char text[48];
    snprintf(text, sizeof(text), "%s%s%s", tile->note, tile->note[0] && tile->detail[0] ? ", " : "", tile->detail);
    int x = 38, text_width = look_text_width(&small, text);
    look_text(&small, AUTO_QUIET, x, GRID_NAME_Y - 3, right - x, text);
    if (look_is_favorite(tile->game)) {
        star(x + 12, GRID_NAME_Y - 16, 13, get_ink(GRID_NAME_Y));
        x += 34;
    }
    int width = right - x - (text_width ? text_width + 14 : 0);
    const poster_block_t *block = poster_lay_out(tile->name, width, height, height);
    if (block && block->count == 1) {
        poster_block(block, x, GRID_NAME_Y - block->height, 0, 0, 1.0f, 0.0f, get_ink(GRID_NAME_Y), POSTER_LINES);
    } else {
        const type_t *large = &look_poster.big_title;
        look_text(look_text_width(large, tile->name) <= width ? large : &look_poster.title, AUTO, x, GRID_NAME_Y - 3, width, tile->name);
    }
}

static void color_from_tile (const look_grid_tile_t *tile, float shown_for) {
    static int index = -1;
    static const surface_t *image;
    static color_t color;
    static float still_for;
    static bool is_known;
    still_for += look_dt;
    if (index != tile->index || image != tile->image || shown_for == 0.0f) {
        index = tile->index;
        image = tile->image;
        still_for = 0.0f;
        is_known = false;
    }
    if (!is_known && still_for > 0.1f) {        // It takes too long to do it while scrolling.
        is_known = true;
        bool has_color = image && !tile->is_folder && surface_get_format(image) == FMT_RGBA16;
        color = has_color ? look_learn_color(tile->game, image) : look_color(-1, tile->name);
    }
    want_color(color, is_known && (image || !tile->is_loading || shown_for > 0.4f));
}

/** A button is held: the covers stay in their places, because several moving at once take too long. */
static bool is_scrolling (const look_grid_tile_t *tile) {
    static int index = -1;
    static float still_for;
    static bool is_fast;
    if (tile->is_selected) {
        still_for += look_dt;
        if (index != tile->index) {
            is_fast = still_for < STEP_WAIT;
            index = tile->index;
            still_for = 0.0f;
        } else if (still_for >= STEP_WAIT) {
            is_fast = false;
        }
    }
    return is_fast;
}

static void grid_tile (const look_grid_tile_t *tile, bool over) {
    static const type_t label = LOOK_TYPE(NARROW, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true);
    static struct { int index; float shown_for; spring_t out; } places[GRID_TILES];
    typeof(places[0]) *place = &places[tile->index % GRID_TILES];
    place->shown_for = tile->is_new ? 0.0f : place->shown_for + look_dt;
    if (place->index != tile->index || screen_for == 0.0f) {
        place->index = tile->index;
        place->shown_for = 0.0f;
        place->out = (spring_t) { .started = true };
    }
    if (is_scrolling(tile)) {
        place->out = (spring_t) { .started = true };
    } else {
        look_step(&place->out, tile->is_selected, 900, 58);
    }
    float out = fmaxf(0.0f, place->out.value);

    const int width = COVER_PACK_WIDTH, height = COVER_PACK_HEIGHT, label_height = 22;
    int middle_x = tile->place.x + (tile->place.width / 2), x = middle_x - (width / 2);
    int bottom = tile->place.y + tile->place.height, y = bottom - height;
    if (tile->is_selected) {
        color_from_tile(tile, place->shown_for);
        draw_grid_name(tile);
    }
    if (tile->image && !tile->is_folder) {
        draw_grid_cover(tile, middle_x, bottom, out);
        return;
    }
    if (tile->is_selected) {
        // While it scrolls, 2 pixels still show where it is.
        float frame = 4 + (6 * out);
        sheet(middle_x, y + (height / 2), width + frame, height + frame, 0.0f, white);
    }
    if (tile->image) {
        int shown = height - label_height;
        poster_picture(tile->image, false, true, middle_x, y + (shown / 2), width, shown, 0.0f);
        look_rect((area_t) { x, y + shown, x + width, bottom }, tile->is_selected ? white : black);
        look_text(&label, tile->is_selected ? STL_DARK : STL_DEFAULT, x + 4, bottom - 4, width - 8, tile->name);
    } else if (tile->is_loading && place->shown_for < 1.5f) {
        if (tile->is_selected) {
            rim(middle_x, y + (height / 2), width, height, 10, 0.0f);
        }
        look_rect((area_t) { x, y, x + width, bottom }, look_mix(get_ground(y + (height / 2)), black, 0.3f));
    } else if (tile->cartridge) {
        look_art_t game = { .name = tile->name, .color = look_color(-1, tile->name), .x = middle_x, .y = y + (height / 2), .cartridge = tile->cartridge };
        look_label_keep((area_t) { x, y, x + width, y + height }, color_to_packed32(game.color), draw_grid_cartridge, &game);
    } else {
        draw_name_poster(tile->name, look_color(-1, tile->name), middle_x, y + (height / 2), width, height, 0.0f, width);
    }
}

/** A small poster for each, and the screen takes the color of the selected one. */
static void player (const look_player_t *p) {
    static const type_t name = LOOK_TYPE(NARROW, STL_GRAY, .align = ALIGN_CENTER, .upper = true);
    const bool is_out = p->selected || !p->is_named;
    // Without a name, the title and the typed name are close to it.
    const float x = p->x + (p->w / 2.0f), y = p->y + (p->h / 2.0f), angle = is_out ? -0.045f : 0.0f, scale = p->is_named ? 1.0f : 0.84f;
    const float w = p->w * scale, h = p->h * scale;
    color_t color = p->is_new ? RGBA32(184, 184, 192, 255) : print_color(p->color), on = is_bright(color) ? black : white;
    if (is_out) {
        want_color(p->is_new ? red : p->color, true);
        rim(x, y, w, h, PAPER, angle);
    }
    sheet(x, y, w, h, angle, color);
    char text[2] = { toupper((unsigned char)p->name[0]), '\0' };
    if (p->is_new) {
        sheet(x, y, h * 0.42f, h * 0.12f, angle, on);
        sheet(x, y, h * 0.12f, h * 0.42f, angle, on);
    } else if (poster_width(text) > 0) {
        float size = h * 0.76f;
        poster_line(text, x - (poster_width(text) * size / 2), y - (size / 2), x, y, size, angle, on);
    } else {
        player_letter_draw(x, y, p->h < PLAYER_TILE_HEIGHT ? 8 : 10, p->name, false);
    }
    if (p->is_named) {
        look_text(&name, p->selected ? STL_DEFAULT : STL_GRAY, p->x - 5, p->y + p->h + 29, p->w + 10, p->name);
    }
}

static void close (void) {
    poster_art_free();
    ground = red;
    swap_y = -1.0f;
    set_palette();
}

/** The name fills up while the game loads. */
static void launch (float progress, const char *title) {
    const int strips = 20, left = 40, width = 560;
    end_swap();
    look_rect((area_t) { 0, 0, 640, 480 }, ground);
    color_t on = is_bright(ground) ? black : white, dim = look_mix(ground, on, 0.22f);
    const poster_block_t *block = poster_lay_out(title, width, 330, 190);
    if (!block) {
        look_text_block(&look_poster.big_title, is_bright(ground) ? STL_DARK : STL_DEFAULT, left, 180, width, 200, title);
        look_rect((area_t) { left, 400, left + width, 412 }, dim);
        look_rect((area_t) { left, 400, left + (width * progress), 412 }, on);
        return;
    }
    int edge = left + (progress * width);
    for (int i = 0; i < strips; i++) {
        // Only the strip with the edge has to be drawn again.
        int x0 = i * 640 / strips, x1 = (i + 1) * 640 / strips, middle = MAX(x0, MIN(x1, edge));
        for (int side = 0; side < 2; side++) {
            canvas_set_clip(side ? middle : x0, 0, side ? x1 : middle, 480);
            poster_block(block, left, 240 - (block->height / 2), 0, 0, 1.0f, 0.0f, side ? dim : on, POSTER_LINES);
        }
    }
    canvas_reset_clip();
}

const look_t look_poster = {
    .name = "Poster",
    .fonts = { "poster18", "poster22", "poster26", "poster32" },
    .colors = {
        [STL_DEFAULT] = { 255, 255, 255, 255 }, [STL_GREEN] = { 120, 232, 120, 255 }, [STL_BLUE] = { 150, 216, 255, 255 },
        [STL_YELLOW] = { 255, 212, 48, 255 }, [STL_ORANGE] = { 255, 160, 56, 255 }, [STL_RED] = { 255, 112, 96, 255 },
        [STL_GRAY] = { 208, 202, 212, 255 }, [STL_DARK] = { 16, 8, 16, 255 }, [QUIET_ON_BRIGHT] = { 64, 48, 48, 255 }, [QUIET_ON_COLOR] = { 220, 215, 223, 255 },
    },
    .color_count = STYLES,
    .images = { "letters" },
    .error_styles = { STL_DARK, STL_DARK, STL_DARK, STL_DARK, STL_DARK, STL_DARK, QUIET_ON_BRIGHT },
    .dialog_shade = 110, .dialog_selected_color = STL_DARK,
    .palette = {
        .border = { 255, 255, 255, 255 }, .progress_done = { 255, 255, 255, 255 }, .progress_bg = { 56, 48, 64, 255 },
        .scrollbar_bg = { 56, 48, 64, 255 }, .scrollbar_inactive = { 56, 48, 64, 255 }, .scrollbar_position = { 255, 255, 255, 255 },
        .dialog_bg = { 16, 8, 16, 255 }, .file_list_highlight = { 200, 32, 24, 255 }, .context_menu_highlight = { 200, 32, 24, 255 },
        .tab_inactive_border = { 56, 48, 64, 255 }, .tab_active_border = { 255, 255, 255, 255 },
        .tab_inactive_bg = { 56, 48, 64, 255 }, .tab_active_bg = { 200, 32, 24, 255 },
    },
    .background = background, .panel = panel, .tab = tab, .row = row, .selection = selection, .get_row_ground = get_row_ground, .key = key, .button = button,
    .art = art, .letter = letter, .head = head, .query = draw_behind, .game_name = game_name, .shelves = shelves, .grid_tile = grid_tile, .draws_whole_grid = true, .player = player, .launch = launch, .close = close, .ink = ink,
    .is_flat = true, .has_text_rows = true, .has_steady_rows = true, .has_smaller_row = true, .name_only_in_row = true, .art_first = true,

    .tabs = { 36, 25, 452, 21 }, .tab_gap = 14, .actions_y = 434,
    .list = { 36, 66, 340, 346 }, .row_height = 24, .new_rows = 20, .row_base = 8, .row_selected_base = 11, .row_overhang = 60, .row_spread = 2, .selected_height = 38,
    .list_art = { 548, 268, 304, 234 }, .list_about = { 440, 298, 166, 126 },
    .discover_about = { 36, 374, 568, 60 },
    .grid = { 38, GRID_Y, COVER_PACK_WIDTH + 4, COVER_PACK_HEIGHT + 4 }, .game_art = { 470, 270, 420, 300 }, .game_title = { 36, 68, 540, 190 }, .game_about = { 36, 271, 252, 153 }, .buttons = { 326, 290, 282, 34 }, .game_note = { 328, 0, 276, 84 }, .never_played = "Not played yet",
    .fact_gap = 2, .body_gap = 2,

    .tab_text = LOOK_TYPE(NARROW, AUTO, .align = ALIGN_CENTER, .upper = true), .tab_selected_color = AUTO,
    .title = LOOK_TYPE(TITLE, STL_DEFAULT, .upper = true, .spacing = -12), .big_title = LOOK_TYPE(LARGE, AUTO, .upper = true, .spacing = -12),
    .row_text = LOOK_TYPE(NARROW, AUTO, .upper = true), .row_selected_text = LOOK_TYPE(LARGE, AUTO, .upper = true), .row_selected_smaller = LOOK_TYPE(TITLE, AUTO, .upper = true), .row_selected_color = ON_BAR,
    .detail = LOOK_TYPE(BODY, AUTO_QUIET), .heading = LOOK_TYPE(TITLE, AUTO, .upper = true),
    .fact = LOOK_TYPE(NARROW, AUTO_FACT, .upper = true, .spacing = -7), .body = LOOK_TYPE(BODY, AUTO, .spacing = -4),
    .button_text = LOOK_TYPE(NARROW, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true), .button_selected_color = STL_DARK,
    .bar_stiffness = 2600, .bar_damping = 102, .scroll_stiffness = 2600, .scroll_damping = 102,
};
