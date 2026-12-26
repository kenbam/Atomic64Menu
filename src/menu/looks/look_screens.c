/**
 * @file look_screens.c
 * @brief Lists of games, Discover and the page of a game, for all looks
 * @ingroup menu
 */

#include <math.h>
#include <string.h>

#include "../canvas.h"
#include "../library_index.h"
#include "look_draw.h"
#include "utils/utils.h"

#define ROWS_MAX        (24)
#define TILES           (4)         // In a shelf
#define CALM_SECONDS    (0.25f)     // Faster steps than this don't turn the art
#define SLIDE_WAIT      (0.8f)
#define SLIDE_SPEED     (40.0f)
#define SLIDE_END       (1.0f)
#define BUTTONS_HEIGHT  (130)

static spring_t scroll, bar, turn, lift, kick;
static float still_for;             // Seconds since the selection changed
static int last_selected = -1, last_key = -2;
static int top;
static area_t rows_clip;

/** The large style if every word fits in it, else a smaller one. */
static const type_t *fitting (const type_t *large, int width, const char *text) {
    const type_t *smaller = large == &look_active->big_title ? &look_active->title : large == &look_active->title ? &look_active->row_text : NULL;
    char word[64];
    for (const char *at = text; *at;) {
        size_t length = strcspn(at, " ");
        snprintf(word, sizeof(word), "%.*s", (int)length, at);
        if (look_text_width(large, word) > width - 8) {
            return smaller ? fitting(smaller, width, text) : large;
        }
        at += length + strspn(at + length, " ");
    }
    return large;
}

/** `key` is different for each thing that can be selected. */
static void step_motion (int key, int step) {
    still_for += look_dt;
    if (key != last_key) {
        bool calm = still_for > CALM_SECONDS;
        turn = (spring_t) { .value = calm ? 1.0f : 0.0f, .started = true };
        lift = (spring_t) { .value = 0.0f, .started = true };
        kick.speed += calm ? step * 5.0f : 0.0f;
        last_key = key;
        still_for = 0.0f;
    }
    look_step(&turn, 0.0f, 180, 18);
    look_step(&lift, 1.0f, 420, 26);
    look_step(&kick, 0.0f, 180, 18);
}

/** As wide as the place, but not higher than it. */
static float art_width (const box_t *place, const surface_t *cover) {
    return cover && place->h ? fminf(place->w, (float)place->h * cover->width / cover->height) : place->w;
}

static void draw_art (const box_t *place, int game, const char *name, bool is_folder, bool is_favorite, const surface_t *cover, look_screen_t screen) {
    if (!look_active->art) {
        return;
    }
    cover = cover ? cover : look_cover(game);
    float width = art_width(place, cover);
    look_active->art(&(look_art_t) {
        .game = game, .name = name, .cover = cover, .color = look_color(game, name), .is_folder = is_folder, .is_favorite = is_favorite,
        .x = place->x, .y = place->y, .w = width, .turn = turn.value, .kick = kick.value,
    }, screen);
}

static void draw_about_panel (const box_t *box) {
    if (look_active->panel) {
        look_active->panel(look_area(box->x, box->y, box->w, box->h), PANEL_ABOUT);
    }
}

static void format_facts (char *out, size_t size, const library_game_t *info) {
    int length = info->year ? snprintf(out, size, "%d", info->year) : 0;
    out[length] = '\0';
    if (info->players_max > 1) {
        snprintf(out + length, size - length, "%s%d-%d players", length ? ", " : "", info->players_min, info->players_max);
    } else if (info->players_max == 1) {
        snprintf(out + length, size - length, "%s1 player", length ? ", " : "");
    }
}

/** Title, facts and what the game is about, from the top of the box down. */
static void draw_about (const box_t *box, const type_t *title, const char *name, const char *facts, const char *kind, const char *played, const char *hook) {
    const look_t *look = look_active;
    int y = box->y, bottom = box->y + box->h;
    if (title && name[0]) {
        const type_t *fits = fitting(title, box->w, name);
        y += look_text_block(fits, title->color, box->x, y, box->w, box->h * 2 / 3, name) + look->fact_gap;
    }
    const char *lines[] = { facts, kind, played };
    for (int i = 0; i < 3; i++) {
        if (lines[i][0] && bottom - y > 20) {
            y += look_text_block(&look->fact, look->fact.color, box->x, y, box->w, MIN(bottom - y, 48), lines[i]);
        }
    }
    y += look->body_gap;
    if (bottom - y > 20) {
        look_text_block(&look->body, look->body.color, box->x, y, box->w, bottom - y, hook);
    }
}

