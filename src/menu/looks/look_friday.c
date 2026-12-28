/**
 * @file look_friday.c
 * @brief Friday Night: a rental store. A list is a stack of boxes, Discover are its shelves.
 * @ingroup menu
 */

#include <math.h>
#include <time.h>

#include "../canvas.h"
#include "../player_start.h"
#include "../player_tile.h"
#include "../players.h"
#include "look_draw.h"
#include "look_labels.h"
#include "utils/utils.h"

enum { BODY, BIG, LABEL, HAND, NAME };
enum { INK = STL_DARK + 1, RED_INK, GREEN_INK, BROWN_INK, GRAY_INK, COLORS };
enum { WOOD, GLOW };

#define COUNTER_Y   (424)
#define PULL        (22)        // How far the selected box comes out

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(0, 0, 0, 255), paper = RGBA32(246, 236, 206, 255);
static const color_t yellow = RGBA32(250, 206, 40, 255), blue = RGBA32(52, 62, 134, 255), string = RGBA32(150, 140, 130, 255);

static const color_t tray = RGBA32(20, 10, 16, 255);

static void draw_plank (area_t a, float light) {
    look_tint(look_image_get(WOOD), a, true, look_mix(black, RGBA32(104, 48, 22, 255), light), look_mix(black, RGBA32(236, 160, 88, 255), light));
    look_rect((area_t) { a.x0, a.y0, a.x1, a.y0 + 2 }, look_mix(black, RGBA32(255, 206, 140, 255), light));
}

static void draw_glow (float x, float y, float w, float h) {
    look_light(look_image_get(GLOW), look_area(x - (w / 2), y - (h / 2), w, h), RGBA32(255, 206, 130, 110));
}

static void background (look_screen_t screen) {
    static const color_t top = RGBA32(40, 20, 44, 255), middle = RGBA32(74, 34, 44, 255), low = RGBA32(30, 14, 24, 255);
    look_gradient((area_t) { 0, 0, 640, 240 }, top, middle);
    look_gradient((area_t) { 0, 240, 640, screen == LOOK_PLAIN ? 480 : COUNTER_Y }, middle, low);
    switch (screen) {
        case LOOK_LIST:
            draw_glow(520, 170, 240, 230);
            look_rect((area_t) { 24, 50, 432, COUNTER_Y }, tray);
            break;
        case LOOK_DISCOVER:
            draw_glow(320, 110, 640, 140);
            draw_glow(320, 268, 640, 140);
            break;
        case LOOK_GRID:
            for (int y = 52; y < COUNTER_Y - 100; y += 124) {
                draw_glow(320, y + 60, 640, 120);
                draw_plank((area_t) { 0, y + 106, 640, y + 122 }, 0.7f);
            }
            break;
        case LOOK_GAME:
            draw_glow(170, 250, 330, 320);
            break;
        default:
            return;
    }
    draw_plank((area_t) { 0, COUNTER_Y, 640, 480 }, 0.6f);
}

static void draw_board (area_t a, color_t color) {
    look_shadow((area_t) { a.x0 + 3, a.y0 + 3, a.x1 + 3, a.y1 + 3 }, a, 120);
    look_rect(a, color);
    look_rect((area_t) { a.x0, a.y0, a.x1, a.y0 + 2 }, look_mix(color, white, 0.5f));
    look_rect((area_t) { a.x0, a.y1 - 2, a.x1, a.y1 }, look_mix(color, black, 0.35f));
}

/** It hangs from the ceiling. */
static void draw_strings (area_t a, int inset) {
    look_rect((area_t) { a.x0 + inset, 0, a.x0 + inset + 2, a.y0 }, string);
    look_rect((area_t) { a.x1 - inset - 2, 0, a.x1 - inset, a.y0 }, string);
}

static void tab (area_t area, bool selected) {
    if (!selected) {
        draw_strings(area, 12);
    }
    draw_board(area, selected ? yellow : blue);
}

static void button (area_t area, bool selected) {
    draw_board(area, selected ? yellow : blue);
}

typedef struct {
    area_t area;
    color_t color;
    bool round;
} cap_t;

static void draw_key (const void *data, const area_t *clip) {
    static const uint8_t round_edge[] = { 6, 4, 3, 2, 1, 1 }, soft_edge[] = { 2, 1 };
    const cap_t *it = data;
    const area_t *a = &it->area;
    const uint8_t *edge = it->round ? round_edge : soft_edge;
    int edges = it->round ? sizeof(round_edge) : sizeof(soft_edge);
    rdpq_set_mode_fill(it->color);
    for (int i = 0; i < edges; i++) {
        look_fill(a->x0 + edge[i], a->y0 + i, a->x1 - edge[i], a->y0 + i + 1, it->color, clip);
        look_fill(a->x0 + edge[i], a->y1 - i - 1, a->x1 - edge[i], a->y1 - i, it->color, clip);
    }
    look_fill(a->x0, a->y0 + edges, a->x1, a->y1 - edges, it->color, clip);
}

