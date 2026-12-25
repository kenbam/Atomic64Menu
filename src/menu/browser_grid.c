/**
 * @file browser_grid.c
 * @brief Playlist grid view subsystem for the file browser.
 * @ingroup menu
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "browser_grid.h"
#include "fonts.h"
#include "rom_info.h"
#include "ui_components.h"
#include "ui_components/constants.h"

/* ======================================================================== */
/* Thumbnail slot pool                                                       */
/* ======================================================================== */

typedef struct {
    int entry_index;
    component_boxart_t *boxart;
    uint32_t last_used_frame;
} grid_thumb_slot_t;

#define GRID_THUMB_SLOTS   24 /* this page and the next */
#define GRID_PREPARE_US    10000

static grid_thumb_slot_t grid_slots[GRID_THUMB_SLOTS];
static entry_t *grid_slots_list = NULL;
static uint32_t grid_frame_counter = 0;

/* ======================================================================== */
/* Per-entry ROM header meta cache (game_code + title for boxart lookup)     */
/* ======================================================================== */

typedef struct {
    bool attempted;
    bool loaded;
    char game_code[4];
    char rom_title[21];
} grid_meta_index_entry_t;

static grid_meta_index_entry_t *grid_meta_index = NULL;
static int grid_meta_index_count = 0;
static entry_t *grid_meta_index_list = NULL;

/* ======================================================================== */
/* View enabled / runtime override                                           */
/* ======================================================================== */

static bool grid_view_enabled = false;
static int grid_runtime_override = -1; /* -1=playlist/default, 0=list, 1=grid */

/* ======================================================================== */
/* Internal helpers                                                          */
/* ======================================================================== */

static void grid_slots_clear(void) {
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        if (grid_slots[i].boxart) {
            ui_components_boxart_free(grid_slots[i].boxart);
        }
        memset(&grid_slots[i], 0, sizeof(grid_slots[i]));
        grid_slots[i].entry_index = -1;
    }
    grid_slots_list = NULL;
    grid_frame_counter = 0;
}

static int grid_slot_find(int entry_index) {
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        if (grid_slots[i].entry_index == entry_index) {
            return i;
        }
    }
    return -1;
}

static int grid_slot_alloc(void) {
    int best = -1;
    uint32_t best_frame = UINT32_MAX;
    for (int i = 0; i < GRID_THUMB_SLOTS; i++) {
        if (grid_slots[i].entry_index < 0) {
            return i;
        }
        if (grid_slots[i].last_used_frame < best_frame) {
            best_frame = grid_slots[i].last_used_frame;
            best = i;
        }
    }
    if (best >= 0) {
        if (grid_slots[best].boxart) {
            ui_components_boxart_free(grid_slots[best].boxart);
        }
        memset(&grid_slots[best], 0, sizeof(grid_slots[best]));
        grid_slots[best].entry_index = -1;
    }
    return best;
}

static void grid_meta_index_clear(void) {
    free(grid_meta_index);
    grid_meta_index = NULL;
    grid_meta_index_count = 0;
    grid_meta_index_list = NULL;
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
    if (!menu->browser.playlist || menu->browser.entries <= 0 || !menu->browser.list) {
        return;
    }
    grid_meta_index = calloc((size_t)menu->browser.entries, sizeof(*grid_meta_index));
    if (!grid_meta_index) {
        return;
    }
    grid_meta_index_count = menu->browser.entries;
    grid_meta_index_list = menu->browser.list;
}

static bool grid_get_boxart_meta_by_index(menu_t *menu, int entry_index, char game_code_out[4], char rom_title_out[21]) {
    if (!menu || entry_index < 0 || entry_index >= menu->browser.entries || !menu->browser.list) {
        return false;
    }

    grid_meta_index_reset_for_current_list(menu);
    if (!grid_meta_index || entry_index >= grid_meta_index_count) {
        return false;
    }

    grid_meta_index_entry_t *idx = &grid_meta_index[entry_index];
    if (idx->attempted) {
        if (!idx->loaded) {
            return false;
        }
        memcpy(game_code_out, idx->game_code, 4);
        memcpy(rom_title_out, idx->rom_title, 21);
        return true;
    }

    idx->attempted = true;
    entry_t *entry = &menu->browser.list[entry_index];
    if (!entry->path || entry->type != ENTRY_TYPE_ROM) {
        idx->loaded = false;
        return false;
    }

    char quick_game_code[4];
    char quick_title[21];
    if (rom_info_read_quick(entry->path, quick_game_code, quick_title) != ROM_OK) {
        idx->loaded = false;
        return false;
    }

    idx->loaded = true;
    memcpy(idx->game_code, quick_game_code, 4);
    memcpy(idx->rom_title, quick_title, 21);

    memcpy(game_code_out, idx->game_code, 4);
    memcpy(rom_title_out, idx->rom_title, 21);
    return true;
}