static float scroll_to (int count, int selected, float row, float height) {
    int visible = height / row;
    top = selected < top + 2 ? selected - 2 : top;
    top = selected > top + visible - 3 ? selected - visible + 3 : top;
    top = MAX(0, MIN(top, count - visible));
    if (fabsf(scroll.value - (top * row)) > height) {
        scroll.started = false;
        bar.started = false;
    }
    look_step(&scroll, top * row, 420.0f, 41.0f);
    return scroll.value;
}

/** How far a long name has moved to the left, so that one can read its end. */
static float get_slide (int hidden) {
    float at = still_for - SLIDE_WAIT;
    if (hidden <= 0 || at < 0.0f) {
        return 0.0f;
    }
    at = fmodf(at, SLIDE_WAIT + (hidden / SLIDE_SPEED) + SLIDE_END);
    return fminf(hidden, at * SLIDE_SPEED);
}

static void clip_rows (void) {
    canvas_set_clip(rows_clip.x0, rows_clip.y0, rows_clip.x1, rows_clip.y1);
}

static void draw_nothing (const void *data, const area_t *part) {
}

/** While the list scrolls all of it changes. One large area is drawn faster than many small ones that overlap. */
static void redraw_list_at_once (void) {
    static uint32_t frame = 0;
    if (look_active->bar_over_text && fabsf(scroll.speed) > 20.0f) {
        frame++;
        canvas_custom(rows_clip, draw_nothing, &frame, sizeof(frame));
    }
}

static void clip_to_list (void) {
    const box_t *list = &look_active->list;
    // The selected row can be larger than its place.
    int more = look_active->selected_height ? (look_active->selected_height - look_active->row_height) / 2 : 0;
    rows_clip = (area_t) { MAX(0, list->x - 40), list->y - more, list->x + list->w + look_active->row_overhang, list->y + list->h };
    clip_rows();
}

static void draw_row_text (const look_row_t *row, const list_row_t *text) {
    const look_t *look = look_active;
    const type_t *type = row->selected ? &look->row_selected_text : &look->row_text;
    float base = row->y + (row->h / 2) + look->row_base;
    int right = row->text_right;
    if (text->detail[0] && !row->hide_detail) {
        int width = look_text_width(&look->detail, text->detail) + 1;
        look_text(&look->detail, row->selected ? row->color : look->detail.color, right - width, base, width, text->detail);
        right -= width + 12;
    }
    int width = right - row->text_x;
    float slide = 0.0f;
    if (row->selected) {
        int full = look_text_width(type, text->text) + (text->note[0] ? look_text_width(&look->detail, text->note) + 8 : 0);
        slide = get_slide(full - width);
        if (slide > 0.0f) {
            area_t name = look_area(row->text_x, row->y, right - row->text_x, row->h);
            if (area_intersect(&name, &rows_clip)) {
                canvas_set_clip(name.x0, name.y0, name.x1, name.y1);
                look_text_note(type, row->color, row->text_x - slide, base, full + 4, text->text, text->note);
                clip_rows();
            }
            return;
        }
    }
    look_text_note(type, row->color, row->text_x, base, width, text->text, text->note);
}