static void key (area_t area, color_t color, bool round) {
    cap_t it = { area, color, round };
    canvas_custom(area, draw_key, &it, sizeof(it));
}

typedef struct {
    area_t area;
    color_t color;
    bool selected, moves;
} spine_t;

static void draw_spine (const void *data, const area_t *clip) {
    const spine_t *it = data;
    int x0 = it->area.x0, y0 = it->area.y0, x1 = it->area.x1, y1 = it->area.y1;
    rdpq_set_mode_fill(it->color);
    if (it->selected) {
        look_fill(x0, y0, x1, y1, white, clip);
        x0 += 2;
        y0 += 2;
        x1 -= 2;
        y1 -= 2;
    }
    look_fill(x0, y0, x1, y1, it->color, clip);
    look_fill(x0, y0, x0 + 20, y1, look_mix(it->color, black, 0.45f), clip);
    look_fill(x0 + 7, y0 + 5, x0 + 13, y1 - 5, look_mix(it->color, white, 0.75f), clip);
    if (!it->moves) {
        look_fill(x0, y0, x1, y0 + 2, look_mix(it->color, white, it->selected ? 0.75f : 0.45f), clip);
        look_fill(x0, y1 - 2, x1, y1, look_mix(it->color, black, 0.55f), clip);
    }
}

typedef struct {
    float x, y, size;
} star_t;

/** A round gold sticker with a star. */
static void draw_star (const void *data, const area_t *clip) {
    const star_t *it = data;
    float r = it->size / 2, points[10][2];
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_antialias(AA_STANDARD);
    rdpq_set_prim_color(RGBA32(255, 220, 60, 255));
    float middle[2] = { it->x, it->y };
    for (int i = 0; i < 16; i++) {
        float a = i * (float)M_PI / 8, b = (i + 1) * (float)M_PI / 8;
        rdpq_triangle(&TRIFMT_FILL, middle, (float[]) { it->x + (r * cosf(a)), it->y + (r * sinf(a)) }, (float[]) { it->x + (r * cosf(b)), it->y + (r * sinf(b)) });
    }
    rdpq_set_prim_color(RGBA32(170, 30, 36, 255));
    for (int i = 0; i < 10; i++) {
        float a = ((i / 5.0f) - 0.5f) * (float)M_PI, d = r * (i & 1 ? 0.34f : 0.80f);
        points[i][0] = it->x + (d * cosf(a));
        points[i][1] = it->y + (d * sinf(a));
    }
    for (int i = 0; i < 10; i++) {
        rdpq_triangle(&TRIFMT_FILL, middle, points[i], points[(i + 1) % 10]);
    }
}

static void draw_sticker (float x, float y, float size) {
    star_t it = { floorf(x), floorf(y), size };
    canvas_custom(look_area(it.x - (size / 2) - 1, it.y - (size / 2) - 1, size + 2, size + 2), draw_star, &it, sizeof(it));
}

/** A box that lies on its side: the spine, and a strip of the cover. The selected one is pulled out. */
static void row (look_row_t *r) {
    float pull = PULL * r->out;
    r->text_x += pull;
    if (r->is_folder) {
        // A divider between the boxes
        look_rect(look_area(r->x + pull, r->y, 90, r->h), blue);
        look_rect(look_area(r->x + pull, r->y + 4, r->w, r->h - 5), r->selected ? yellow : paper);
        r->color = STL_DARK;
        r->detail_color = r->selected ? STL_DARK : GRAY_INK;
        r->text_right += pull;
        return;
    }
    const surface_t *cover = look_cover(r->game);
    uint32_t hash = look_hash(r->name);
    color_t color = look_color(r->game, r->name);
    // Not all of them are pushed in equally far.
    float x = r->x + (hash % 4) + pull, right = r->x + r->w - ((hash >> 4) & 7) + pull;
    if (r->selected) {
        look_glass(look_area(x + 4, r->y + 5, right - x, r->h), RGBA32(0, 0, 0, 130));
    } else {
        color = look_mix(color, black, 0.24f);
    }
    spine_t it = { look_area(x, r->y, right - x, r->h - 1), color, r->selected, r->moves };
    canvas_custom(it.area, draw_spine, &it, sizeof(it));
    r->text_right = right - 10;
    if (r->bar > 0) {
        // The time on a price sticker
        look_rect(look_area(right - 92, r->y + 3, 86, r->h - 7), yellow);
        r->detail_color = STL_DARK;
        r->detail_right = right - 14;
        r->text_right = right - 100;
    } else if (cover) {
        int strip = MIN(cover->width, r->selected ? 92 : 72), edge = r->selected ? 2 : 0;
        area_t a = { it.area.x1 - edge - strip, it.area.y0 + 2, it.area.x1 - edge, it.area.y1 - 2 };
        canvas_image_part(cover, a, (cover->width - strip) / 2, cover->height / 3);
        r->text_right = a.x0 - 8;
        r->hide_detail = true;
    }
    if (r->is_favorite) {
        float left = r->text_right + 8;
        draw_sticker(left - 14, r->y + (r->h / 2), 19);
        r->text_right = left - 28;
    }
    r->color = look_luma(color) > 0.52f ? STL_DARK : STL_DEFAULT;
    if (r->selected && r->bar <= 0) {
        r->detail_color = r->color;     // Gray is hard to read on the brighter color.
    }
}

