/**
 * @file browser_grid.c
 * @brief Grid view of the file browser.
 * @ingroup menu
 */

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "browser_entry.h"
#include "browser_grid.h"
#include "cover_pack.h"
#include "fonts.h"
#include "rom_info.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "views/views.h"
#include "utils/memory.h"

/* ======================================================================== */
/* Thumbnail slot pool                                                       */
/* ======================================================================== */

typedef struct {
    const entry_t *list;        /**< NULL when free */
    int entry_index;
    surface_t *cover;           /**< From the cover pack. Without one, `boxart` finds the image. */
    component_boxart_t *boxart;
    uint32_t last_used_frame;
} grid_thumb_slot_t;

#define GRID_THUMB_SLOTS   36 /* this page, the next and the last */
#define GRID_SLOTS_4MB     24
#define COVER_BYTES        (COVER_PACK_WIDTH * COVER_PACK_HEIGHT * 2 + 1024)
#define OTHER_BYTES        (160 * 1024) /* what the rest of the menu needs while the grid is open */
#define PAGE_BYTES         (400 * 1024) /* what another screen needs */
#define SCROLLBAR_WIDTH    5  /* What the covers leave */

static grid_thumb_slot_t grid_slots[GRID_THUMB_SLOTS];
static uint32_t grid_frame_counter = 0;
static component_rect_t selected_area;      // Of the cover, where it was drawn last

static int grid_slot_count(void) {
    return is_memory_expanded() ? GRID_THUMB_SLOTS : GRID_SLOTS_4MB;
}

/* ======================================================================== */
/* Per-entry ROM header meta cache (game_code + title for boxart lookup)     */
/* ======================================================================== */

typedef struct {
    bool attempted;
    bool loaded;
    rom_quick_info_t info;
} grid_meta_index_entry_t;

static grid_meta_index_entry_t *grid_meta_index = NULL;
static int grid_meta_index_count = 0;
static entry_t *grid_meta_index_list = NULL;

/* ======================================================================== */
/* View enabled / runtime override                                           */
/* ======================================================================== */

static int playlist_mode = -1;  // What the open playlist asks for: 0 = list, 1 = grid, -1 = the user's choice

/* ======================================================================== */
/* Internal helpers                                                          */
/* ======================================================================== */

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

static void grid_slot_free(grid_thumb_slot_t *slot) {
    browser_grid_cover_free(slot->cover);
    if (slot->boxart) {
        ui_components_boxart_free(slot->boxart);
    }
    *slot = (grid_thumb_slot_t) { 0 };
}

/** The covers of a list stay when another one is shown, for the way back. */
static int grid_slot_find(const entry_t *list, int entry_index) {
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        if (grid_slots[i].list == list && grid_slots[i].entry_index == entry_index) {
            return i;
        }
    }
    return -1;
}

static int grid_slot_alloc(void) {
    int best = -1;
    uint32_t best_frame = UINT32_MAX;
    for (int i = 0; i < grid_slot_count(); i++) {
        if (!grid_slots[i].list) {
            return i;
        }
        if (grid_slots[i].last_used_frame < best_frame) {
            best_frame = grid_slots[i].last_used_frame;
            best = i;
        }
    }
    if (best >= 0) {
        grid_slot_free(&grid_slots[best]);
    }
    return best;
}

/** Make room for a cover. What was freed can be used in the next frame, so the answer is false until then. */
static bool has_room(menu_t *menu, bool visible) {
    if (memory_is_free(COVER_BYTES + OTHER_BYTES)) {
        return true;
    }
    if (!visible) {
        return false;
    }
    grid_thumb_slot_t *oldest = NULL;
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        grid_thumb_slot_t *slot = &grid_slots[i];
        if (slot->list && slot->last_used_frame != grid_frame_counter && (!oldest || slot->last_used_frame < oldest->last_used_frame)) {
            oldest = slot;
        }
    }
    if (oldest) {
        grid_slot_free(oldest);
        return false;
    }
    if (ui_components_boxart_forget_oldest()) {
        return false;
    }
    // The page of the selected game, which isn't open
    view_load_rom_forget(menu);
    return true;
}

void browser_grid_leave(menu_t *menu) {
    if (memory_is_free(PAGE_BYTES)) {
        return;
    }
    // The cover of the selected game can still be moving to its page.
    int selected = grid_slot_find(menu->browser.list, menu->browser.selected);
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        if (i != selected) {
            grid_slot_free(&grid_slots[i]);
        }
    }
    while (ui_components_boxart_forget_oldest());
}

