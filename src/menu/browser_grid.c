/**
 * @file browser_grid.c
 * @brief A list of games as a grid of covers.
 * @ingroup menu
 */

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/param.h>

#include <libdragon.h>

#include "browser_grid.h"
#include "cover_pack.h"
#include "fonts.h"
#include "game_type.h"
#include "library_index.h"
#include "path.h"
#include "rom_info.h"
#include "sound.h"
#include "ui_clock.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "views/views.h"
#include "utils/memory.h"

#define COLUMNS         (4)
#define ROWS            (3)
#define PAGE            (COLUMNS * ROWS)
#define GAP             (4)
#define TILE_WIDTH      (COVER_PACK_WIDTH)
#define TILE_HEIGHT     (COVER_PACK_HEIGHT)
#define SCROLLBAR_WIDTH (5)
#define CAPTION_Y       (VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 2)
#define GRID_X          (VISIBLE_AREA_X0 + 3)
#define GRID_Y          (CAPTION_Y + 22)
#define GRID_X1         (VISIBLE_AREA_X1 - SCROLLBAR_WIDTH - 4)

#define SLOTS           (3 * PAGE)      // This page, the next and the last
#define SLOTS_4MB       (2 * PAGE)
#define COVER_BYTES     (COVER_PACK_WIDTH * COVER_PACK_HEIGHT * 2 + 1024)
#define OTHER_BYTES     (160 * 1024)    // What the rest of the menu needs while the grid is open
#define PAGE_BYTES      (400 * 1024)    // What another screen needs
#define RETRY_TICKS     (30)            // After a read error
#define TRIES           (5)

/** The cover of a game. It stays when another list is shown, for the way back. */
typedef struct {
    uint64_t key;                       /**< path_make_key() of the game, 0 when free */
    surface_t *cover;                   /**< From the cover pack. Without one, `boxart` finds the image. */
    component_boxart_t *boxart;
    uint32_t last_used_frame;
    bool failed;                        /**< The card could not be read */
    uint8_t tries;
    uint32_t tried_at;
} slot_t;

static slot_t slots[SLOTS];
static uint32_t frame = 0;
static component_rect_t selected_area;  // Of the cover, where it was drawn last

/** The keys of the games around the open page, because making one takes a while. */
static struct {
    const void *id;
    int first;
    bool is_known[SLOTS];
    uint64_t key[SLOTS];                // 0 for what can't have a cover
} keys;

static void cover_free(void *arg) {
    surface_free(arg);
    free(arg);
}

void browser_grid_cover_free(surface_t *cover) {
    if (cover) {
        cover_pack_wait(cover);
        // The frame that was just queued may still draw it.
        canvas_call_deferred(cover_free, cover);
    }
}

static void slot_free(slot_t *slot) {
    browser_grid_cover_free(slot->cover);
    if (slot->boxart) {
        ui_components_boxart_free(slot->boxart);
    }
    *slot = (slot_t) { 0 };
}

void browser_grid_refresh(void) {
    keys.id = NULL;
}

static uint64_t get_key(const browser_grid_list_t *list, int index) {
    int page = (list->selected / PAGE) * PAGE;
    if (keys.id != list->id || keys.first != page - PAGE) {
        keys.id = list->id;
        keys.first = page - PAGE;
        memset(keys.is_known, 0, sizeof(keys.is_known));
    }
    int i = index - keys.first;
    if (index < 0 || index >= list->count || i < 0 || i >= SLOTS) {
        return 0;
    }
    if (!keys.is_known[i]) {
        char path[512];
        keys.key[i] = list->get_game(list->arg, index, path, sizeof(path)) ? path_make_key(path) : 0;
        keys.is_known[i] = true;
    }
    return keys.key[i];
}

static slot_t *find_slot(uint64_t key) {
    for (int i = 0; key != 0 && i < SLOTS; i++) {
        if (slots[i].key == key) {
            return &slots[i];
        }
    }
    return NULL;
}

/** @param unused Only one that isn't on the screen. Returns NULL if there is none. */
static slot_t *find_oldest(bool unused) {
    slot_t *oldest = NULL;
    for (int i = 0; i < SLOTS; i++) {
        if (slots[i].key && !(unused && slots[i].last_used_frame == frame) && (!oldest || slots[i].last_used_frame < oldest->last_used_frame)) {
            oldest = &slots[i];
        }
    }
    return oldest;
}

static slot_t *take_slot(void) {
    int count = is_memory_expanded() ? SLOTS : SLOTS_4MB;
    for (int i = 0; i < count; i++) {
        if (!slots[i].key) {
            return &slots[i];
        }
    }
    slot_t *slot = find_oldest(false);
    slot_free(slot);
    return slot;
}