static void panel (area_t a, look_panel_t kind) {
    switch (kind) {
        case PANEL_ABOUT: {
            area_t card = { a.x0 - 10, a.y0 - 8, a.x1 + 10, a.y1 + 6 };
            look_shadow((area_t) { card.x0 + 4, card.y0 + 5, card.x1 + 4, card.y1 + 5 }, card, 120);
            look_rect(card, paper);
            if (a.y1 - a.y0 > 60) {
                // Tape
                int middle = (a.x0 + a.x1) / 2;
                look_glass((area_t) { middle - 26, card.y0 - 8, middle + 26, card.y0 + 8 }, RGBA32(255, 250, 220, 150));
            }
            break;
        }
        case PANEL_DIALOG:
            draw_board((area_t) { a.x0 - 4, a.y0 - 4, a.x1 + 4, a.y1 + 4 }, white);
            look_rect(a, blue);
            break;
        case PANEL_PAGE:
            // The membership card
            look_shadow((area_t) { a.x0 + 2, a.y0 + 4, a.x1 + 5, a.y1 + 5 }, a, 130);
            look_rect(a, paper);
            break;
        case PANEL_ERROR: {
            static const type_t type = LOOK_TYPE(BIG, STL_DARK, .align = ALIGN_CENTER, .upper = true);
            look_rect((area_t) { a.x0 - 8, a.y0 - 46, a.x1 + 8, a.y1 + 8 }, RGBA32(20, 16, 20, 255));
            look_rect((area_t) { a.x0 - 2, a.y0 - 40, a.x1 + 2, a.y1 + 2 }, yellow);
            look_text(&type, STL_DARK, a.x0, a.y0 - 6, a.x1 - a.x0, "Sorry!");
            break;
        }
        case PANEL_ACTIONS:
            draw_plank((area_t) { 0, a.y0 - 2, 640, 480 }, 0.6f);
            break;
    }
}

/** The upper edge of the membership card */
static void title_board (int text_width) {
    static const type_t type = LOOK_TYPE(BODY, STL_YELLOW, .upper = true), right = LOOK_TYPE(BODY, STL_YELLOW, .align = ALIGN_RIGHT, .upper = true);
    look_rect((area_t) { 32, 24, 608, 45 }, blue);
    look_rect((area_t) { 32, 45, 608, 47 }, RGBA32(176, 28, 32, 255));
    if (text_width > 280) {
        return;
    }
    // Before the question is answered, it is nobody's card.
    bool is_known = player_is_chosen();
    look_text(&type, STL_YELLOW, 44, 41, 130, is_known && players_shown_name() ? players_shown_name() : "Member");
    int count = is_known ? look_play_count() : 0;
    if (count > 0) {
        char rentals[24];
        snprintf(rentals, sizeof(rentals), "%d rental%s", count, count == 1 ? "" : "s");
        look_text(&right, STL_YELLOW, 466, 41, 130, rentals);
    }
}

/** The sign over the shelves of the store */
static void sign (const char *genre, bool is_favorite) {
    type_t type = LOOK_TYPE(BIG, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true);
    static const type_t pick = LOOK_TYPE(BODY, STL_DARK, .align = ALIGN_CENTER, .upper = true);
    if (genre[0]) {
        if (look_text_width(&type, genre) > 260) {
            type.font = NAME;
        }
        int half = MAX(114, MIN(140, (look_text_width(&type, genre) / 2) + 12));
        area_t board = { 170 - half, 40, 170 + half, 80 };
        draw_strings(board, 24);
        draw_board(board, blue);
        look_text(&type, STL_DEFAULT, board.x0 + 8, 71, board.x1 - board.x0 - 16, genre);
    }
    if (is_favorite) {
        area_t label = { 96, 98, 244, 122 };
        look_rect(label, yellow);
        look_text(&pick, STL_DARK, label.x0 + 26, label.y1 - 5, label.x1 - label.x0 - 32, "Staff pick");
        draw_sticker(label.x0 + 2, 110, 40);
    }
}