/** Find and load the boxart of one entry. Reads the ROM header and image from SD. */
static void grid_slot_resolve(menu_t *menu, int entry_index) {
    entry_t *entry = &menu->browser.list[entry_index];
    if (entry->type != ENTRY_TYPE_ROM || !entry->path) {
        return;
    }

    int si = grid_slot_alloc();
    if (si < 0) {
        return;
    }
    grid_slots[si].entry_index = entry_index;
    grid_slots[si].last_used_frame = grid_frame_counter;

    char game_code[4];
    char safe_title[21];
    if (grid_get_boxart_meta_by_index(menu, entry_index, game_code, safe_title)) {
        grid_slots[si].boxart = ui_components_boxart_init(menu->storage_prefix, game_code, safe_title, IMAGE_BOXART_FRONT);
    }
}

/* ======================================================================== */
/* Public API                                                                */
/* ======================================================================== */

const char *browser_grid_display_name(const char *name, char *buffer, size_t buffer_size) {
    if (!name || !buffer || buffer_size == 0) {
        return "";
    }

    const char *dot = strrchr(name, '.');
    size_t name_len = dot ? (size_t)(dot - name) : strlen(name);
    size_t used = 0;
    for (size_t i = 0; i < name_len; i++) {
        char c = (name[i] == '_') ? ' ' : name[i];
        if (c == ' ' && used > 0 && buffer[used - 1] == ' ') {
            continue;
        }
        // The text renderer asserts on a lone ^ or $, doubling them prints one.
        size_t need = (c == '^' || c == '$') ? 2 : 1;
        if (used + need >= buffer_size) {
            break;
        }
        memset(&buffer[used], c, need);
        used += need;
    }
    buffer[used] = '\0';
    return buffer;
}

bool browser_grid_is_enabled(menu_t *menu) {
    if (!menu) {
        return false;
    }
    if (!menu->browser.playlist) {
        return false;
    }
    if (menu->browser.picker != BROWSER_PICKER_NONE) {
        return false;
    }
    if (grid_runtime_override == 0 || grid_runtime_override == 1) {
        return (grid_runtime_override == 1);
    }
    return grid_view_enabled;
}

void browser_grid_set_override(int override) {
    grid_runtime_override = override;
}

void browser_grid_set_enabled(bool enabled) {
    grid_view_enabled = enabled;
}

bool browser_grid_get_enabled(void) {
    return grid_view_enabled;
}

void browser_grid_clear(void) {
    grid_slots_clear();
    grid_meta_index_clear();
}

