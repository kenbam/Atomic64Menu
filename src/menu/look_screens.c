/**
 * @file look_screens.c
 * @brief Test build: the file list, Discover and the game page. All looks share them, a look only has data and shapes.
 * @ingroup menu
 */

#ifdef FEATURE_LOOK

#include <ctype.h>
#include <math.h>
#include <string.h>

#include "browser_entry.h"
#include "look_internal.h"

static spring_t scroll, bar, turn, lift, kick, tab_x, tab_width;
static int last_selected = -1, last_game = -2;

/** Text in one of the styles of the look. Returns the height, or draws one line if the area has no height. */
static float write (const look_t *look, const type_t *type, int color, float x, float y, int width, int height, const char *text) {
    char changed[160];
    if (type->upper) {
        size_t i = 0;
        for (; text[i] && i < sizeof(changed) - 1; i++) {
            changed[i] = toupper((uint8_t)text[i]);
        }
        changed[i] = '\0';
        text = changed;
    }
    color = color < 0 ? type->color : color;
    if (height > 0) {
        return look_text_wrap(type->font, color, type->align, x, y, width, height, type->spacing, text);
    }
    look_text(type->font, color, type->align, x, y, width, text);
    return 0.0f;
}

static void draw_tabs (const look_t *look, int selected) {
    static const char *names[] = { "Files", "History", "Favorites", "Playtime", "Discover" };
    int x[5], width[5], at = look->tabs.x;
    for (int i = 0; i < 5; i++) {
        x[i] = at;
        width[i] = look->tab_widths[i];
        at += width[i] + look->tab_gap;
    }
    look_step(&tab_x, x[selected], 300, 24);
    look_step(&tab_width, width[selected], 300, 24);
    for (int i = 0; i < 5 && look->tab; i++) {
        look->tab(x[i], look->tabs.y, width[i], look->tabs.h, false);
    }
    look->tab_selected(tab_x.value, look->tabs.y, tab_width.value, look->tabs.h);
    for (int i = 0; i < 5; i++) {
        write(look, &look->tab_text, i == selected ? look->tab_on : look->tab_text.color, x[i], look->tabs.y + look->tabs.h - look->tab_base, width[i], 0, names[i]);
    }
}

static void draw_actions (const look_t *look, const char *a) {
    const char *letters[] = { "A", "B", "S" }, *texts[] = { a, "Back", "Search" };
    static const color_t colors[] = { { 44, 84, 224, 255 }, { 16, 140, 56, 255 }, { 204, 28, 36, 255 } };
    for (int i = 0; i < 3; i++) {
        float x = 36 + (i * 96);
        look->key(x, 432, colors[i]);
        look_text(look->action_text.font, C_WHITE, ALIGN_CENTER, x - 1, 432 + look->key_base, 24, letters[i]);
        write(look, &look->action_text, -1, x + 28, 432 + look->key_base, 90, 0, texts[i]);
    }
}

/** The large style if every word fits in it, else the normal one. */
static const type_t *fitting (const look_t *look, const type_t *large, int width, const char *text) {
    char word[64];
    for (const char *at = text; *at;) {
        size_t n = strcspn(at, " ");
        snprintf(word, sizeof(word), "%.*s", (int)n, at);
        for (int i = 0; large->upper && word[i]; i++) {
            word[i] = toupper((uint8_t)word[i]);
        }
        if (look_width(large->font, word) > width) {
            return large == &look->title ? &look->row_text : fitting(look, &look->title, width, text);
        }
        at += n + strspn(at + n, " ");
    }
    return large;
}