static void shelf (int y, bool selected, int label) {
    draw_plank((area_t) { 0, y + 126, 640, y + 146 }, selected ? 1.0f : 0.7f);
    look_rect((area_t) { 30, y + 128, 30 + label, y + 145 }, selected ? yellow : paper);
}

/** A game without a cover has a white rental case with a label. */
static void draw_case (const look_art_t *a) {
    static const type_t type = LOOK_TYPE(LABEL, STL_DARK, .align = ALIGN_CENTER, .spacing = -4);
    float h = a->w * 0.72f, x = a->x - (a->w / 2), y = a->y - h;
    look_rect(look_area(x, y, a->w, h), RGBA32(228, 226, 220, 255));
    look_rect(look_area(x, y, a->w * 0.15f, h), look_color(-1, a->name));
    area_t label = look_area(x + (a->w * 0.18f), y + (h * 0.12f), a->w * 0.79f, h * 0.76f);
    look_rect(label, paper);
    look_text_block(&type, STL_DARK, label.x0 + 1, label.y0 + 2, label.x1 - label.x0 - 2, label.y1 - label.y0 - 2, a->name);
}

static void draw_other_cartridge (const look_art_t *a) {
    static const type_t large = LOOK_TYPE(BODY, STL_DARK, .align = ALIGN_CENTER, .spacing = -3), small = LOOK_TYPE(LABEL, STL_DARK, .align = ALIGN_CENTER, .spacing = -4);
    area_t label = look_draw_cartridge(a->cartridge, a->x, a->y, a->w, RGBA32(0, 0, 0, 0), paper);
    int border = label.x1 - label.x0 < 80 ? 1 : 4;
    const type_t *type = border == 1 ? &small : &large;
    int width = label.x1 - label.x0 - (2 * border), height = look_text_block(type, STL_DARK, -1, 0, width, label.y1 - label.y0 - (2 * border), a->name);
    look_text_block(type, STL_DARK, label.x0 + border, (label.y0 + label.y1 - height) / 2, width, height + (2 * border), a->name);
}

/** Up to three of its games, the best one in front */
static void draw_pile (const look_art_t *a) {
    static const float x[] = { 0.06f, -0.16f, 0.18f }, y[] = { 0.0f, 0.16f, 0.24f }, roll[] = { -0.04f, 0.10f, -0.16f };
    for (int i = LOOK_PILE - 1; i >= 0; i--) {
        const surface_t *cover = a->pile[i];
        if (cover) {
            float h = fminf(a->w * 0.76f * cover->height / cover->width, 100.0f), w = h * cover->width / cover->height;
            look_box(cover, RGBA32(150, 40, 44, 255), a->x + (x[i] * a->w), a->y - (h / 2) - (y[i] * h), w, 0.0f, 0.0f, roll[i]);
        }
    }
}

static void draw_folder (const look_art_t *a) {
    float h = a->w * 0.66f, x = a->x - (a->w / 2), y = a->y - h;
    look_rect(look_area(x, y - 12, a->w * 0.42f, 14), blue);
    look_rect(look_area(x, y, a->w, h), blue);
    look_rect(look_area(x + (a->w * 0.46f), y - 5, a->w * 0.46f, 20), paper);
    look_rect(look_area(x, y + 14, a->w, h - 14), look_mix(blue, white, 0.14f));
    static const type_t name = LOOK_TYPE(LABEL, STL_DARK, .align = ALIGN_CENTER, .spacing = -4), inside = LOOK_TYPE(LABEL, RED_INK, .align = ALIGN_CENTER);
    area_t label = look_area(x + 14, y + 26, a->w - 28, h - 38);
    look_rect(label, paper);
    look_text_block(&name, STL_DARK, label.x0 + 2, label.y0 + 1, label.x1 - label.x0 - 4, 48, a->name);
    look_text(&inside, RED_INK, label.x0 + 4, label.y1 - 5, label.x1 - label.x0 - 8, a->inside);
}

static void art (const look_art_t *a, look_screen_t screen) {
    // It stands on the floor.
    look_glass(look_area(a->x - (a->w / 2), a->y - 5, a->w + 6, 9), RGBA32(0, 0, 0, 110));
    if (a->is_folder && a->pile[0]) {
        draw_pile(a);
        return;
    }
    if (a->is_folder && !a->cartridge) {
        draw_folder(a);
        return;
    }
    if (!a->cover) {
        if (a->cartridge) {
            look_art_t it = *a;
            it.w = fminf(a->w * 0.98f, (screen == LOOK_GAME ? 220 : look_friday.list_art.h) / look_cartridge_height(a->cartridge));
            draw_other_cartridge(&it);
        } else {
            draw_case(a);
        }
        return;
    }
    float h = a->w * a->cover->height / a->cover->width;
    look_box(a->cover, a->color, a->x, a->y - (h / 2), a->w, -0.30f + (a->turn * 1.2f), 0.05f, -0.02f - (a->turn * 0.1f));
}

