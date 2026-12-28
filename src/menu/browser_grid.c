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

#include <libdragon.h>

#include "browser_grid.h"
#include "cover_pack.h"
#include "fonts.h"
#include "game_check.h"
#include "game_type.h"
#include "library_index.h"
#include "look.h"
#include "path.h"
#include "remote.h"
#include "rom_info.h"
#include "sound.h"
#include "ui_clock.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "views/views.h"
#include "utils/fs.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define COLUMNS         (4)
#define ROWS            (3)
#define PAGE            (COLUMNS * ROWS)
#define GAP             (4)
#define TILE_WIDTH      (COVER_PACK_WIDTH)
#define TILE_HEIGHT     (COVER_PACK_HEIGHT)
#define GROW            (10)            // How much wider the selected tile is
#define LABEL_HEIGHT    (22)
#define FOLDER_HEIGHT   (TILE_HEIGHT - LABEL_HEIGHT)
#define FOLDER_COVERS   (4)
#define SCROLLBAR_WIDTH (5)
#define NAME_LINE       RGBA32(0x70, 0x70, 0x70, 0xFF)
#define EMPTY_LINE      RGBA32(0x80, 0x80, 0x80, 0x70)  // Weak on dark and on light grounds
#define CAPTION_Y       (VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 2)
#define GRID_X          (VISIBLE_AREA_X0 + 3)
#define GRID_Y          (CAPTION_Y + 22)
#define GRID_X1         (VISIBLE_AREA_X1 - SCROLLBAR_WIDTH - 4)

#define SLOTS           (3 * PAGE)      // This page, the next and the last
#define SLOTS_4MB       (2 * PAGE)
#define COVER_BYTES     (COVER_PACK_WIDTH * COVER_PACK_HEIGHT * 2 + 1024)
#define OTHER_BYTES     (160 * 1024)    // What the rest of the menu needs while the grid is open
#define OTHER_BYTES_4MB (120 * 1024)
#define PAGE_BYTES      (400 * 1024)    // What another screen needs
#define PAGE_PIECE      (64 * 1024)
#define ROM_HEADER_SIZE_MIN (64)
#define SEARCH_US       (3000)          // Per frame, for the image of a game
#define RETRY_TICKS     (30)            // After a read error
#define ROW_TICKS       (3)             // From row to row while a direction is held, so that covers have time to appear
#define PAGE_TICKS      (10)            // The same from page to page
#define MISSING_MAX     (64)
#define NAME_FRAMES     (20)            // Most covers of a new page are there by then, and names take long to draw

/** The cover of a game, or some covers of a folder. It stays when another list is shown, for the way back. */
typedef struct {
    uint64_t key;                       /**< path_make_key() of the game, 0 when free */
    surface_t *cover;                   /**< From the cover pack. Without one, `boxart` finds the image. */
    component_boxart_t *boxart;
    uint32_t last_used_frame;
    bool is_folder;
    uint8_t games_left;                 /**< In `games`, still to load */
    uint8_t loaded;
    uint16_t games[2 * FOLDER_COVERS];  /**< In the library, the last one first. Not all have a cover. */
    surface_t *next;                    /**< Read in the last frame */
    surface_t *unfinished;              /**< Becomes `cover` when all are in it, because the menu doesn't draw the same surface twice */
    bool failed;                        /**< The card could not be read */
    bool pack_failed;                   /**< The same for its cover in the pack, which is not tried again */
    uint32_t tried_at;
    bool is_searching;                  /**< See image_search */
    uint8_t places;                     /**< Where to look for the image of an emulated game, see BOXART_PLACES */
    int check;                          /**< Its number in game_check.h, or -1 */
} slot_t;

static slot_t slots[SLOTS];

/** For the image of a game that the pack doesn't have. One game at a time. */
static struct {
    uint64_t key;                       // 0 if there is none
    boxart_search_t state;
} image_search;

/** A cover found no memory. The next try is after something was freed, or when another game is selected. */
static struct {
    size_t memory;                      // What was free then, 0 if nothing failed
    uint64_t selected;                  // Its key
} no_memory;
static uint32_t frame = 0;
static bool waits_for_folder;           // An emulated game in this frame, see game_check.h
static component_rect_t selected_area;  // Of the cover, where it was drawn last