/** Make room for a cover. What was freed can be used in the next frame, so the answer is false until then. */
static bool has_room(menu_t *menu, bool visible) {
    if (memory_is_free(COVER_BYTES + OTHER_BYTES)) {
        return true;
    }
    if (!visible) {
        return false;
    }
    slot_t *oldest = find_oldest(true);
    if (oldest) {
        slot_free(oldest);
        return false;
    }
    if (ui_components_boxart_forget_oldest()) {
        return false;
    }
    // The page of the selected game, which isn't open
    view_load_rom_forget(menu);
    return true;
}

void browser_grid_leave(const browser_grid_list_t *list) {
    if (memory_is_free(PAGE_BYTES)) {
        return;
    }
    // The cover of the selected game can still be moving to its page.
    slot_t *selected = find_slot(get_key(list, list->selected));
    for (int i = 0; i < SLOTS; i++) {
        if (&slots[i] != selected) {
            slot_free(&slots[i]);
        }
    }
    while (ui_components_boxart_forget_oldest());
}

void browser_grid_clear(void) {
    for (int i = 0; i < SLOTS; i++) {
        slot_free(&slots[i]);
    }
}

/** Find the image of a game that the pack doesn't have. The library knows what is in the header of the ROM. */
static void find_boxart(menu_t *menu, slot_t *slot, const char *path) {
    rom_quick_info_t info = { 0 };
    int game = library_index_find(path, 0);
    if (game >= 0) {
        info.check_code = library_index_get(game)->check_code;
        memcpy(info.game_code, library_index_get(game)->game_code, sizeof(info.game_code));
    }
    if (!info.game_code[0] && rom_info_read_quick(path, &info) != ROM_OK) {
        slot->failed = true;
        return;
    }
    slot->boxart = ui_components_boxart_init(menu->storage_prefix, info.check_code, info.game_code, info.title, IMAGE_BOXART_FRONT);
}

/** Load the cover of one game. */
static void load_slot(menu_t *menu, const browser_grid_list_t *list, int index, uint64_t key, int tries) {
    char path[512];
    if (!list->get_game(list->arg, index, path, sizeof(path))) {
        return;
    }
    cover_pack_open(menu->storage_prefix);
    surface_t *cover = cover_pack_load(path);
    if (!cover && !cover_pack_is_missing()) {
        return;     // Try again in the next frame
    }
    slot_t *slot = take_slot();
    *slot = (slot_t) { .key = key, .cover = cover, .last_used_frame = frame, .tries = tries + 1, .tried_at = ui_clock_ticks() };
    if (cover) {
        return;
    }
    if (game_type_is_emulated(path)) {
        slot->boxart = ui_components_boxart_init_file(menu->storage_prefix, path);
    } else if (!game_type_is_disk(path)) {
        find_boxart(menu, slot, path);
    }
}

/** Load the first missing cover from `first` to `last`. One per frame keeps the menu smooth. Returns false if there was one. */
static bool load_cover(menu_t *menu, const browser_grid_list_t *list, int first, int last, bool visible) {
    int step = (first <= last) ? 1 : -1;
    for (int i = first; i != last + step; i += step) {
        uint64_t key = get_key(list, i);
        slot_t *slot = find_slot(key);
        bool again = slot && slot->failed && slot->tries < TRIES && ui_clock_ticks() - slot->tried_at >= RETRY_TICKS;
        if (key == 0 || (slot && !again)) {
            continue;
        }
        if (!has_room(menu, visible) || !ui_components_boxart_has_room()) {
            return true;
        }
        int tries = slot ? slot->tries : 0;
        if (slot) {
            slot_free(slot);
        }
        load_slot(menu, list, i, key, tries);
        return false;
    }
    return true;
}

bool browser_grid_prepare(menu_t *menu, const browser_grid_list_t *list, bool defer_work) {
    static int last_selected = 0;
    static bool backwards = false;

    if (list->selected != last_selected) {
        backwards = list->selected < last_selected;
        last_selected = list->selected;
    }
    int page = (list->selected / PAGE) * PAGE;
    int page_end = page + PAGE - 1;

    frame++;
    for (int i = page; i <= page_end; i++) {
        slot_t *slot = find_slot(get_key(list, i));
        if (slot) {
            slot->last_used_frame = frame;
        }
    }
    if (defer_work) {
        return true;
    }

    int next = backwards ? page - 1 : page_end + 1;
    int next_end = backwards ? page - PAGE : page_end + PAGE;
    return !load_cover(menu, list, list->selected, list->selected, true) || !load_cover(menu, list, page, page_end, true)
        || !load_cover(menu, list, next, next_end, false);
}