static void grid_meta_index_clear(void) {
    free(grid_meta_index);
    grid_meta_index = NULL;
    grid_meta_index_count = 0;
    grid_meta_index_list = NULL;
}

static path_t *grid_entry_path(menu_t *menu, const entry_t *entry) {
    return entry->path ? path_create(entry->path) : path_clone_push(menu->browser.directory, entry->name);
}

static void grid_meta_index_reset_for_current_list(menu_t *menu) {
    if (!menu) {
        grid_meta_index_clear();
        return;
    }
    if (grid_meta_index_list == menu->browser.list &&
        grid_meta_index_count == menu->browser.entries) {
        return;
    }
    grid_meta_index_clear();
    if (menu->browser.entries <= 0 || !menu->browser.list) {
        return;
    }
    grid_meta_index = calloc((size_t)menu->browser.entries, sizeof(*grid_meta_index));
    if (!grid_meta_index) {
        return;
    }
    grid_meta_index_count = menu->browser.entries;
    grid_meta_index_list = menu->browser.list;
}

/** Returns NULL if the header can't be read. */
static const rom_quick_info_t *grid_get_rom_info(menu_t *menu, int entry_index) {
    grid_meta_index_reset_for_current_list(menu);
    if (!grid_meta_index || entry_index >= grid_meta_index_count) {
        return NULL;
    }
    grid_meta_index_entry_t *idx = &grid_meta_index[entry_index];
    if (!idx->attempted) {
        idx->attempted = true;
        path_t *path = grid_entry_path(menu, &menu->browser.list[entry_index]);
        idx->loaded = rom_info_read_quick(path_get(path), &idx->info) == ROM_OK;
        path_free(path);
    }
    return idx->loaded ? &idx->info : NULL;
}

static surface_t *grid_load_cover(menu_t *menu, const entry_t *entry) {
    cover_pack_open(menu->storage_prefix);
    path_t *path = grid_entry_path(menu, entry);
    surface_t *cover = cover_pack_load(path_get(path));
    path_free(path);
    return cover;
}

/** Load the cover of one entry. If the pack doesn't have it, this reads the ROM header and looks for an image. */
static void grid_slot_resolve(menu_t *menu, int entry_index) {
    entry_t *entry = &menu->browser.list[entry_index];
    if (entry->type != ENTRY_TYPE_ROM && entry->type != ENTRY_TYPE_DISK) {
        return;
    }

    surface_t *cover = grid_load_cover(menu, entry);
    if (!cover && (cover_pack_is_waiting() || !memory_is_free(COVER_BYTES))) {
        // Try again in the next frame.
        return;
    }
    int si = grid_slot_alloc();
    grid_slots[si].list = menu->browser.list;
    grid_slots[si].entry_index = entry_index;
    grid_slots[si].last_used_frame = grid_frame_counter;

    grid_slots[si].cover = cover;
    if (cover || entry->type != ENTRY_TYPE_ROM) {
        return;
    }

    const rom_quick_info_t *info = grid_get_rom_info(menu, entry_index);
    if (info) {
        grid_slots[si].boxart = ui_components_boxart_init(menu->storage_prefix, info->check_code, info->game_code, info->title, IMAGE_BOXART_FRONT);
    }
}

/* ======================================================================== */
/* Public API                                                                */
/* ======================================================================== */

bool browser_grid_is_available(menu_t *menu) {
    if (menu->browser.picker != BROWSER_PICKER_NONE || menu->browser.archive) {
        return false;
    }
    for (int i = 0; i < menu->browser.entries; i++) {
        if (menu->browser.list[i].type == ENTRY_TYPE_ROM || menu->browser.list[i].type == ENTRY_TYPE_DISK) {
            return true;
        }
    }
    return false;
}

bool browser_grid_is_enabled(menu_t *menu) {
    bool wanted = playlist_mode >= 0 ? playlist_mode == 1 : menu->settings.grid_view;
    return wanted && browser_grid_is_available(menu);
}

void browser_grid_toggle(menu_t *menu) {
    if (playlist_mode >= 0) {
        playlist_mode = !playlist_mode;
    } else {
        menu->settings.grid_view = !menu->settings.grid_view;
        settings_save(&menu->settings);
    }
    browser_grid_clear();
}