/** The keys of the games around the open page, because making one takes a while. */
static struct {
    const void *id;
    int first;
    uint32_t since;                     // The frame
    bool is_known[SLOTS];
    uint64_t key[SLOTS];                // 0 for what can't have a cover
    bool has_name[SLOTS];               // The tile was drawn with its name
    bool is_new;                        // Not drawn yet
} keys;

/** The keys of games without a cover. Nobody looks for it a second time. */
static uint64_t missing[MISSING_MAX];
static int next_missing = 0;

static bool is_missing(uint64_t key) {
    for (int i = 0; key != 0 && i < MISSING_MAX; i++) {
        if (missing[i] == key) {
            return true;
        }
    }
    return false;
}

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
    browser_grid_cover_free(slot->next);
    browser_grid_cover_free(slot->unfinished);
    if (slot->boxart) {
        ui_components_boxart_free(slot->boxart);
    }
    *slot = (slot_t) { 0 };
}

void browser_grid_refresh(void) {
    keys.id = NULL;
}

void browser_grid_forget_missing(void) {
    memset(missing, 0, sizeof(missing));
    ui_components_boxart_search_cancel(&image_search.state);
    image_search.key = 0;
    for (int i = 0; i < SLOTS; i++) {
        const component_boxart_t *boxart = slots[i].boxart;
        if (!slots[i].cover && !(boxart && (boxart->image || boxart->loading))) {
            slot_free(&slots[i]);
        }
    }
}