bool browser_grid_move(menu_t *menu, int *selected, int count) {
    int step = menu->actions.go_fast ? PAGE : COLUMNS;
    int target = *selected;
    if (menu->actions.go_up) {
        target -= step;
    } else if (menu->actions.go_down) {
        target += step;
    } else if (menu->actions.go_left && !menu->actions.go_fast) {
        target--;
    } else if (menu->actions.go_right && !menu->actions.go_fast) {
        target++;
    }
    target = MAX(0, MIN(target, count - 1));
    if (count == 0 || target == *selected) {
        return false;
    }
    *selected = target;
    sound_play_effect(SFX_CURSOR);
    ui_components_cover_move_stop();
    return true;
}

/** Get the cover of a game and where it goes in its tile. Returns NULL if there is none, or not yet. */
static surface_t *get_image(const slot_t *slot, component_rect_t *area) {
    surface_t *image = !slot ? NULL : slot->cover ? slot->cover : slot->boxart ? slot->boxart->image : NULL;
    if (!image) {
        return NULL;
    }
    float scale = slot->cover ? 1.0f : fminf(area->width / image->width, area->height / image->height);
    int width = image->width * scale;
    int height = image->height * scale;
    area->x += ((int)area->width - width) / 2;
    area->y += ((int)area->height - height) / 2;
    area->width = width;
    area->height = height;
    return image;
}

void browser_grid_leave_to_game(const browser_grid_list_t *list) {
    component_rect_t area = { 0 };
    surface_t *image = get_image(find_slot(get_key(list, list->selected)), &area);
    if (image && selected_area.width > 0) {
        ui_components_cover_move_start(image, selected_area);
    }
}

static void draw_border(int x0, int y0, int x1, int y1, int size, color_t color) {
    canvas_fill(x0, y0, x1, y0 + size, color);
    canvas_fill(x0, y1 - size, x1, y1, color);
    canvas_fill(x0, y0 + size, x0 + size, y1 - size, color);
    canvas_fill(x1 - size, y0 + size, x1, y1 - size, color);
}

static void draw_selection(int x0, int y0, int x1, int y1) {
    draw_border(x0 - 2, y0 - 2, x1 + 2, y1 + 2, 2, RGBA32(0xFF, 0xFF, 0xFF, 0xFF));
    draw_border(x0, y0, x1, y1, 2, RGBA32(0x00, 0x00, 0x00, 0xFF));    // For white covers
}

void browser_grid_draw_tile(surface_t *cover, component_boxart_t *boxart, const char *name, int x0, int y0, int width, int height, bool selected) {
    int x1 = x0 + width;
    int y1 = y0 + height;
    if (cover) {
        cover_pack_wait(cover);
        canvas_image(cover, x0 + (width - cover->width) / 2, y0 + (height - cover->height) / 2, NULL);
    } else if (boxart && boxart->image) {
        surface_t *img = boxart->image;
        float sx = (float)width / (float)img->width;
        float sy = (float)height / (float)img->height;
        float s = (sx < sy) ? sx : sy;
        int draw_w = (int)(img->width * s);
        int draw_h = (int)(img->height * s);
        if (draw_w < 1) draw_w = 1;
        if (draw_h < 1) draw_h = 1;

        canvas_set_clip(x0, y0, x1, y1);
        canvas_image(img, x0 + (width - draw_w) / 2, y0 + (height - draw_h) / 2, &(rdpq_blitparms_t){
            .scale_x = s,
            .scale_y = s,
        });
        canvas_reset_clip();
    } else {
        canvas_set_clip(x0, y0, x1, y1);
        const char *text = (boxart && boxart->loading) ? "..." : name;
        char *escaped = ui_components_text_escape(text);
        text = escaped ? escaped : text;
        canvas_text(&(rdpq_textparms_t){
            .width = width, .height = height,
            .align = ALIGN_CENTER, .valign = VALIGN_CENTER,
            .wrap = WRAP_WORD,
        }, x0, y0, text, strlen(text));
        free(escaped);
        canvas_reset_clip();
    }

    if (selected) {
        draw_selection(x0, y0, x1, y1);
    }
}