void browser_grid_set_playlist_mode(int mode) {
    playlist_mode = mode;
}

void browser_grid_clear(void) {
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        grid_slot_free(&grid_slots[i]);
    }
    grid_meta_index_clear();
}

void browser_grid_forget(const entry_t *list) {
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        if (list && grid_slots[i].list == list) {
            grid_slot_free(&grid_slots[i]);
        }
    }
    if (grid_meta_index_list == list) {
        grid_meta_index_clear();
    }
}

/** Get the cover of an entry and where it goes in its tile. Returns NULL if there is none, or not yet. */
static surface_t *get_image(const grid_thumb_slot_t *slot, component_rect_t *area) {
    surface_t *image = !slot ? NULL : slot->cover ? slot->cover : slot->boxart ? slot->boxart->image : NULL;
    if (!image) {
        return NULL;
    }
    float scale = 1.0f;
    if (!slot->cover) {
        scale = fminf(area->width / image->width, area->height / image->height);
    }
    int width = image->width * scale;
    int height = image->height * scale;
    area->x += ((int)area->width - width) / 2;
    area->y += ((int)area->height - height) / 2;
    area->width = width;
    area->height = height;
    return image;
}

void browser_grid_leave_to_game(menu_t *menu) {
    int si = grid_slot_find(menu->browser.list, menu->browser.selected);
    component_rect_t area = { 0 };
    surface_t *image = get_image(si >= 0 ? &grid_slots[si] : NULL, &area);
    if (image && selected_area.width > 0) {
        ui_components_cover_move_start(image, selected_area);
    }
}

static void draw_frame(int x0, int y0, int x1, int y1, color_t color) {
    canvas_fill(x0, y0, x1, y0 + 2, color);
    canvas_fill(x0, y1 - 2, x1, y1, color);
    canvas_fill(x0, y0 + 2, x0 + 2, y1 - 2, color);
    canvas_fill(x1 - 2, y0 + 2, x1, y1 - 2, color);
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
        draw_frame(x0 - 2, y0 - 2, x1 + 2, y1 + 2, RGBA32(0xFF, 0xFF, 0xFF, 0xFF));
        draw_frame(x0, y0, x1, y1, RGBA32(0x00, 0x00, 0x00, 0xFF));    // For white covers
    }
}

/** Text for a tile without a cover. Doubles ^ and $, a single one is a style to the text renderer. */
static const char *get_name(menu_t *menu, const grid_thumb_slot_t *slot, int entry_index, char *out, size_t size) {
    out[0] = '\0';
    if (slot && slot->cover) {
        return out;
    }
    char title[GAME_NAME_LENGTH];
    browser_entry_get_title(menu, &menu->browser.list[entry_index], title, sizeof(title));
    size_t used = 0;
    for (const char *c = title; *c && used + 2 < size; c++) {
        if (*c == '^' || *c == '$') {
            out[used++] = *c;
        }
        out[used++] = *c;
    }
    out[used] = '\0';
    return out;
}

/** Name of the selected game, and its position. */
static void draw_caption(menu_t *menu, int selected, int x0, int x1, int y) {
    list_row_t row = { 0 };
    browser_entry_get_row(menu, selected, &row);
    char text[24];
    int length = snprintf(text, sizeof(text), "%d/%d", selected + 1, (int)menu->browser.entries);
    int width = x1 - x0 - (length * FONT_CHAR_WIDTH) - 12;
    canvas_line(STL_GRAY, ALIGN_RIGHT, x0, y, x1 - x0, text, NULL);
    canvas_line(STL_DEFAULT, ALIGN_LEFT, x0, y, width, row.text, row.note);
}