void browser_grid_draw(menu_t *menu) {
    if (!menu) {
        return;
    }

    const int screen_w = display_get_width();
    const int screen_h = display_get_height();
    const int cols = 4;
    const int rows = 3;
    const int page_size = cols * rows;
    const int gap_x = 4;
    const int gap_y = 4;
    const int x0_area = VISIBLE_AREA_X0 + BORDER_THICKNESS + 2;
    const int x1_area = VISIBLE_AREA_X1 - BORDER_THICKNESS - 2;
    const int area_w = x1_area - x0_area;
    const int tile_w = (area_w - (cols - 1) * gap_x) / cols;
    const int header_h = 14;
    const int header_y = VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 2;
    const int grid_y = header_y + header_h + 2;
    const int grid_area_h = LAYOUT_ACTIONS_SEPARATOR_Y - grid_y;
    const int tile_h = (grid_area_h - (rows - 1) * gap_y) / rows;
    const int grid_x = x0_area + (area_w - cols * tile_w - (cols - 1) * gap_x) / 2;

    int selected = menu->browser.selected;
    int entries = menu->browser.entries;
    if (entries <= 0) {
        ui_components_file_list_draw(menu->browser.list, menu->browser.entries, menu->browser.selected);
        return;
    }
    if (selected < 0) selected = 0;
    if (selected >= entries) selected = entries - 1;

    int page_start = (selected / page_size) * page_size;
    int visible = entries - page_start;
    if (visible > page_size) visible = page_size;

    if (grid_slots_list != menu->browser.list) {
        grid_slots_clear();
        grid_slots_list = menu->browser.list;
    }

    for (int i = 0; i < visible; i++) {
        int entry_index = page_start + i;
        int col = i % cols;
        int row = i / cols;
        int x0 = grid_x + col * (tile_w + gap_x);
        int y0 = grid_y + row * (tile_h + gap_y);
        int x1 = x0 + tile_w;
        bool is_selected = (entry_index == selected);

        int si = grid_slot_find(entry_index);
        grid_thumb_slot_t *slot = (si >= 0) ? &grid_slots[si] : NULL;
        if (slot && slot->boxart && slot->boxart->image) {
            surface_t *img = slot->boxart->image;
            float sx = (float)tile_w / (float)img->width;
            float sy = (float)tile_h / (float)img->height;
            float s = (sx < sy) ? sx : sy;
            int draw_w = (int)(img->width * s);
            int draw_h = (int)(img->height * s);
            if (draw_w < 1) draw_w = 1;
            if (draw_h < 1) draw_h = 1;
            int draw_x = x0 + (tile_w - draw_w) / 2;
            int draw_y = y0 + (tile_h - draw_h) / 2;

            rdpq_mode_push();
                rdpq_set_mode_standard();
                rdpq_mode_combiner(RDPQ_COMBINER_TEX);
                rdpq_mode_filter(FILTER_BILINEAR);
                rdpq_set_scissor(x0, y0, x1, y0 + tile_h);
                rdpq_tex_blit(img, draw_x, draw_y, &(rdpq_blitparms_t){
                    .scale_x = s,
                    .scale_y = s,
                });
                rdpq_set_scissor(0, 0, screen_w, screen_h);
            rdpq_mode_pop();
        } else {
            char name_buf[64];
            const char *label;
            if (slot && slot->boxart && slot->boxart->loading) {
                label = "...";
            } else {
                entry_t *entry = &menu->browser.list[entry_index];
                label = browser_grid_display_name(entry->name, name_buf, sizeof(name_buf));
            }
            rdpq_set_scissor(x0, y0, x1, y0 + tile_h);
            rdpq_text_printf(&(rdpq_textparms_t){
                .width = tile_w, .height = tile_h,
                .align = ALIGN_CENTER, .valign = VALIGN_CENTER,
                .wrap = WRAP_WORD,
            }, FNT_DEFAULT, x0, y0, "%s", label);
            rdpq_set_scissor(0, 0, screen_w, screen_h);
        }

        if (is_selected) {
            int sy1 = y0 + tile_h;
            rdpq_mode_push();
                rdpq_set_mode_fill(ui_components_get_highlight_color());
                rdpq_fill_rectangle(x0 - 2, y0 - 2, x1 + 2, y0);
                rdpq_fill_rectangle(x0 - 2, sy1, x1 + 2, sy1 + 2);
                rdpq_fill_rectangle(x0 - 2, y0, x0, sy1);
                rdpq_fill_rectangle(x1, y0, x1 + 2, sy1);
            rdpq_mode_pop();
        }
    }

    entry_t *sel = (selected >= 0 && selected < entries) ? &menu->browser.list[selected] : NULL;
    char caption_buf[128];
    rdpq_set_scissor(x0_area, header_y, x1_area, header_y + header_h);
    ui_components_main_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "@%d,%d\n%s",
        x0_area,
        header_y,
        sel ? browser_grid_display_name(sel->name, caption_buf, sizeof(caption_buf)) : ""
    );
    ui_components_main_text_draw(
        STL_GRAY,
        ALIGN_RIGHT, VALIGN_TOP,
        "@%d,%d\n%d/%d  Pg %d/%d",
        x1_area,
        header_y,
        selected + 1, entries,
        (selected / page_size) + 1,
        (entries + page_size - 1) / page_size
    );
    rdpq_set_scissor(0, 0, screen_w, screen_h);
}

void browser_grid_prepare(menu_t *menu, bool defer_work) {
    if (!menu || !browser_grid_is_enabled(menu)) {
        return;
    }

    const int cols = 4;
    const int rows = 3;
    const int page_size = cols * rows;
    int entries = menu->browser.entries;
    int selected = menu->browser.selected;
    if (entries <= 0) {
        return;
    }
    if (selected < 0) selected = 0;
    if (selected >= entries) selected = entries - 1;

    int page_start = (selected / page_size) * page_size;
    int visible = entries - page_start;
    if (visible > page_size) visible = page_size;
    if (visible <= 0) return;

    grid_frame_counter++;

    if (grid_slots_list != menu->browser.list) {
        grid_slots_clear();
        grid_slots_list = menu->browser.list;
    }

    for (int i = 0; i < visible; i++) {
        int si = grid_slot_find(page_start + i);
        if (si >= 0) {
            grid_slots[si].last_used_frame = grid_frame_counter;
        }
    }

    if (defer_work) {
        return;
    }

    // Selected tile first, then the rest of this page, then the next page.
    uint64_t start_us = get_ticks_us();
    if (grid_slot_find(selected) < 0) {
        grid_slot_resolve(menu, selected);
    }
    for (int ei = page_start; ei < page_start + (2 * page_size) && ei < entries; ei++) {
        if ((get_ticks_us() - start_us) > GRID_PREPARE_US) {
            return;
        }
        if (grid_slot_find(ei) < 0) {
            grid_slot_resolve(menu, ei);
        }
    }
}