static void tile (const look_art_t *t, float lift, bool selected) {
    float w = (t->cover ? t->cover->width : t->w) * 0.94f, h = t->cover ? t->cover->height * 0.94f : w * 0.72f;
    if (selected) {
        look_rect(look_area(t->x - (w / 2) - 6, t->y - h - 6, w + 12, h + 8), yellow);
    } else {
        look_glass(look_area(t->x - (w / 2) + 5, t->y - 2, w, 5), RGBA32(0, 0, 0, 120));
    }
    if (!t->cover) {
        look_art_t small = *t;
        small.w = w;
        draw_case(&small);
    } else if (selected) {
        float s = 1.0f + (0.12f * lift);
        look_box(t->cover, t->color, t->x, t->y + 3 - (h * s / 2), w * s, -0.3f * lift, 0.05f, 0);
    } else {
        look_box(t->cover, t->color, t->x, t->y - (h / 2), w, 0, 0, 0);
    }
    if (look_is_favorite(t->game)) {
        draw_sticker(t->x - (w / 2) + 8, t->y - h + 8, 30);
    }
}

/** A membership card */
static void player (const look_player_t *p) {
    static const type_t name = LOOK_TYPE(HAND, INK, .align = ALIGN_CENTER);
    bool is_small = p->h < PLAYER_TILE_HEIGHT;
    int x0 = p->x, y0 = p->y - (p->selected ? 8 : 0), x1 = x0 + p->w, y1 = y0 + p->h, line = y0 + (is_small ? 46 : 68);
    look_glass((area_t) { x0 + 4, y0 + 4, x1 + (p->selected ? 9 : 4), y1 + (p->selected ? 9 : 4) }, RGBA32(0, 0, 0, 90));
    if (p->selected) {
        look_rect((area_t) { x0 - 6, y0 - 6, x1 + 6, y1 + 6 }, tray);
        look_rect((area_t) { x0 - 4, y0 - 4, x1 + 4, y1 + 4 }, yellow);
    }
    look_rect((area_t) { x0, y0, x1, y1 }, tray);
    look_rect((area_t) { x0 + 2, y0 + 2, x1 - 2, line }, p->color);
    look_rect((area_t) { x0 + 2, line + 2, x1 - 2, y1 - 2 }, white);
    player_letter_draw((x0 + x1) / 2, (y0 + 2 + line) / 2, is_small ? 5 : 8, p->name, p->is_new);
    look_text(&name, INK, x0 + 2, y1 - (is_small ? 12 : 14), x1 - x0 - 4, p->name);
}

/** What a folder has in it is behind its sign. The name of the selected tile is also on the edge of the shelf. */
static void grid_tile (const look_grid_tile_t *t, bool over) {
    static const type_t name = LOOK_TYPE(LABEL, STL_DARK), detail = LOOK_TYPE(LABEL, RED_INK, .align = ALIGN_RIGHT),
        sign = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER), small = LOOK_TYPE(LABEL, STL_DARK, .align = ALIGN_CENTER);
    int x0 = t->place.x, y0 = t->place.y, x1 = x0 + t->place.width, y1 = y0 + t->place.height, middle = (x0 + x1) / 2;
    bool has_cover = t->cover.width > 0;
    if (!over) {
        area_t a = has_cover && !t->is_folder ? look_area(t->cover.x, t->cover.y, t->cover.width, t->cover.height) : (area_t) { x0, y0, x1, y1 };
        if (t->is_selected) {
            look_rect((area_t) { a.x0 - 5, a.y0 - 4, a.x1 + 5, a.y1 + 1 }, yellow);
        } else if (has_cover) {
            look_glass((area_t) { a.x0 + 4, a.y1, a.x1 + 4, a.y1 + 4 }, RGBA32(0, 0, 0, 120));
        }
        look_art_t art = { .game = -1, .name = t->name, .inside = "", .x = middle, .y = y1, .w = x1 - x0, .cartridge = t->cartridge };
        if (t->is_loading) {
            look_rect((area_t) { x0, y0 + 8, x1, y1 }, tray);
        } else if (!has_cover && t->cartridge) {
            art.w = fminf(art.w * 0.98f, (y1 - y0) / look_cartridge_height(t->cartridge));
            look_label_keep((area_t) { x0, y0, x1, y1 }, 0, draw_other_cartridge, &art);
        } else if (!has_cover && t->is_folder) {
            draw_folder(&art);
        } else if (!has_cover) {
            draw_case(&art);
            if (t->kind[0]) {
                look_rect((area_t) { x1 - 52, y1 - 24, x1 - 4, y1 - 5 }, yellow);
                look_text(&small, STL_DARK, x1 - 52, y1 - 9, 48, t->kind);
            }
        }
        return;
    }
    if (t->is_folder && (has_cover || t->is_loading)) {
        area_t board = { x0 - 1, y0, x1 + 1, y0 + 22 };
        draw_board(board, t->is_selected ? yellow : blue);
        look_text(&sign, t->is_selected ? STL_DARK : STL_DEFAULT, x0 + 3, y0 + 17, x1 - x0 - 6, t->name);
    }
    if (t->is_selected) {
        int detail_width = t->detail[0] ? look_text_width(&detail, t->detail) + 14 : 0;
        int note_width = t->note[0] ? look_text_width(&name, t->note) + 10 : 0;
        int name_width = look_text_width(&name, t->name);
        if (name_width + note_width + detail_width + 18 > 568) {
            note_width = MIN(note_width, MAX(190, 550 - name_width - detail_width));
        }
        int width = MIN(568, name_width + note_width + detail_width + 18);
        int x = MAX(32, MIN(middle - (width / 2), 602 - width));
        look_rect((area_t) { x, y1 + 1, x + width, y1 + 18 }, yellow);
        int used = look_text(&name, STL_DARK, x + 8, y1 + 15, width - 16 - detail_width - note_width, t->name);
        look_text(&name, GRAY_INK, x + 18 + used, y1 + 15, note_width, t->note);
        look_text(&detail, RED_INK, x + 8, y1 + 15, width - 16, t->detail);
    }
}

