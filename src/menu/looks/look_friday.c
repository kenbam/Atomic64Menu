/**
 * @file look_friday.c
 * @brief Friday Night: a rental store. A list is a stack of boxes, Discover are its shelves.
 * @ingroup menu
 */

#include "../canvas.h"
#include "look_draw.h"
#include "utils/utils.h"

enum { BODY, BIG, LABEL, HAND };
enum { INK = STL_DARK + 1, RED_INK, COLORS };
enum { WOOD, GLOW };

#define COUNTER_Y   (424)
#define PULL        (22)        // How far the selected box comes out

static const color_t white = RGBA32(255, 255, 255, 255), black = RGBA32(0, 0, 0, 255), paper = RGBA32(246, 236, 206, 255);
static const color_t yellow = RGBA32(250, 206, 40, 255), blue = RGBA32(52, 62, 134, 255), string = RGBA32(150, 140, 130, 255);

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
            look_rect((area_t) { 24, 50, 416, COUNTER_Y }, RGBA32(20, 10, 16, 255));
            break;
        case LOOK_DISCOVER:
            draw_glow(320, 110, 640, 140);
            draw_glow(320, 268, 640, 140);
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
    look_glass((area_t) { a.x0 + 3, a.y0 + 3, a.x1 + 3, a.y1 + 3 }, RGBA32(0, 0, 0, 120));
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
        rdpq_fill_rectangle(a->x0 + edge[i], a->y0 + i, a->x1 - edge[i], a->y0 + i + 1);
        rdpq_fill_rectangle(a->x0 + edge[i], a->y1 - i - 1, a->x1 - edge[i], a->y1 - i);
    }
    rdpq_fill_rectangle(a->x0, a->y0 + edges, a->x1, a->y1 - edges);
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

static void fill (int x0, int y0, int x1, int y1, color_t color) {
    rdpq_set_fill_color(color);
    rdpq_fill_rectangle(x0, y0, x1, y1);
}

static void draw_spine (const void *data, const area_t *clip) {
    const spine_t *it = data;
    int x0 = it->area.x0, y0 = it->area.y0, x1 = it->area.x1, y1 = it->area.y1;
    rdpq_set_mode_fill(it->color);
    if (it->selected) {
        fill(x0, y0, x1, y1, white);
        x0 += 2;
        y0 += 2;
        x1 -= 2;
        y1 -= 2;
    }
    fill(x0, y0, x1, y1, it->color);
    fill(x0, y0, x0 + 20, y1, look_mix(it->color, black, 0.45f));
    fill(x0 + 7, y0 + 5, x0 + 13, y1 - 5, look_mix(it->color, white, 0.75f));
    if (!it->moves) {
        fill(x0, y0, x1, y0 + 2, look_mix(it->color, white, it->selected ? 0.75f : 0.45f));
        fill(x0, y1 - 2, x1, y1, look_mix(it->color, black, 0.55f));
    }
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
        look_rect(look_area(right - 92, r->y + 3, 86, r->h - 7), RGBA32(150, 30, 40, 255));
    } else if (cover) {
        int strip = MIN(cover->width, r->selected ? 92 : 72), edge = r->selected ? 2 : 0;
        area_t a = { it.area.x1 - edge - strip, it.area.y0 + 2, it.area.x1 - edge, it.area.y1 - 2 };
        canvas_image_part(cover, a, (cover->width - strip) / 2, cover->height / 3);
        r->text_right = a.x0 - 8;
        r->hide_detail = true;
    }
    r->color = look_luma(color) > 0.52f ? STL_DARK : STL_DEFAULT;
}