/** Title, facts and the line about the game, from the top of the area down. */
static void draw_about (const look_t *look, const area_t *area, int game, const type_t *title, bool with_kind) {
    const library_game_t *info = library_index_get(game);
    char text[128];
    float y = area->y, bottom = area->y + area->h;
    if (title) {
        const type_t *fits = fitting(look, title, area->w, library_index_text(info->title));
        y += write(look, fits, title->color, area->x, y, area->w, area->h / 2, library_index_text(info->title)) + look->fact_gap;
    }
    look_facts(game, text, sizeof(text));
    y += write(look, &look->fact, -1, area->x, y, area->w, 40, text) + look->body_gap;
    if (with_kind) {
        look_kind(game, text, sizeof(text));
        write(look, &look->body, look->quiet, area->x, y + 17, area->w, 0, text);
        y += 26 + look->body_gap;
    }
    if (bottom - y > 6) {
        write(look, &look->body, -1, area->x, y, area->w, bottom - y, library_index_text(info->hook));
    }
}

/** The art turns in when the selection changes. */
static void draw_art (const look_t *look, const art_t *art, int game, const char *name) {
    const surface_t *cover = look_cover(game);
    float width = cover && cover->height > cover->width ? art->width * 0.72f : art->width;
    look->art(cover, look_color(game, name), art->x, art->y, width, turn.value, kick.value);
}

static void changed_to (int game, int step) {
    if (game != last_game) {
        turn = (spring_t) { .value = 1.0f, .started = true };
        lift = (spring_t) { .value = 0.0f, .started = true };
        kick.speed += step * 5.0f;
        last_game = game;
    }
    look_step(&turn, 0.0f, 90, 11);
    look_step(&lift, 1.0f, 260, 15);
    look_step(&kick, 0.0f, 160, 11);
}

void look_screen_list (const look_t *look, menu_t *menu) {
    int count = menu->browser.entries, selected = menu->browser.selected;
    int game = look_entry_game(menu, selected);
    const char *name = menu->browser.list[selected].name;
    look_cover(game);
    changed_to(game >= 0 ? game : -2 - selected, selected - last_selected > 0 ? 1 : -1);
    last_selected = selected;
    look->background(LOOK_LIST, look_color(game, name));
    if (look->art_first) {
        draw_art(look, &look->list_art, game, name);
    }
    draw_tabs(look, 0);

    const area_t *list = &look->list;
    float top = look_scroll(&scroll, count, selected, look->row_height, list->h);
    look_step(&bar, selected * look->row_height, look->bar_stiffness, look->bar_damping);
    rdpq_set_scissor(MAX(0, list->x - 40), list->y, list->x + list->w + look->row_overhang, list->y + list->h);
    if (!look->row) {
        look->selection(list->x, list->y + bar.value - top, list->w, look->row_height, bar.speed);
    }
    int first = MAX(0, (int)((top + 2) / look->row_height)), last = MIN(count - 1, (int)((top + list->h - 3) / look->row_height));
    // The selected one comes last, because it can be larger
    for (int i = first; i <= last + 1; i++) {
        int index = i <= last ? i : selected;
        if ((i == selected && i <= last) || index < first || index > last) {
            continue;
        }
        list_row_t row = { 0 };
        browser_entry_get_row(menu, index, &row);
        bool on = index == selected;
        float offset = (index * look->row_height) - top + (on ? 0.0f : look->row_spread * fmaxf(-1.0f, fminf(1.0f, index - (bar.value / look->row_height))));
        if (offset + look->row_height < 8 || offset > list->h - look->row_height + 4) {
            continue;
        }
        row_look_t draw = { .x = list->x, .y = list->y + offset, .w = list->w, .h = look->row_height,
            .color = on ? look->row_on : look->row_text.color, .out = on ? lift.value : 0.0f };
        if (look->row) {
            look->row(&draw, look_entry_game(menu, index), menu->browser.list[index].name, on);
        }
        int right = row.detail[0] && !draw.has_art ? 78 : 0;
        float base = draw.y + (draw.h / 2) + look->row_base;
        write(look, on ? &look->row_selected_text : &look->row_text, draw.color, draw.x + look->row_indent, base, draw.w - (2 * look->row_indent) - right - draw.has_art, 0, row.text);
        if (right) {
            look_text(look->body.font, on ? draw.color : look->quiet, ALIGN_RIGHT, draw.x + draw.w - look->row_indent - 70, base, 70, row.detail);
        }
    }
    rdpq_set_scissor(0, 0, 640, 480);

    if (!look->art_first) {
        draw_art(look, &look->list_art, game, name);
    }
    if (look->panel) {
        look->panel(&look->list_about);
    }
    if (game >= 0) {
        draw_about(look, &look->list_about, game, &look->title, false);
    } else {
        write(look, &look->title, -1, look->list_about.x, look->list_about.y, look->list_about.w, look->list_about.h, name);
    }
    draw_actions(look, "Open");
    char text[32];
    snprintf(text, sizeof(text), "%d of %d", selected + 1, count);
    look_text(look->action_text.font, look->action_text.color, ALIGN_RIGHT, 480, 432 + look->key_base, 124, text);
}