void look_draw_list (int count, int selected, list_get_row_t get_row, void *arg) {
    static list_row_t rows[ROWS_MAX];
    const look_t *look = look_active;
    const box_t *list = &look->list;
    if (count <= 0) {
        return;
    }
    selected = MAX(0, MIN(selected, count - 1));
    const float height = look->row_height;
    float from = scroll_to(count, selected, height, list->h);
    look_step(&bar, selected * height, look->bar_stiffness, look->bar_damping);

    int first = MAX(0, (int)((from + 2) / height)), last = MIN(count - 1, (int)((from + list->h - 3) / height));
    first = MIN(first, selected);
    last = MIN(MAX(last, selected), first + ROWS_MAX - 1);
    for (int i = first; i <= last; i++) {
        list_row_t *row = &rows[i - first];
        row->text[0] = row->note[0] = row->detail[0] = '\0';
        row->style = STL_DEFAULT;
        row->detail_style = STL_GRAY;
        row->bar = 0;
        row->game = -1;
        row->is_folder = false;
        get_row(arg, i, row);
    }
    const list_row_t *now = &rows[selected - first];
    look_cover(now->game);      // This one first
    step_motion(now->game >= 0 ? now->game : -2 - selected, selected > last_selected ? 1 : -1);
    last_selected = selected;

    if (look->art_first) {
        draw_art(&look->list_art, now->game, now->text, now->is_folder, false, NULL, LOOK_LIST);
    }
    clip_to_list();
    redraw_list_at_once();
    area_t bar_area = look_area(list->x, list->y + bar.value - from, list->w, height);
    if (!look->row && look->selection && !look->bar_over_text) {
        look->selection(bar_area, bar.speed);
    }
    look_row_t drawn[ROWS_MAX];
    const list_row_t *texts[ROWS_MAX];
    int drawn_count = 0;
    float grow = look->selected_height ? look->selected_height - height : 0;
    // The selected one comes last, because it can be larger. Otherwise the order stays, so that only what changes is drawn again.
    for (int i = first; i <= last + !look->bar_over_text; i++) {
        if (i == selected && !look->bar_over_text) {
            continue;
        }
        int index = i <= last ? i : selected;
        const list_row_t *text = &rows[index - first];
        bool on = index == selected;
        float away = on ? 0.0f : fmaxf(-1.0f, fminf(1.0f, index - (bar.value / height)));
        float y = (index * height) - from + (away * (look->row_spread + (grow / 2)));
        if (y + height < 4 || y > list->h - 4) {
            continue;
        }
        float out = on ? lift.value : 0.0f;
        look_row_t row = {
            .x = list->x, .y = list->y + y - (grow * out / 2), .w = list->w, .h = height + (grow * out),
            .out = out, .bar = text->bar, .game = text->game, .name = text->text, .selected = on, .is_folder = text->is_folder,
            .moves = fabsf(scroll.speed) > 20.0f,
            .text_x = list->x + look->row_indent, .text_right = list->x + list->w - look->row_indent,
            .color = on && !look->bar_over_text ? look->row_selected_color : look->row_text.color,
        };
        if (look->row) {
            look->row(&row);
        }
        if (!look->bar_over_text) {
            draw_row_text(&row, text);
        } else if (drawn_count < ROWS_MAX) {
            drawn[drawn_count] = row;
            texts[drawn_count++] = text;
        }
    }
    if (look->bar_over_text) {
        // Texts are drawn faster when nothing else comes between them.
        for (int i = 0; i < drawn_count; i++) {
            draw_row_text(&drawn[i], texts[i]);
        }
        look->selection(bar_area, bar.speed);
        if (area_intersect(&rows_clip, &bar_area)) {
            clip_rows();
            for (int i = 0; i < drawn_count; i++) {
                if (drawn[i].y < rows_clip.y1 && drawn[i].y + drawn[i].h > rows_clip.y0) {
                    drawn[i].color = look->row_selected_color;
                    drawn[i].selected = true;
                    draw_row_text(&drawn[i], texts[i]);
                }
            }
        }
    }
    canvas_reset_clip();

    if (!look->art_first) {
        draw_art(&look->list_art, now->game, now->text, now->is_folder, false, NULL, LOOK_LIST);
    }
    draw_about_panel(&look->list_about);
    if (now->game >= 0) {
        const library_game_t *info = library_index_get(now->game);
        char facts[48];
        format_facts(facts, sizeof(facts), info);
        draw_about(&look->list_about, &look->title, library_index_text(info->title), facts, "", now->detail, library_index_text(info->hook));
    } else {
        draw_about(&look->list_about, &look->title, now->text, now->note, "", now->detail, "");
    }
    look_draw_position(selected, count);
}

void look_draw_letter (char letter) {
    if (look_active->letter) {
        look_active->letter(letter);
    }
}

static void draw_shelf (const look_shelf_t *shelf, int y, bool selected) {
    const look_t *look = look_active;
    char position[16];
    snprintf(position, sizeof(position), "%d/%d", shelf->selected + 1, shelf->count);
    int color = selected ? look->heading_selected_color : look->heading.color;
    int width = look_text_width(&look->heading, shelf->title), more = look_text_width(&look->heading, position);
    if (look->shelf) {
        look->shelf(y, selected, width + more + 34);
    }
    look_text(&look->heading, color, look->heading_x, y + look->heading_base, 440, shelf->title);
    look_text(&look->heading, color, look->heading_x + width + 14, y + look->heading_base, more + 2, position);
}