void browser_grid_draw(menu_t *menu) {
    if (!menu) {
        return;
    }

    const int cols = 4;
    const int rows = 3;
    const int page_size = cols * rows;
    const int gap_x = 4;
    const int gap_y = 4;
    const int x0_area = VISIBLE_AREA_X0 + 3;
    const int x1_area = VISIBLE_AREA_X1 - SCROLLBAR_WIDTH - 4;
    const int area_w = x1_area - x0_area;
    const int tile_w = (area_w - (cols - 1) * gap_x) / cols;
    const int header_h = 20;
    const int header_y = VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 2;
    const int grid_y = header_y + header_h + 2;
    const int grid_area_h = LAYOUT_ACTIONS_SEPARATOR_Y - 2 - grid_y;   // Room for the frame of the selected tile
    const int tile_h = (grid_area_h - (rows - 1) * gap_y) / rows;
    const int grid_x = x0_area + (area_w - cols * tile_w - (cols - 1) * gap_x) / 2;

    int selected = menu->browser.selected;
    int entries = menu->browser.entries;
    if (entries <= 0) {
        return;
    }
    if (selected < 0) selected = 0;
    if (selected >= entries) selected = entries - 1;

    int page_start = (selected / page_size) * page_size;
    int visible = entries - page_start;
    if (visible > page_size) visible = page_size;

    surface_t *moving = NULL;
    selected_area.width = 0;

    for (int i = 0; i < visible; i++) {
        int entry_index = page_start + i;
        int col = i % cols;
        int row = i / cols;
        int x0 = grid_x + col * (tile_w + gap_x);
        int y0 = grid_y + row * (tile_h + gap_y);
        bool is_selected = (entry_index == selected);

        int si = grid_slot_find(menu->browser.list, entry_index);
        grid_thumb_slot_t *slot = (si >= 0) ? &grid_slots[si] : NULL;
        component_rect_t area = { x0, y0, tile_w, tile_h };
        surface_t *image = get_image(slot, &area);
        bool is_moving = false;
        if (image && is_selected) {
            is_moving = ui_components_cover_move_update(&area);
            selected_area = area;
        }
        if (is_moving) {
            // Only the frame here. The cover is drawn over everything else at the end.
            moving = image;
            browser_grid_draw_tile(NULL, NULL, "", x0, y0, tile_w, tile_h, true);
            continue;
        }
        char name_buf[2 * GAME_NAME_LENGTH];
        browser_grid_draw_tile(
            slot ? slot->cover : NULL, slot ? slot->boxart : NULL,
            get_name(menu, slot, entry_index, name_buf, sizeof(name_buf)),
            x0, y0, tile_w, tile_h, is_selected
        );
    }

    draw_caption(menu, selected, x0_area, x1_area, header_y);
    if (entries > page_size) {
        const int top = VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS;
        ui_components_scrollbar_draw(VISIBLE_AREA_X1 - SCROLLBAR_WIDTH, top, SCROLLBAR_WIDTH, LAYOUT_ACTIONS_SEPARATOR_Y - top,
            page_start / page_size, (entries + page_size - 1) / page_size, 1);
    }

    if (moving) {
        cover_pack_wait(moving);
        ui_components_image_draw_scaled(moving, selected_area);
    }
}

/** Load the first missing cover from `first` to `last`. One per frame keeps the menu smooth. Returns false if there was one. */
static bool load_cover(menu_t *menu, int first, int last, bool visible) {
    int step = (first <= last) ? 1 : -1;
    for (int i = first; i != last + step; i += step) {
        if (i < 0 || i >= menu->browser.entries || grid_slot_find(menu->browser.list, i) >= 0) {
            continue;
        }
        if (!has_room(menu, visible)) {
            return true;
        }
        grid_slot_resolve(menu, i);
        if (grid_slot_find(menu->browser.list, i) >= 0) {
            return false;
        }
    }
    return true;
}

bool browser_grid_prepare(menu_t *menu, bool defer_work) {
    static int last_selected = 0;
    static bool backwards = false;

    if (!browser_grid_is_enabled(menu)) {
        return false;
    }

    const int page_size = 12;
    int selected = menu->browser.selected;
    if (selected != last_selected) {
        backwards = selected < last_selected;
        last_selected = selected;
    }
    int page = (selected / page_size) * page_size;
    int page_end = page + page_size - 1;

    grid_frame_counter++;
    for (int i = page; i <= page_end; i++) {
        int si = grid_slot_find(menu->browser.list, i);
        if (si >= 0) {
            grid_slots[si].last_used_frame = grid_frame_counter;
        }
    }
    if (defer_work) {
        return true;
    }

    int next = backwards ? page - 1 : page_end + 1;
    int next_end = backwards ? page - page_size : page_end + page_size;
    return !load_cover(menu, selected, selected, true) || !load_cover(menu, page, page_end, true) || !load_cover(menu, next, next_end, false);
}