void look_screen_discover (const look_t *look, const look_row_t *rows, int count, int selected) {
    const look_row_t *now = &rows[selected];
    int game = now->count ? now->games[now->selected] : -1;
    int first = MIN(selected, MAX(0, count - 2));
    look_cover(game);
    changed_to(game, 1);
    look->background(LOOK_DISCOVER, look_color(game, ""));
    draw_tabs(look, 4);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = first; i < count && i < first + 2; i++) {
            const look_row_t *r = &rows[i];
            int y = 54 + ((i - first) * 158), start = (r->selected / 4) * 4;
            if (pass == 0) {
                if (look->shelf) {
                    look->shelf(y, i == selected);
                }
                write(look, &look->heading, look->heading_colors[i == selected], 40, y + look->heading_base, 460, 0, r->title);
                look_textf(look->body.font, look->heading_colors[i == selected], ALIGN_RIGHT, 500, y + look->heading_base, 100, "%d/%d", r->selected + 1, r->count);
            }
            for (int k = start; k < r->count && k < start + 4; k++) {
                bool on = i == selected && k == r->selected;
                if (on != (pass == 1)) {
                    continue;
                }
                const surface_t *cover = look_cover(r->games[k]);
                look->tile(cover, look_color(r->games[k], ""), 107 + ((k - start) * 142), y + look->tile_y, on ? lift.value : 0.0f, on, k);
            }
        }
    }
    if (look->panel) {
        look->panel(&look->discover_about);
    }
    if (game >= 0) {
        char facts[64];
        const area_t *a = &look->discover_about;
        const library_game_t *info = library_index_get(game);
        look_facts(game, facts, sizeof(facts));
        write(look, &look->title, -1, a->x, a->y, a->w - 180, 0, library_index_text(info->title));
        look_text(look->fact.font, look->fact.color, ALIGN_RIGHT, a->x + a->w - 170, a->y, 170, facts);
        write(look, &look->body, -1, a->x, a->y + 23, a->w, 0, library_index_text(info->hook));
    }
    draw_actions(look, "Open");
}

void look_screen_game (const look_t *look, int game) {
    static const char *items[] = { "Play", "Cheats and mods", "More like this", "Controller Pak" };
    changed_to(game, 1);
    look->background(LOOK_GAME, look_color(game, ""));
    if (game < 0) {
        return;
    }
    draw_art(look, &look->game_art, game, "");
    if (look->panel) {
        look->panel(&look->game_about);
    }
    const area_t *t = &look->game_title;
    if (t->w) {
        const char *title = library_index_text(library_index_get(game)->title);
        const type_t *fits = fitting(look, &look->big_title, t->w, title);
        float height = write(look, fits, -1, -1, 0, t->w, t->h, title);
        write(look, fits, C_DARK, t->x + 4, t->y + t->h - height + 4, t->w, t->h, title);
        write(look, fits, -1, t->x, t->y + t->h - height, t->w, t->h, title);
    }
    draw_about(look, &look->game_about, game, t->w ? NULL : &look->big_title, true);
    const area_t *b = &look->buttons;
    for (int i = 0; i < 4; i++) {
        float y = b->y + (i * b->h);
        look->button(b->x, y, b->w, b->h - 6, i == 0);
        write(look, &look->button_text, i == 0 ? look->button_on : -1, b->x, y + (b->h / 2) + 3, b->w, 0, items[i]);
    }
    draw_actions(look, "Play");
}

#endif