void look_draw_shelves (const look_shelf_t *shelves, int count, int first, int selected) {
    const look_t *look = look_active;
    int game = -1;
    if (selected >= first && selected < first + count && shelves[selected - first].count > 0) {
        const look_shelf_t *now = &shelves[selected - first];
        game = now->games[now->selected];
    }
    look_cover(game);
    step_motion(game, 1);
    for (int i = 0; i < count; i++) {
        draw_shelf(&shelves[i], look->shelf_y + (i * look->shelf_height), first + i == selected);
    }
    // The selected one comes last, because it is larger.
    for (int i = 0; look->tile && i < 2 * count * TILES; i++) {
        const look_shelf_t *shelf = &shelves[(i / TILES) % count];
        int row = (i / TILES) % count, start = (shelf->selected / TILES) * TILES, k = start + (i % TILES);
        bool on = first + row == selected && k == shelf->selected;
        if (k >= shelf->count || on != (i >= count * TILES)) {
            continue;
        }
        const char *name = library_index_text(library_index_get(shelf->games[k])->title);
        look->tile(&(look_art_t) {
            .game = shelf->games[k], .name = name, .cover = look_cover(shelf->games[k]), .color = look_color(shelf->games[k], name),
            .x = 107 + ((k - start) * 142), .y = look->shelf_y + (row * look->shelf_height) + look->tile_y, .w = 130,
            .kick = (((k * 7) % 5) - 2) * 0.5f,
        }, on ? lift.value : 0.0f, on);
    }
    const box_t *about = &look->discover_about;
    draw_about_panel(about);
    if (game >= 0) {
        const library_game_t *info = library_index_get(game);
        char facts[48];
        format_facts(facts, sizeof(facts), info);
        int width = look_text_width(&look->fact, facts) + 2;
        const char *title = library_index_text(info->title);
        // Next to a long title there is no room for the facts.
        bool is_long = look_text_width(&look->title, title) > about->w - width - 12;
        look_text(&look->title, look->title.color, about->x, about->y + 16, about->w - (is_long ? 0 : width + 12), title);
        look_text(&look->fact, look->fact.color, about->x + about->w - width, about->y + (is_long ? 36 : 16), width, facts);
        look_text(&look->body, look->body.color, about->x, about->y + 36, about->w - (is_long ? width + 12 : 0), library_index_text(info->hook));
    }
}

component_rect_t look_draw_game (const look_game_t *game) {
    const look_t *look = look_active;
    char facts[48] = "", kind[128] = "";
    const char *hook = "";
    if (game->game >= 0) {
        const library_game_t *info = library_index_get(game->game);
        const char *genres = library_index_text(info->genres), *developer = library_index_text(info->developer);
        format_facts(facts, sizeof(facts), info);
        snprintf(kind, sizeof(kind), "%s%s%s", genres, genres[0] && developer[0] ? " by " : "", developer);
        hook = library_index_text(info->hook);
    }
    step_motion(game->game, 1);
    draw_art(&look->game_art, game->game, game->title, false, game->is_favorite, game->art, LOOK_GAME);
    draw_about_panel(&look->game_about);
    const box_t *big = &look->game_title;
    if (big->w) {
        // On its own, from the lower edge up
        const type_t *fits = fitting(&look->big_title, big->w, game->title);
        int y = big->y + big->h - look_text_block(fits, look->big_title.color, -1, 0, big->w, big->h, game->title);
        look_text_block(fits, STL_DARK, big->x + 3, y + 3, big->w, big->h, game->title);
        look_text_block(fits, look->big_title.color, big->x, y, big->w, big->h, game->title);
    }
    draw_about(&look->game_about, big->w ? NULL : &look->big_title, game->title, facts, kind, game->played, hook);

    const box_t *b = &look->buttons;
    int step = game->button_count ? MIN(b->h, BUTTONS_HEIGHT / game->button_count) : 0;
    for (int i = 0; i < game->button_count; i++) {
        bool on = i == game->button_selected;
        area_t area = look_area(b->x, b->y + (i * step), b->w, step - 5);
        if (look->button) {
            look->button(area, on);
        }
        int color = on ? look->button_selected_color : look->button_text.color;
        look_text(&look->button_text, color, b->x + 8, area.y0 + ((step - 5) / 2) + look->row_base, b->w - 16, game->buttons[i]);
    }

    const surface_t *art = game->art ? game->art : look_cover(game->game);
    float width = art_width(&look->game_art, art);
    float height = art ? width * art->height / art->width : width * 0.72f;
    return (component_rect_t) { look->game_art.x - (width / 2), look->game_art.y - height, width, height };
}