static void panel (area_t a, look_panel_t kind) {
    switch (kind) {
        case PANEL_ABOUT: {
            area_t card = { a.x0 - 10, a.y0 - 8, a.x1 + 10, a.y1 + 6 };
            look_glass((area_t) { card.x0 + 4, card.y0 + 5, card.x1 + 4, card.y1 + 5 }, RGBA32(0, 0, 0, 120));
            look_rect(card, paper);
            if (a.y1 - a.y0 > 60) {
                // Tape
                int middle = (a.x0 + a.x1) / 2;
                look_glass((area_t) { middle - 26, card.y0 - 8, middle + 26, card.y0 + 8 }, RGBA32(255, 250, 220, 150));
            }
            break;
        }
        case PANEL_DIALOG:
            draw_strings(a, 24);
            draw_board((area_t) { a.x0 - 4, a.y0 - 4, a.x1 + 4, a.y1 + 4 }, white);
            look_rect(a, blue);
            break;
        case PANEL_PAGE:
            look_rect((area_t) { a.x0 - 4, a.y0 - 2, a.x1 + 4, a.y1 + 2 }, blue);
            look_rect(a, RGBA32(24, 14, 30, 255));
            break;
        case PANEL_ACTIONS:
            draw_plank((area_t) { 0, a.y0 - 2, 640, 480 }, 0.6f);
            break;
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
    area_t label = look_area(x + (a->w * 0.20f), y + (h * 0.14f), a->w * 0.75f, h * 0.66f);
    look_rect(label, paper);
    look_text_block(&type, STL_DARK, label.x0 + 3, label.y0 + 4, label.x1 - label.x0 - 6, label.y1 - label.y0 - 4, a->name);
}

static void art (const look_art_t *a, look_screen_t screen) {
    // It stands on the floor.
    look_glass(look_area(a->x - (a->w / 2), a->y - 5, a->w + 6, 9), RGBA32(0, 0, 0, 110));
    if (!a->cover) {
        draw_case(a);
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
        look_box(t->cover, t->color, t->x, t->y - (h / 2), w, t->kick * 0.1f, 0, 0);
    }
}

static void letter (char c) {
    static const type_t type = LOOK_TYPE(BIG, STL_DARK, .align = ALIGN_CENTER);
    look_rect((area_t) { 340, 196, 420, 256 }, paper);
    look_rect((area_t) { 340, 196, 420, 204 }, blue);
    look_text(&type, STL_DARK, 340, 241, 80, (char[]) { c, '\0' });
}

const look_t look_friday = {
    .name = "Friday Night",
    .fonts = { "store21", "store30", "label16", "pen24" },
    .colors = {
        [STL_DEFAULT] = { 255, 255, 255, 255 }, [STL_GREEN] = { 130, 236, 130, 255 }, [STL_BLUE] = { 150, 200, 255, 255 },
        [STL_YELLOW] = { 255, 214, 64, 255 }, [STL_ORANGE] = { 255, 160, 60, 255 }, [STL_RED] = { 255, 110, 100, 255 },
        [STL_GRAY] = { 196, 184, 190, 255 }, [STL_DARK] = { 22, 18, 24, 255 }, [INK] = { 36, 52, 120, 255 }, [RED_INK] = { 176, 28, 32, 255 },
    },
    .color_count = COLORS,
    .images = { "wood", "glow" },
    .palette = {
        .border = { 250, 206, 40, 255 }, .progress_done = { 250, 206, 40, 255 }, .progress_bg = { 60, 30, 40, 255 },
        .scrollbar_bg = { 50, 34, 52, 255 }, .scrollbar_inactive = { 50, 34, 52, 255 }, .scrollbar_position = { 250, 206, 40, 255 },
        .dialog_bg = { 52, 62, 134, 255 }, .file_list_highlight = { 176, 28, 32, 255 }, .context_menu_highlight = { 176, 28, 32, 255 },
        .tab_inactive_border = { 52, 62, 134, 255 }, .tab_active_border = { 250, 206, 40, 255 },
        .tab_inactive_bg = { 52, 62, 134, 255 }, .tab_active_bg = { 176, 28, 32, 255 },
    },
    .background = background, .panel = panel, .tab = tab, .row = row, .key = key, .button = button,
    .shelf = shelf, .tile = tile, .art = art, .letter = letter,

    .tabs = { 36, 22, 568, 22 }, .tab_gap = 14, .actions_y = 433,
    .list = { 30, 54, 374, 366 }, .row_height = 24, .row_indent = 32, .row_base = 7, .row_overhang = 40, .row_spread = 2, .selected_height = 38,
    .list_art = { 522, 188, 164, 132 }, .list_about = { 446, 210, 156, 202 },
    .discover_about = { 44, 374, 552, 42 }, .shelf_y = 46, .shelf_height = 158, .tile_y = 125, .heading_x = 40, .heading_base = 142,
    .game_art = { 170, 408, 250, 340 }, .game_about = { 350, 44, 246, 226 }, .buttons = { 340, 290, 266, 34 },
    .fact_gap = 2, .body_gap = 4,

    .page_title = LOOK_TYPE(BODY, STL_YELLOW),
    .tab_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true), .tab_selected_color = STL_DARK,
    .title = LOOK_TYPE(LABEL, STL_DARK, .spacing = -4), .big_title = LOOK_TYPE(BIG, STL_DARK, .spacing = -8),
    .row_text = LOOK_TYPE(BODY, STL_DEFAULT), .row_selected_text = LOOK_TYPE(BODY, STL_DEFAULT), .detail = LOOK_TYPE(BODY, STL_GRAY),
    .heading = LOOK_TYPE(LABEL, STL_DARK), .heading_selected_color = STL_DARK,
    .fact = LOOK_TYPE(BODY, RED_INK), .body = LOOK_TYPE(HAND, INK, .spacing = -5),
    .button_text = LOOK_TYPE(BODY, STL_DEFAULT, .align = ALIGN_CENTER, .upper = true), .button_selected_color = STL_DARK,
    .bar_stiffness = 640, .bar_damping = 33,
};