typedef struct {
    float x, y, tape, turn;
} reel_t;

/** The tape that is on it, and the hub with teeth. */
static void draw_reel (const void *data, const area_t *clip) {
    const reel_t *it = data;
    const float radius[] = { it->tape, 19.0f };
    const color_t colors[] = { RGBA32(70, 40, 30, 255), RGBA32(236, 232, 224, 255) };
    float middle[2] = { it->x, it->y };
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_antialias(AA_STANDARD);
    for (int c = 0; c < 2; c++) {
        rdpq_set_prim_color(colors[c]);
        for (int i = 0; i < 16; i++) {
            float a = i * (float)M_PI / 8, b = (i + 1) * (float)M_PI / 8, r = radius[c];
            rdpq_triangle(&TRIFMT_FILL, middle, (float[]) { it->x + (r * cosf(a)), it->y + (r * sinf(a)) }, (float[]) { it->x + (r * cosf(b)), it->y + (r * sinf(b)) });
        }
    }
    rdpq_set_prim_color(RGBA32(24, 20, 26, 255));
    for (int i = 0; i < 6; i++) {
        float a = it->turn + (i * (float)M_PI / 3), x = cosf(a), y = sinf(a);
        rdpq_triangle(&TRIFMT_FILL, (float[]) { it->x + (8 * x), it->y + (8 * y) },
            (float[]) { it->x + (17 * x) - (4 * y), it->y + (17 * y) + (4 * x) }, (float[]) { it->x + (17 * x) + (4 * y), it->y + (17 * y) - (4 * x) });
    }
}

/** A cassette with the name of the song on its label. The tape goes from one reel to the other. */
static void music (const char *name, float progress, float turn) {
    static const type_t type = LOOK_TYPE(HAND, INK, .align = ALIGN_CENTER), side = LOOK_TYPE(BIG, STL_DEFAULT, .align = ALIGN_CENTER);
    const area_t body = { 154, 62, 486, 278 }, label = { 174, 78, 466, 206 }, window = { 214, 128, 426, 196 };
    look_shadow((area_t) { body.x0 + 6, body.y0 + 6, body.x1 + 6, body.y1 + 6 }, body, 130);
    look_rect(body, RGBA32(52, 48, 60, 255));
    look_rect((area_t) { body.x0, body.y0, body.x1, body.y0 + 4 }, RGBA32(104, 98, 114, 255));
    look_rect((area_t) { 206, 236, 434, body.y1 }, RGBA32(70, 66, 80, 255));
    look_rect(label, paper);
    look_rect((area_t) { label.x0, 114, label.x1, 122 }, RGBA32(176, 28, 32, 255));
    look_rect((area_t) { label.x0, 122, label.x1, label.y1 }, yellow);
    look_text(&type, INK, label.x0 + 8, 106, label.x1 - label.x0 - 16, name);
    look_text(&side, STL_DARK, label.x0 + 2, 172, 38, "A");
    look_rect(window, RGBA32(24, 20, 26, 255));
    canvas_set_clip(window.x0, window.y0, window.x1, window.y1);
    for (int i = 0; i < 2; i++) {
        float part = i ? progress : 1.0f - progress;
        // As much tape as there is time
        reel_t it = { i ? 376 : 264, 162, roundf(sqrtf((22 * 22) + (part * ((56 * 56) - (22 * 22))))), turn };
        canvas_custom(look_area(it.x - it.tape - 1, it.y - it.tape - 1, (it.tape * 2) + 2, (it.tape * 2) + 2), draw_reel, &it, sizeof(it));
    }
    canvas_reset_clip();
}