static uint64_t get_key(const browser_grid_list_t *list, int index) {
    int page = (list->selected / PAGE) * PAGE;
    if (keys.id != list->id || keys.first != page - PAGE) {
        keys.id = list->id;
        keys.first = page - PAGE;
        keys.since = frame;
        memset(keys.is_known, 0, sizeof(keys.is_known));
        memset(keys.has_name, 0, sizeof(keys.has_name));
        keys.is_new = true;
    }
    int i = index - keys.first;
    if (index < 0 || index >= list->count || i < 0 || i >= SLOTS) {
        return 0;
    }
    if (!keys.is_known[i]) {
        char path[512];
        keys.key[i] = list->get_path(list->arg, index, path, sizeof(path)) != GRID_FILE ? path_make_key(path) : 0;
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

bool browser_grid_free_oldest(void) {
    slot_t *oldest = find_oldest(true);
    if (oldest) {
        slot_free(oldest);
    }
    return oldest != NULL;
}

/** Make room for a cover. What was freed can be used in the next frame, so the answer is false until then. */
static bool has_room(menu_t *menu, bool visible) {
    if (!visible && look_labels_need_memory()) {
        return false;
    }
    if (memory_is_free(COVER_BYTES + (is_memory_expanded() ? OTHER_BYTES : OTHER_BYTES_4MB))) {
        return true;
    }
    if (!visible) {
        return false;
    }
    if (browser_grid_free_oldest()) {
        return false;
    }
    if (ui_components_boxart_forget_oldest()) {
        return false;
    }
    // The page of the selected game, which isn't open
    view_load_rom_forget(menu);
    return true;
}

void browser_grid_leave(const browser_grid_list_t *list, bool to_game) {
    // How the free memory is split up is chance, so the page of a game doesn't ask for one piece.
    if (to_game && is_memory_expanded() ? memory_is_free_in_pieces(PAGE_BYTES, PAGE_PIECE) : memory_is_free(PAGE_BYTES)) {
        return;
    }
    // The cover of the selected game can still be moving to its page.
    slot_t *selected = list ? find_slot(get_key(list, list->selected)) : NULL;
    for (int i = 0; i < SLOTS; i++) {
        if (&slots[i] != selected) {
            slot_free(&slots[i]);
        }
    }
    while (ui_components_boxart_forget_oldest());
    rspq_wait();    // What the last frame shows is only free after that
}

void browser_grid_clear(void) {
    ui_components_boxart_search_cancel(&image_search.state);
    image_search.key = 0;
    no_memory.memory = 0;
    for (int i = 0; i < SLOTS; i++) {
        slot_free(&slots[i]);
    }
}

void browser_grid_free_kept(void) {
    ui_components_cover_move_stop();    // Shows one of them
    browser_grid_clear();
    rspq_wait();
}

static void note_failure(slot_t *slot) {
    slot->failed = true;
    slot->tried_at = ui_clock_ticks();
}

/** Read the header of a ROM. Returns false if that is useless or, after an error of the card, has to be tried again. */
static bool read_header(slot_t *slot, const char *path, rom_quick_info_t *info) {
    if (rom_info_read_quick(path, info) == ROM_OK) {
        return true;
    }
    int64_t size;
    file_state_t state = file_get_state(path, &size);
    if (state == FILE_ERROR || (state == FILE_FOUND && size >= ROM_HEADER_SIZE_MIN)) {
        note_failure(slot);
    }
    return false;
}

/** The library knows what is in the header of the ROM. Returns false if the game can't have an image. */
static bool start_image_search(slot_t *slot, const char *path, bool is_gone) {
    rom_quick_info_t info = { 0 };
    int game = library_index_find(path, 0);
    if (game >= 0) {
        info.check_code = library_index_get(game)->check_code;
        memcpy(info.game_code, library_index_get(game)->game_code, sizeof(info.game_code));
    }
    // Homebrew has its images by title, which the library doesn't have.
    bool is_homebrew = info.game_code[1] == 'E' && info.game_code[2] == 'D';
    if ((!info.game_code[0] || is_homebrew) && (is_gone || !read_header(slot, path, &info))) {
        return false;
    }
    ui_components_boxart_search_cancel(&image_search.state);
    ui_components_boxart_search_start(&image_search.state, info.check_code, info.game_code, info.title, IMAGE_BOXART_FRONT);
    image_search.key = slot->key;
    return true;
}

/** Look for the image of a game that the pack doesn't have. In a large folder, a single step can take most of a frame. */
static void continue_image_search(menu_t *menu, const browser_grid_list_t *list, int index, slot_t *slot) {
    uint64_t start = get_ticks_us();
    if (image_search.key != slot->key) {
        char path[512];
        list->get_path(list->arg, index, path, sizeof(path));
        slot->is_searching = start_image_search(slot, path, list->is_gone && list->is_gone(list->arg, index));
    }
    while (slot->is_searching && get_ticks_us() - start < SEARCH_US) {
        slot->is_searching = ui_components_boxart_search_continue(&image_search.state, menu->storage_prefix, &slot->boxart);
        if (!slot->is_searching) {
            image_search.key = 0;
            if (slot->boxart) {
                slot->failed = false;
            } else if (ui_components_boxart_try_later()) {
                note_failure(slot);
            }
        }
    }
}

/** Look in one place per frame for the image of an emulated game. */
static void continue_emulated(menu_t *menu, const browser_grid_list_t *list, int index, slot_t *slot) {
    char path[512];
    list->get_path(list->arg, index, path, sizeof(path));
    int place = slot->places & -slot->places;
    slot->places &= ~place;
    slot->boxart = ui_components_boxart_init_file(menu->storage_prefix, path, place);
    if (slot->boxart) {
        slot->places = 0;
        slot->failed = false;
    } else if (ui_components_boxart_try_later()) {
        note_failure(slot);
    }
}

/** Whether the folder of an emulated game has to be read first. */
static bool must_wait(slot_t *slot) {
    if (!(slot->places & BOXART_NEXT_TO_GAME)) {
        return false;
    }
    game_picture_t picture = game_check_get_picture(slot->check);
    if (picture == PICTURE_NONE) {
        slot->places &= ~BOXART_NEXT_TO_GAME;
    }
    return picture == PICTURE_LATER;
}

/** Draw a cover at half its size into one of the four places. The end of a high one is cut off. */
static void add_to_folder(surface_t *folder, int place, const surface_t *cover) {
    int width = cover->width / 2, height = MIN(cover->height / 2, FOLDER_HEIGHT / 2 - 1);
    int x0 = (place % 2) * (TILE_WIDTH / 2) + (TILE_WIDTH / 2 - width) / 2;
    int y0 = (place / 2) * (FOLDER_HEIGHT / 2);
    // Reading is much faster through the cache.
    const uint8_t *pixels = CachedAddr(cover->buffer);
    data_cache_hit_invalidate((void *)pixels, ALIGN(cover->height * cover->stride, 16));
    for (int y = 0; y < height; y++) {
        const uint16_t *upper = (const uint16_t *)(pixels + 2 * y * cover->stride);
        const uint16_t *lower = (const uint16_t *)((const uint8_t *)upper + cover->stride);
        uint16_t *out = (uint16_t *)((uint8_t *)folder->buffer + (y0 + y) * folder->stride) + x0;
        for (int x = 0; x < width; x++) {
            out[x] = cover_pack_mix(upper[2 * x], upper[2 * x + 1], lower[2 * x], lower[2 * x + 1]);
        }
    }
}

/** Half the size without an Expansion Pak, like the other covers. */
static surface_t *make_small(surface_t *cover) {
    if (!cover || is_memory_expanded()) {
        return cover;
    }
    surface_t *small = malloc(sizeof(surface_t));
    if (small) {
        *small = surface_alloc(FMT_RGBA16, cover->width / 2, cover->height / 2);
    }
    cover_pack_wait(cover);     // Also before it is freed
    if (small && small->buffer) {
        const uint8_t *pixels = CachedAddr(cover->buffer);
        data_cache_hit_invalidate((void *)pixels, ALIGN(cover->height * cover->stride, 16));
        for (int y = 0; y < small->height; y++) {
            const uint16_t *upper = (const uint16_t *)(pixels + 2 * y * cover->stride);
            const uint16_t *lower = (const uint16_t *)((const uint8_t *)upper + cover->stride);
            uint16_t *out = (uint16_t *)((uint8_t *)small->buffer + y * small->stride);
            for (int x = 0; x < small->width; x++) {
                out[x] = cover_pack_mix(upper[2 * x], upper[2 * x + 1], lower[2 * x], lower[2 * x + 1]);
            }
        }
    } else {
        free(small);
        small = NULL;
    }
    cover_free(cover);  // It was never drawn
    return small;
}

static surface_t *make_folder(void) {
    surface_t *folder = malloc(sizeof(surface_t));
    if (folder) {
        *folder = surface_alloc(FMT_RGBA16, TILE_WIDTH, FOLDER_HEIGHT);
        if (folder->buffer) {
            memset(folder->buffer, 0, folder->height * folder->stride);
            return folder;
        }
        free(folder);
    }
    return NULL;
}

/** Take the cover that was read in the last frame, and start with the next one. */
static void continue_folder(slot_t *slot) {
    if (slot->next) {
        cover_pack_wait(slot->next);
        slot->unfinished = slot->unfinished ? slot->unfinished : make_folder();
        if (slot->unfinished) {
            add_to_folder(slot->unfinished, slot->loaded++, slot->next);
        } else {
            slot->games_left = 0;
            note_failure(slot);
        }
        browser_grid_cover_free(slot->next);
        slot->next = NULL;
    }
    if (slot->games_left > 0 && slot->loaded < FOLDER_COVERS) {
        int game = slot->games[slot->games_left - 1];
        slot->next = cover_pack_load(library_index_text(library_index_get(game)->path));
        if (slot->next || cover_pack_is_missing()) {
            slot->games_left--;
        } else if (cover_pack_is_unreadable()) {
            slot->games_left = 0;
            note_failure(slot);
        }
    } else {
        slot->games_left = 0;
        bool has_covers = slot->unfinished != NULL;
        slot->cover = make_small(slot->unfinished);
        slot->unfinished = NULL;
        if (has_covers && !slot->cover) {
            note_failure(slot);
        }
    }
}

static bool is_unfinished(const slot_t *slot) {
    return slot->is_searching || slot->places || (slot->is_folder && (slot->games_left > 0 || slot->next || slot->unfinished));
}

/** After each step of looking for a cover. */
static void note_missing(const slot_t *slot) {
    if (!slot->is_folder && !slot->cover && !slot->boxart && !slot->failed && !slot->pack_failed && !is_unfinished(slot)) {
        missing[next_missing] = slot->key;
        next_missing = (next_missing + 1) % MISSING_MAX;
    }
}

/** Start to load the cover of one game or folder. */
static void load_slot(menu_t *menu, const browser_grid_list_t *list, int index, uint64_t key) {
    char path[512];
    grid_file_t type = list->get_path(list->arg, index, path, sizeof(path));
    cover_pack_open(menu->storage_prefix);
    if (type == GRID_FOLDER) {
        slot_t *slot = take_slot();
        *slot = (slot_t) { .key = key, .last_used_frame = frame, .is_folder = true };
        slot->games_left = library_index_find_in_folder(path, slot->games, 2 * FOLDER_COVERS);
        return;
    }
    // Without an Expansion Pak a page of covers only fits at half the size.
    surface_t *cover = is_memory_expanded() ? cover_pack_load(path) : cover_pack_load_small(path);
    if (!cover && !cover_pack_is_missing() && !cover_pack_is_unreadable()) {
        if (!cover_pack_is_waiting()) {
            no_memory.memory = memory_left();
            no_memory.selected = get_key(list, list->selected);
#ifdef FEATURE_PERF_TRACE
            debugf("NO MEMORY for the cover of %s\n", path);
#endif
        }
        return;     // Try again later
    }
    slot_t *slot = take_slot();
    *slot = (slot_t) { .key = key, .last_used_frame = frame, .pack_failed = !cover && cover_pack_gave_up() };
    if (cover) {
        slot->cover = cover;
        remote_note("GRID cover of %s\n", path);
    } else if (game_type_is_emulated(path)) {
        slot->places = !list->has_picture || list->has_picture(list->arg, index) ? BOXART_PLACES : BOXART_IN_METADATA;
        // Looking for one file in a large folder takes several frames.
        slot->check = list->has_picture ? -1 : game_check_add_picture(path);
    } else if (!game_type_is_disk(path)) {
        slot->is_searching = true;
    }
    if (!slot->cover && cover_pack_is_unreadable()) {
        note_failure(slot);
    }
    note_missing(slot);
}

/** Load the first missing cover from `first` to `last`. One per frame keeps the menu smooth. Returns false if there was one. */
static bool load_cover(menu_t *menu, const browser_grid_list_t *list, int first, int last, bool visible, bool goes_on_too) {
    int step = (first <= last) ? 1 : -1;
    for (int i = first; i != last + step; i += step) {
        uint64_t key = get_key(list, i);
        slot_t *slot = find_slot(key);
        if (slot && slot->boxart && slot->boxart->try_again && !slot->failed) {
            note_failure(slot);
        }
        bool again = slot && slot->failed && ui_clock_ticks() - slot->tried_at >= RETRY_TICKS;
        bool goes_on = slot && is_unfinished(slot);
        if (key == 0 || (slot && !again && !goes_on) || (!slot && is_missing(key)) || (!goes_on && no_memory.memory > 0)) {
            continue;
        }
        if (goes_on && !goes_on_too) {
            continue;
        }
        if (goes_on && must_wait(slot)) {
            if (game_check_is_failing() && !slot->failed) {
                note_failure(slot);
            }
            waits_for_folder = true;
            continue;
        }
        if (!has_room(menu, visible) || !ui_components_boxart_has_room()) {
            return true;
        }
        if (goes_on && slot->is_folder) {
            continue_folder(slot);
            return false;
        }
        if (goes_on && slot->is_searching) {
            continue_image_search(menu, list, i, slot);
            note_missing(slot);
            return false;
        }
        if (goes_on) {
            continue_emulated(menu, list, i, slot);
            note_missing(slot);
            return false;
        }
        if (slot) {
            slot_free(slot);
        }
        load_slot(menu, list, i, key);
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
    if (defer_work || keys.since == frame) {    // A new page is enough for one frame
        return true;
    }
    if (no_memory.memory > 0 && (get_key(list, list->selected) != no_memory.selected || memory_left() > no_memory.memory + 1024)) {
        no_memory.memory = 0;
    }

    int next = backwards ? page - 1 : page_end + 1;
    int next_end = backwards ? page - PAGE : page_end + PAGE;
    waits_for_folder = false;
    // A search on the card takes several frames, so the covers in the pack come first.
    if (!load_cover(menu, list, list->selected, list->selected, true, false) || !load_cover(menu, list, page, page_end, true, false)
        || !load_cover(menu, list, list->selected, list->selected, true, true) || !load_cover(menu, list, page, page_end, true, true)
        || !load_cover(menu, list, next, next_end, false, true)) {
        return true;
    }
    return waits_for_folder && !game_check_poll();
}

bool browser_grid_move(menu_t *menu, int *selected, int count) {
    static uint32_t moved_at;
    if (menu->actions.go_up || menu->actions.go_down) {
        uint32_t wait = menu->actions.go_fast ? PAGE_TICKS : ROW_TICKS;
        if (menu->actions.repeated && ui_clock_ticks() - moved_at < wait) {
            menu->actions.go_left = menu->actions.go_right = false;     // Of a diagonal
            return false;
        }
        moved_at = ui_clock_ticks();
    }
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
    int size = slot->cover && !is_memory_expanded() ? 2 : 1;
    float scale = slot->cover ? size * area->width / TILE_WIDTH : fminf(area->width / image->width, area->height / image->height);
    int width = image->width * scale;
    int height = image->height * scale;
    area->x += ((int)area->width - width) / 2;
    area->y += ((int)area->height - height) / 2;
    area->width = width;
    area->height = height;
    return image;
}

void browser_grid_leave_to_game(const browser_grid_list_t *list) {
    const slot_t *slot = find_slot(get_key(list, list->selected));
    surface_t *image = get_image(slot, &(component_rect_t) { 0 });
    if (image && !slot->is_folder && selected_area.width > 0) {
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
        int scale = is_memory_expanded() ? 1 : 2;       // See cover_pack_load_small()
        int w = cover->width * scale, h = cover->height * scale;
        ui_components_image_draw_scaled(cover, (component_rect_t) { x0 + (width - w) / 2, y0 + (height - h) / 2, w, h });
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

static void draw_label(const char *text, menu_font_style_t style, int x0, int y0, int width) {
    canvas_line(style, ALIGN_CENTER, x0 + 4, y0, width - 8, text, NULL);
}

/** A name in an outline. A folder has a tab. */
static void draw_name(const list_row_t *row, const char *kind, component_rect_t tile) {
    int x0 = tile.x, y0 = tile.y, x1 = x0 + tile.width, y1 = y0 + tile.height, top = y0;
    if (row->is_folder) {
        top = y0 + 10;
        canvas_fill(x0, y0, x0 + 50, top, NAME_LINE);
    }
    draw_border(x0, top, x1, y1, 1, NAME_LINE);
    char *escaped = ui_components_text_escape(row->text);
    const char *name = escaped ? escaped : row->text;
    int bottom = kind[0] ? y1 - LABEL_HEIGHT : y1 - 4;
    canvas_text(&(rdpq_textparms_t) {
        .style_id = row->style, .width = x1 - x0 - 12, .height = bottom - top - 4,
        .align = ALIGN_CENTER, .valign = VALIGN_CENTER, .wrap = WRAP_WORD,
    }, x0 + 6, top + 4, name, strlen(name));
    free(escaped);
    if (kind[0]) {
        draw_label(kind, STL_GRAY, x0, y1 - LABEL_HEIGHT + 1, x1 - x0);
    }
}

/** Four games of a folder, and its name below. */
static void draw_folder(const list_row_t *row, surface_t *covers, component_rect_t tile, bool is_selected) {
    int y = tile.y + tile.height - LABEL_HEIGHT;
    if (is_selected) {
        ui_components_selected_row_draw(tile.x, y, tile.x + tile.width, y + LABEL_HEIGHT);
    }
    ui_components_image_draw_scaled(covers, (component_rect_t) { tile.x, tile.y, tile.width, tile.height - LABEL_HEIGHT });
    draw_label(row->text, is_selected ? ui_components_selected_row_style(row->style) : row->style, tile.x, y + 1, tile.width);
}

/** Name of the selected game, and its position. */
static void draw_caption(const browser_grid_list_t *list, const list_row_t *row) {
    char text[48];
    snprintf(text, sizeof(text), "%s%s%d/%d", row->detail, row->detail[0] ? "   " : "", list->selected + 1, list->count);
    int width = GRID_X1 - GRID_X - fonts_get_width(text) - 12;
    canvas_line(STL_GRAY, ALIGN_RIGHT, GRID_X, CAPTION_Y, GRID_X1 - GRID_X, text, NULL);
    canvas_line(row->style, ALIGN_LEFT, GRID_X, CAPTION_Y, width, row->text, row->note);
}

/** What a game without a cover is for: "SNES" */
static void get_kind(const browser_grid_list_t *list, int index, char *kind, size_t size) {
    char path[512];
    kind[0] = '\0';
    if (list->get_path(list->arg, index, path, sizeof(path)) != GRID_GAME) {
        return;
    }
    const game_system_t *system = game_type_get_system(path);
    if (game_type_is_disk(path)) {
        snprintf(kind, size, "64DD");
    } else if (system) {
        snprintf(kind, size, "%s", system->short_name);
    }
}

static component_rect_t get_tile(int place, bool is_selected) {
    if (look_is_screen(LOOK_GRID)) {
        return look_get_grid_place(place % COLUMNS, place / COLUMNS, TILE_WIDTH, TILE_HEIGHT, is_selected ? GROW / 2 : 0);
    }
    int x = GRID_X + (place % COLUMNS) * (TILE_WIDTH + GAP);
    int y = GRID_Y + (place / COLUMNS) * (TILE_HEIGHT + GAP);
    if (!is_selected) {
        return (component_rect_t) { x, y, TILE_WIDTH, TILE_HEIGHT };
    }
    // A little larger, but inside the frame
    int width = TILE_WIDTH + GROW, height = TILE_HEIGHT + GROW * TILE_HEIGHT / TILE_WIDTH;
    x = MAX(VISIBLE_AREA_X0 + 2, MIN(x - (width - TILE_WIDTH) / 2, GRID_X1 - width));
    y = MIN(y - (height - TILE_HEIGHT) / 2, LAYOUT_ACTIONS_SEPARATOR_Y - 2 - height);
    return (component_rect_t) { x, y, width, height };
}

/** Whether there may still be a cover. */
static bool is_cover_loading(const slot_t *slot, uint64_t key) {
    return key != 0 && (!slot ? !is_missing(key) : (!slot->failed && (is_unfinished(slot) || (slot->boxart && slot->boxart->loading))));
}

/** Whether a tile stays empty for now. Once it has shown its name, only the cover takes its place. */
static bool tile_waits(int index, uint64_t key, const slot_t *slot, bool has_image, bool may_wait) {
    bool *has_name = &keys.has_name[index - keys.first];
    bool waits = !has_image && may_wait && !*has_name && is_cover_loading(slot, key);
    *has_name = !has_image && !waits;
    return waits;
}

/** Like draw_tile(), with the look drawing everything but the cover. */
static surface_t *draw_look_tile(const browser_grid_list_t *list, int index) {
    bool is_selected = index == list->selected;
    uint64_t key = get_key(list, index);
    const slot_t *slot = find_slot(key);
    component_rect_t place = get_tile(index % PAGE, is_selected);
    component_rect_t area = place;
    surface_t *image = get_image(slot, &area);
    // It stands on the shelf.
    area.y = place.y + place.height - area.height;

    list_row_t row = { .style = STL_DEFAULT, .detail_style = STL_GRAY, .game = -1 };
    char kind[12] = "";
    bool is_loading = tile_waits(index, key, slot, image != NULL, true);
    if (is_selected || !image || slot->is_folder) {
        list->get_row(list->arg, index, &row);
    }
    if (!image && !is_loading) {
        get_kind(list, index, kind, sizeof(kind));
    }
    look_grid_tile_t tile = {
        .name = row.text, .note = row.note, .detail = row.is_folder ? "" : row.detail, .kind = kind, .cartridge = row.system ? row.system->cartridge : CARTRIDGE_OWN, .place = place,
        .cover = image ? area : (component_rect_t) { 0 }, .image = image, .game = row.game, .is_folder = row.is_folder, .is_selected = is_selected, .is_loading = is_loading,
    };
    if (look_draws_whole_grid()) {
        if (image) {
            cover_pack_wait(image);
        }
        tile.index = index;
        tile.is_new = keys.is_new;
        tile.game = list->get_game(list->arg, index);
        tile.is_gone = list->is_gone && list->is_gone(list->arg, index);
        look_draw_grid_tile(&tile, false);
        if (is_selected) {
            selected_area = (component_rect_t) { 0 };
        }
        return NULL;
    }
    look_draw_grid_tile(&tile, false);
    surface_t *moving = NULL;
    if (image) {
        cover_pack_wait(image);
        if (is_selected && !row.is_folder && ui_components_cover_move_update(&area)) {
            moving = image;
        } else {
            ui_components_image_draw_scaled(image, area);
        }
        if (list->is_gone && list->is_gone(list->arg, index)) {
            canvas_blend(area.x, area.y, area.x + area.width, area.y + area.height, RGBA32(0x00, 0x00, 0x00, 0xB0));
        }
    }
    look_draw_grid_tile(&tile, true);
    if (is_selected) {
        selected_area = image && !row.is_folder ? area : (component_rect_t) { 0 };
    }
    return moving;
}

/** Returns the cover if it is still moving to its place, to be drawn over everything else. */
static surface_t *draw_tile(const browser_grid_list_t *list, int index) {
    if (look_is_screen(LOOK_GRID)) {
        return draw_look_tile(list, index);
    }
    bool is_selected = index == list->selected;
    uint64_t key = get_key(list, index);
    const slot_t *slot = find_slot(key);
    bool has_image = slot && (slot->cover || (slot->boxart && slot->boxart->image));
    component_rect_t tile = get_tile(index % PAGE, is_selected && has_image);
    component_rect_t area = tile;
    surface_t *image = get_image(slot, &area);
    bool is_folder = image && slot->is_folder;
    surface_t *moving = NULL;
    bool waits = tile_waits(index, key, slot, image != NULL, frame - keys.since < NAME_FRAMES);

    list_row_t row = { .style = STL_DEFAULT, .detail_style = STL_GRAY, .game = -1 };
    if ((!image && !waits) || is_folder || is_selected) {
        list->get_row(list->arg, index, &row);
    }
    if (is_selected) {
        draw_caption(list, &row);
        if (image) {
            canvas_fill(tile.x, tile.y, tile.x + tile.width, tile.y + tile.height, RGBA32(0x00, 0x00, 0x00, 0xFF));
        }
    }

    if (is_folder) {
        draw_folder(&row, image, tile, is_selected);
    } else if (image) {
        cover_pack_wait(image);
        if (is_selected && ui_components_cover_move_update(&area)) {
            moving = image;
        } else {
            ui_components_image_draw_scaled(image, area);
        }
        if (list->is_gone && list->is_gone(list->arg, index)) {
            canvas_blend(tile.x, tile.y, tile.x + tile.width, tile.y + tile.height, RGBA32(0x00, 0x00, 0x00, 0xB0));
        }
    } else if (waits) {
        int x1 = tile.x + tile.width, y1 = tile.y + tile.height;
        canvas_blend(tile.x, tile.y, x1, tile.y + 1, EMPTY_LINE);
        canvas_blend(tile.x, y1 - 1, x1, y1, EMPTY_LINE);
        canvas_blend(tile.x, tile.y + 1, tile.x + 1, y1 - 1, EMPTY_LINE);
        canvas_blend(x1 - 1, tile.y + 1, x1, y1 - 1, EMPTY_LINE);
    } else {
        char kind[12];
        get_kind(list, index, kind, sizeof(kind));
        draw_name(&row, kind, tile);
    }

    if (is_selected) {
        selected_area = image && !is_folder ? area : (component_rect_t) { 0 };
        draw_selection(tile.x, tile.y, tile.x + tile.width, tile.y + tile.height);
    }
    return moving;
}

void browser_grid_draw(const browser_grid_list_t *list) {
    if (list->count <= 0) {
        return;
    }
    int page = (list->selected / PAGE) * PAGE;
    for (int i = page; i < page + PAGE && i < list->count; i++) {
        if (i != list->selected) {
            draw_tile(list, i);
        }
    }
    surface_t *moving = draw_tile(list, list->selected);
    keys.is_new = false;

    if (look_is_screen(LOOK_GRID)) {
        look_draw_grid_position(list->selected, list->count, page / PAGE, (list->count + PAGE - 1) / PAGE);
    } else if (list->count > PAGE) {
        const int top = VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS;
        ui_components_scrollbar_draw(VISIBLE_AREA_X1 - SCROLLBAR_WIDTH, top, SCROLLBAR_WIDTH, LAYOUT_ACTIONS_SEPARATOR_Y - top,
            page / PAGE, (list->count + PAGE - 1) / PAGE, 1);
    }

    if (moving) {
        ui_components_image_draw_scaled(moving, selected_area);
    }
}