/** A name in an outline. A folder has a tab. */
static void draw_name(const list_row_t *row, const char *kind, int x0, int y0) {
    const color_t line = RGBA32(0x70, 0x70, 0x70, 0xFF);
    int x1 = x0 + TILE_WIDTH, y1 = y0 + TILE_HEIGHT, top = y0;
    if (row->is_folder) {
        top = y0 + 10;
        canvas_fill(x0, y0, x0 + 50, top, line);
    }
    draw_border(x0, top, x1, y1, 1, line);
    char *escaped = ui_components_text_escape(row->text);
    const char *name = escaped ? escaped : row->text;
    int bottom = kind[0] ? y1 - 22 : y1 - 4;
    canvas_text(&(rdpq_textparms_t) {
        .style_id = row->style, .width = TILE_WIDTH - 12, .height = bottom - top - 4,
        .align = ALIGN_CENTER, .valign = VALIGN_CENTER, .wrap = WRAP_WORD,
    }, x0 + 6, top + 4, name, strlen(name));
    free(escaped);
    if (kind[0]) {
        canvas_line(STL_GRAY, ALIGN_CENTER, x0 + 4, y1 - 21, TILE_WIDTH - 8, kind, NULL);
    }
}

/** Name of the selected game, and its position. */
static void draw_caption(const browser_grid_list_t *list, const list_row_t *row) {
    char text[48];
    snprintf(text, sizeof(text), "%s%s%d/%d", row->detail, row->detail[0] ? "   " : "", list->selected + 1, list->count);
    int width = GRID_X1 - GRID_X - fonts_get_width(text) - 12;
    canvas_line(STL_GRAY, ALIGN_RIGHT, GRID_X, CAPTION_Y, GRID_X1 - GRID_X, text, NULL);
    canvas_line(row->style, ALIGN_LEFT, GRID_X, CAPTION_Y, width, row->text, row->note);
}

/** What a game without a cover is for: "NES" */
static void get_kind(const browser_grid_list_t *list, int index, char *kind, size_t size) {
    char path[512];
    kind[0] = '\0';
    if (!list->get_game(list->arg, index, path, sizeof(path))) {
        return;
    }
    const char *extension = strrchr(path, '.');
    if (game_type_is_disk(path)) {
        snprintf(kind, size, "64DD");
    } else if (extension && game_type_is_emulated(path)) {
        snprintf(kind, size, "%s", extension + 1);
        strupr(kind);
    }
}

void browser_grid_draw(const browser_grid_list_t *list) {
    if (list->count <= 0) {
        return;
    }
    int page = (list->selected / PAGE) * PAGE;
    surface_t *moving = NULL;
    selected_area.width = 0;

    for (int i = page; i < page + PAGE && i < list->count; i++) {
        int x0 = GRID_X + ((i - page) % COLUMNS) * (TILE_WIDTH + GAP);
        int y0 = GRID_Y + ((i - page) / COLUMNS) * (TILE_HEIGHT + GAP);
        bool is_selected = i == list->selected;
        list_row_t row = { .style = STL_DEFAULT, .detail_style = STL_GRAY, .game = -1 };
        slot_t *slot = find_slot(get_key(list, i));
        component_rect_t area = { x0, y0, TILE_WIDTH, TILE_HEIGHT };
        surface_t *image = get_image(slot, &area);
        if (!image || is_selected) {
            list->get_row(list->arg, i, &row);
        }
        if (is_selected) {
            draw_caption(list, &row);
        }
        if (image && is_selected) {
            bool is_moving = ui_components_cover_move_update(&area);
            selected_area = area;
            if (is_moving) {
                // Only the frame here. The cover is drawn over everything else at the end.
                moving = image;
                browser_grid_draw_tile(NULL, NULL, "", x0, y0, TILE_WIDTH, TILE_HEIGHT, true);
                continue;
            }
        }
        if (image) {
            browser_grid_draw_tile(slot->cover, slot->boxart, "", x0, y0, TILE_WIDTH, TILE_HEIGHT, is_selected);
            if (list->is_gone && list->is_gone(list->arg, i)) {
                canvas_blend(x0, y0, x0 + TILE_WIDTH, y0 + TILE_HEIGHT, RGBA32(0x00, 0x00, 0x00, 0xB0));
            }
            continue;
        }
        char kind[8];
        get_kind(list, i, kind, sizeof(kind));
        draw_name(&row, kind, x0, y0);
        if (is_selected) {
            draw_selection(x0, y0, x0 + TILE_WIDTH, y0 + TILE_HEIGHT);
        }
    }

    if (list->count > PAGE) {
        const int top = VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS;
        ui_components_scrollbar_draw(VISIBLE_AREA_X1 - SCROLLBAR_WIDTH, top, SCROLLBAR_WIDTH, LAYOUT_ACTIONS_SEPARATOR_Y - top,
            page / PAGE, (list->count + PAGE - 1) / PAGE, 1);
    }

    if (moving) {
        cover_pack_wait(moving);
        ui_components_image_draw_scaled(moving, selected_area);
    }
}