typedef struct {
    const char *text[2];
    bool is_dark;
} card_t;

/** What the card on the empty part of the shelf says at this hour */
static const card_t *find_card (void) {
    static const card_t rewind = { { "Be kind,", "rewind" }, false }, friday = { { "It's Friday,", "stay late" }, true },
        night = { { "Still up?", "So are we" }, true }, morning = { { "Early bird,", "first pick" }, false }, evening = { { "Pick one,", "take two" }, true };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm || tm->tm_year < 120) {
        return &rewind;     // The clock isn't set.
    }
    int hour = tm->tm_hour;
    return tm->tm_wday == 5 && hour >= 18 ? &friday : hour < 5 ? &night : hour < 10 ? &morning : hour >= 20 ? &evening : &rewind;
}

static void rest (area_t a) {
    if (a.y1 - a.y0 < 130) {
        return;
    }
    // It never changes while somebody can see it.
    static const card_t *card = NULL;
    static uint32_t last_seen = 0;
    uint32_t ticks = TICKS_READ();
    if (!card || ticks - last_seen > (uint32_t)TICKS_FROM_MS(1000)) {
        card = find_card();
    }
    last_seen = ticks;
    static const type_t type = LOOK_TYPE(BIG, RED_INK, .align = ALIGN_CENTER, .upper = true);
    int x = (a.x0 + a.x1) / 2, y = (a.y0 + a.y1) / 2;
    int color = card->is_dark ? STL_YELLOW : RED_INK;
    draw_board((area_t) { x - 96, y - 40, x + 96, y + 40 }, card->is_dark ? blue : paper);
    look_text(&type, color, x - 90, y - 6, 180, card->text[0]);
    look_text(&type, color, x - 90, y + 26, 180, card->text[1]);
}

/** A sign on the shelf with nothing in it */
static void empty (const char *text, const char *advice) {
    static const type_t type = LOOK_TYPE(NAME, RED_INK, .align = ALIGN_CENTER), small = LOOK_TYPE(BODY, STL_DARK, .align = ALIGN_CENTER);
    const int x = 60, w = 344, y = 128;
    int rows = MIN(3, 1 + (look_text_width(&type, text) / (w - 64))), h = 36 + (rows * 30) + (advice[0] ? 60 : 0);
    look_rect((area_t) { x + 24, 52, x + 26, y }, string);
    look_rect((area_t) { x + w - 26, 52, x + w - 24, y }, string);
    draw_board((area_t) { x, y, x + w, y + h }, paper);
    int used = look_text_block(&type, RED_INK, x + 16, y + 18, w - 32, (rows * 30) + 8, text);
    look_text_block(&small, STL_DARK, x + 20, y + 18 + used + 8, w - 40, 56, advice);
}

/** Comes out of the counter after a game */
static void slip (const char *text, float out) {
    static const type_t head = LOOK_TYPE(BODY, RED_INK, .upper = true), time = LOOK_TYPE(BODY, STL_DARK), thanks = LOOK_TYPE(HAND, INK);
    int x = 444, y = COUNTER_Y - lroundf(94 * out);
    canvas_set_clip(x, 300, x + 164, COUNTER_Y);
    look_rect((area_t) { x, y, x + 164, COUNTER_Y }, black);
    look_rect((area_t) { x + 2, y + 2, x + 162, COUNTER_Y }, white);
    look_text(&head, RED_INK, x + 12, y + 25, 142, "Returned");
    look_rect((area_t) { x + 12, y + 32, x + 152, y + 34 }, RGBA32(176, 28, 32, 255));
    look_text(&time, STL_DARK, x + 12, y + 55, 146, text);
    look_text(&thanks, INK, x + 12, y + 81, 146, "Come again!");
    canvas_reset_clip();
}

static void letter (char c) {
    static const type_t type = LOOK_TYPE(BIG, STL_DARK, .align = ALIGN_CENTER);
    look_rect((area_t) { 340, 196, 420, 256 }, paper);
    look_rect((area_t) { 340, 196, 420, 204 }, blue);
    look_text(&type, STL_DARK, 340, 241, 80, (char[]) { c, '\0' });
}

const look_t look_friday = {
    .name = "Friday Night",
    .fonts = { "store21", "store30", "label16", "pen24", "store26" },
    .colors = {
        [STL_DEFAULT] = { 255, 255, 255, 255 }, [STL_GREEN] = { 130, 236, 130, 255 }, [STL_BLUE] = { 150, 200, 255, 255 },
        [STL_YELLOW] = { 255, 214, 64, 255 }, [STL_ORANGE] = { 255, 160, 60, 255 }, [STL_RED] = { 255, 110, 100, 255 },
        [STL_GRAY] = { 196, 184, 190, 255 }, [STL_DARK] = { 22, 18, 24, 255 }, [INK] = { 36, 52, 120, 255 }, [RED_INK] = { 176, 28, 32, 255 },
        [GREEN_INK] = { 20, 100, 44, 255 }, [BROWN_INK] = { 150, 70, 0, 255 }, [GRAY_INK] = { 104, 90, 84, 255 },
    },
    .color_count = COLORS,
    .page_styles = { STL_DARK, GREEN_INK, INK, RED_INK, BROWN_INK, RED_INK, GRAY_INK },
    .error_styles = { STL_DARK, STL_DARK, STL_DARK, STL_DARK, STL_DARK, STL_DARK, STL_DARK },
    .dialog_shade = 115, .dialog_selected_color = STL_DARK, .row_ground = { 20, 10, 16, 255 }, .never_played = "Nobody has rented this yet.", .never_started = "Not rented yet.", .never_played_by_you = "You haven't rented this yet.", .menu_folder = "Staff only.", .hides_empty_about = true,
    .sounds = "friday",
    .images = { "wood", "glow" },
    .palette = {
        .border = { 52, 62, 134, 255 }, .progress_done = { 250, 206, 40, 255 }, .progress_bg = { 120, 84, 60, 255 },
        .scrollbar_bg = { 206, 190, 152, 255 }, .scrollbar_inactive = { 246, 236, 206, 255 }, .scrollbar_position = { 176, 28, 32, 255 },
        .dialog_bg = { 52, 62, 134, 255 }, .file_list_highlight = { 250, 206, 40, 255 }, .context_menu_highlight = { 250, 206, 40, 255 },
        .tab_inactive_border = { 52, 62, 134, 255 }, .tab_active_border = { 250, 206, 40, 255 },
        .tab_inactive_bg = { 226, 212, 176, 255 }, .tab_active_bg = { 250, 206, 40, 255 },
    },
    .background = background, .panel = panel, .title_board = title_board, .tab = tab, .row = row, .key = key, .button = button,
    .shelf = shelf, .tile = tile, .player = player, .art = art, .sign = sign, .music = music, .rest = rest, .slip = slip, .slip_height = 84, .empty = empty, .letter = letter, .grid_tile = grid_tile,

    .tabs = { 36, 22, 568, 22 }, .tab_gap = 14, .tab_drop = 5, .actions_y = 433,
    .list = { 30, 54, 374, 366 }, .row_height = 24, .new_rows = 4, .row_indent = 32, .row_base = 7, .row_selected_base = 9, .row_overhang = 40, .row_spread = 2, .selected_height = 38,
    .list_art = { 522, 188, 164, 132 }, .list_about = { 446, 210, 156, 202 },
    .discover_about = { 44, 374, 552, 42 }, .shelf_y = 46, .shelf_height = 158, .tile_y = 125, .heading_x = 40, .heading_base = 142,
    .game_art = { 170, 408, 250, 262 }, .grid = { 37, 52, 141, 124 }, .game_about = { 350, 44, 246, 226 }, .buttons = { 340, 290, 266, 34 },
    .fact_gap = 2, .body_gap = 4, .session_height = 24,

    .page_title = LOOK_TYPE(NAME, STL_DEFAULT), .title_rise = 3,
    .tab_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true), .tab_selected_color = STL_DARK,
    .title = LOOK_TYPE(LABEL, STL_DARK, .spacing = -4), .big_title = LOOK_TYPE(BIG, STL_DARK, .spacing = -8),
    .row_text = LOOK_TYPE(BODY, STL_DEFAULT), .row_selected_text = LOOK_TYPE(NAME, STL_DEFAULT), .detail = LOOK_TYPE(BODY, STL_GRAY),
    .heading = LOOK_TYPE(LABEL, STL_DARK), .heading_selected_color = STL_DARK,
    .fact = LOOK_TYPE(BODY, RED_INK), .body = LOOK_TYPE(HAND, INK, .spacing = -5),
    .session = LOOK_TYPE(BODY, RED_INK, .upper = true),
    .button_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true), .button_selected_color = STL_DARK,
    .bar_stiffness = 1200, .bar_damping = 70,
};
