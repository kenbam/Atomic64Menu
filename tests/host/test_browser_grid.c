// How the grid loads its covers, and what it does after errors. Nothing is drawn.
#include <assert.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <surface.h>

#include "game_type.h"

// Too much of the menu is behind these files.
#define MENU_STATE_H__
#define UI_COMPONENTS_H__
#define COMPONENTS_CONSTANTS_H__
#define FONTS_H__
#define ROM_INFO_H__
#define VIEWS_H__
#define UTILS_H__
#define REMOTE_H__

#define MAX(a, b)       ((a) > (b) ? (a) : (b))
#define MIN(a, b)       ((a) < (b) ? (a) : (b))
#define ALIGN(x, to)    (((x) + (to) - 1) & ~((to) - 1))
#define CachedAddr(x)   (x)
#define strupr(text)    ((void)(text))

typedef struct {
    const char *storage_prefix;
    struct { bool go_up, go_down, go_left, go_right, go_fast, repeated; } actions;
} menu_t;
typedef struct component_boxart { bool loading; surface_t *image; char *path; bool try_again; } component_boxart_t;
typedef struct { float x, y, width, height; } component_rect_t;
typedef enum { STL_DEFAULT, STL_GRAY } menu_font_style_t;
typedef struct {
    char text[64];
    menu_font_style_t style;
    char note[16], detail[16];
    menu_font_style_t detail_style;
    int game;
    bool is_folder;
    const game_system_t *system;
} list_row_t;
typedef void (*list_get_row_t)(void *arg, int index, list_row_t *row);
typedef struct { uint64_t check_code; char game_code[4]; char title[21]; } rom_quick_info_t;
typedef enum { ROM_OK, ROM_ERR_LOAD_IO } rom_err_t;
typedef enum { IMAGE_BOXART_FRONT } file_image_type_t;
typedef struct { int step; } boxart_search_t;
typedef struct { int r, g, b, a; } color_t;
typedef struct { int style_id, width, height, align, valign, wrap; } rdpq_textparms_t;
typedef struct { float scale_x, scale_y; } rdpq_blitparms_t;
#define RGBA32(r, g, b, a) ((color_t) { r, g, b, a })
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT, VALIGN_CENTER, WRAP_WORD };
enum { VISIBLE_AREA_X0 = 32, VISIBLE_AREA_Y0 = 24, VISIBLE_AREA_X1 = 608, TAB_HEIGHT = 20, BORDER_THICKNESS = 4, LAYOUT_ACTIONS_SEPARATOR_Y = 400 };
#define BOXART_NEXT_TO_GAME (3)
#define BOXART_IN_METADATA  (12)
#define BOXART_PLACES       (15)

#define data_cache_hit_invalidate(address, size)    ((void)0)
#define remote_note(...)                            ((void)0)
#define rspq_wait()                                 ((void)0)
#define canvas_call_deferred(function, arg)         function(arg)
#define canvas_fill(...)                            draw_nothing(0, __VA_ARGS__)
#define canvas_blend(...)                           draw_nothing(0, __VA_ARGS__)
#define canvas_image(...)                           draw_nothing(0, __VA_ARGS__)
#define canvas_text(...)                            draw_nothing(0, __VA_ARGS__)
#define canvas_line(...)                            draw_nothing(0, __VA_ARGS__)
#define canvas_set_clip(...)                        draw_nothing(0, __VA_ARGS__)
#define canvas_reset_clip()                         ((void)0)
#define fonts_get_width(text)                       (0 * strlen(text))
#define ui_components_text_escape(text)             strdup(text)
#define ui_components_selected_row_draw(...)        draw_nothing(0, __VA_ARGS__)
#define ui_components_selected_row_style(style)     (style)
#define ui_components_image_draw_scaled(...)        draw_nothing(0, __VA_ARGS__)
#define ui_components_scrollbar_draw(...)           draw_nothing(0, __VA_ARGS__)
#define ui_components_cover_move_start(...)         ((void)0)
#define ui_components_cover_move_update(area)       ((void)(area), false)
#define ui_components_boxart_has_room()             (true)
#define ui_components_boxart_forget_oldest()        (false)
#define view_load_rom_forget(menu)                  ((void)(menu))

static void draw_nothing(int first, ...) { }
static void ui_components_cover_move_stop(void) { }

static bool is_expanded, pack_missing, pack_gave_up, pack_unreadable, try_later;
static bool card_fails, file_exists_now, labels_wait;
static int reads, looks, image_loads, folder_games;
static uint32_t ticks;
static uint64_t now_us;
static int steps_in_frame;
static int surfaces;             // That there is memory for
static size_t free_memory = 100000;
static int cover_loads;
static void *written_by_dma;
static component_boxart_t *next_image;

static uint64_t get_ticks_us(void) { return now_us; }
bool is_memory_expanded(void) { return is_expanded; }

static surface_t fake_alloc(tex_format_t format, uint16_t width, uint16_t height) {
    return surfaces-- > 0 ? surface_alloc(format, width, height) : (surface_t) { 0 };
}

static void fake_free(surface_t *surface) {
    assert(!surface->buffer || surface->buffer != written_by_dma);
    surface_free(surface);
}

static rom_err_t rom_info_read_quick(const char *path, rom_quick_info_t *info) {
    reads++;
    if (card_fails || !file_exists_now) {
        return ROM_ERR_LOAD_IO;
    }
    *info = (rom_quick_info_t) { .game_code = { 'N', 'A', 'B', 'E' } };
    return ROM_OK;
}

static component_boxart_t *load_image(void) {
    looks++;
    component_boxart_t *image = next_image;
    next_image = NULL;
    image_loads += image != NULL;
    return image;
}

static void ui_components_boxart_search_start(boxart_search_t *search, uint64_t check_code, const char *code, const char *title, file_image_type_t type) {
    *search = (boxart_search_t) { .step = 1 };
}

/** In four steps, each as slow as a large folder on a real card. */
static bool ui_components_boxart_search_continue(boxart_search_t *search, const char *prefix, component_boxart_t **image) {
    assert(search->step >= 1 && search->step <= 4);
    assert(steps_in_frame++ == 0);
    now_us += 5000;
    *image = search->step == 4 ? load_image() : NULL;
    return search->step++ < 4;
}

static void ui_components_boxart_search_cancel(boxart_search_t *search) { search->step = 0; }

static component_boxart_t *ui_components_boxart_init_file(const char *prefix, const char *path, int places) {
    assert(places && (places & (places - 1)) == 0);     // Only one for each frame
    return load_image();
}

static bool ui_components_boxart_try_later(void) { return try_later; }
static void ui_components_boxart_free(component_boxart_t *image) { free(image); }

#define surface_alloc   fake_alloc
#define surface_free    fake_free
#include "browser_grid.c"
#undef surface_alloc
#undef surface_free

void sound_play_effect(sound_effect_t effect) { }
static size_t largest_piece = 1 << 20;
static int pieces = 16;          // Of the largest size
bool memory_is_free(size_t size) { return size <= largest_piece; }
bool memory_is_free_in_pieces(size_t size, size_t piece_size) { return piece_size <= largest_piece && size <= pieces * piece_size; }
size_t memory_left(void) { return free_memory; }
bool cover_pack_is_waiting(void) { return false; }
uint32_t ui_clock_ticks(void) { return ticks; }
bool game_type_is_disk(const char *path) { return false; }
bool look_is_screen(look_screen_t screen) { return false; }
bool look_draws_whole_grid(void) { return false; }
bool look_labels_need_memory(void) { return labels_wait; }
component_rect_t look_get_grid_place(int column, int row, int width, int height, int grow) { return (component_rect_t) { 0 }; }
void look_draw_grid_tile(const look_grid_tile_t *tile, bool over) { }
void look_draw_grid_position(int selected, int count, int page, int pages) { }
bool game_type_is_emulated(const char *path) { return strstr(path, ".nes"); }
const game_system_t *game_type_get_system(const char *path) { return NULL; }
uint64_t path_make_key(const char *path) { return 1 + (unsigned char)path[0]; }

file_state_t file_get_state(const char *path, int64_t *size) {
    *size = file_exists_now ? 1 << 20 : 0;
    return card_fails ? FILE_ERROR : file_exists_now ? FILE_FOUND : FILE_MISSING;
}

static game_picture_t picture;
static int folder_reads;         // Frames until the folder is read
static bool folder_fails;
int game_check_add_picture(const char *path) { return 0; }
game_picture_t game_check_get_picture(int number) { return folder_reads > 0 || folder_fails ? PICTURE_LATER : picture; }
bool game_check_is_failing(void) { return folder_fails; }
bool game_check_poll(void) { return folder_reads == 0 || --folder_reads == 0; }

static library_game_t game;
int library_index_find(const char *path, uint64_t check_code) { return -1; }
const library_game_t *library_index_get(int index) { return &game; }
const char *library_index_text(uint32_t offset) { return "a"; }
int library_index_find_in_folder(const char *folder, uint16_t *found, int count) {
    memset(found, 0, folder_games * sizeof(*found));
    return folder_games;
}

void cover_pack_open(const char *prefix) { }
bool cover_pack_is_missing(void) { return pack_missing; }
bool cover_pack_gave_up(void) { return pack_gave_up; }
bool cover_pack_is_unreadable(void) { return pack_unreadable; }

surface_t *cover_pack_load(const char *path) {
    if (pack_missing || pack_unreadable) {
        return NULL;
    }
    surface_t *cover = malloc(sizeof(*cover));
    *cover = surface_alloc(FMT_RGBA16, COVER_PACK_WIDTH, COVER_PACK_HEIGHT);
    memset(cover->buffer, 0, cover->height * cover->stride);
    written_by_dma = cover->buffer;
    return cover;
}

/** Has its own memory, and nothing writes to it later. */
surface_t *cover_pack_load_small(const char *path) {
    cover_loads++;
    surface_t *cover = pack_missing || pack_unreadable ? NULL : malloc(sizeof(*cover));
    if (cover) {
        *cover = fake_alloc(FMT_RGBA16, COVER_PACK_WIDTH / 2, COVER_PACK_HEIGHT / 2);
        if (!cover->buffer) {
            free(cover);
            return NULL;
        }
    }
    return cover;
}

void cover_pack_wait(const surface_t *cover) { written_by_dma = NULL; }

static const char *path;
static bool gone;

static grid_file_t get_path(void *arg, int index, char *out, size_t size) {
    snprintf(out, size, "%s", path);
    return strchr(path, '.') ? GRID_GAME : GRID_FOLDER;
}

static bool is_gone(void *arg, int index) { return gone; }

/** Returns the number of frames in which there was something to do. */
static int run_frames(int frames) {
    static menu_t menu = { .storage_prefix = "sd:" };
    browser_grid_list_t list = { .id = &menu, .count = 1, .get_path = get_path, .is_gone = is_gone };
    int busy = 0;
    for (int i = 0; i < frames; i++) {
        ticks += i & 1;
        steps_in_frame = 0;
        busy += browser_grid_prepare(&menu, &list, false);
    }
    return busy;
}

static int run(int seconds) { return run_frames(seconds * 60); }

static void start(const char *new_path) {
    browser_grid_clear();
    browser_grid_forget_missing();
    browser_grid_refresh();
    path = new_path;
    is_expanded = true;
    surfaces = 1000;
    pack_missing = pack_gave_up = pack_unreadable = try_later = card_fails = file_exists_now = gone = false;
    reads = looks = image_loads = folder_games = folder_reads = 0;
    picture = PICTURE_POSSIBLE;
    folder_fails = false;
}

static component_boxart_t *make_image(bool try_again) {
    component_boxart_t *image = calloc(1, sizeof(*image));
    image->try_again = try_again;
    return image;
}

int main(void) {
    // Labels on the screen come before covers of the next page.
    assert(has_room(NULL, false));
    labels_wait = true;
    assert(!has_room(NULL, false) && has_room(NULL, true));
    labels_wait = false;

    // A game that is no longer on the card is looked for once.
    start("a.z64");
    pack_missing = true;
    assert(run(10) == 3 && reads == 1 && looks == 0);     // The first frame of a page does nothing else
    start("a.z64");
    pack_missing = gone = true;
    assert(run(10) == 3 && reads == 0);

    // The same without its image
    start("a.z64");
    pack_missing = file_exists_now = true;
    assert(run(10) == 6 && reads == 1 && looks == 1);

    // Files change in the middle of the search. It starts again, or it would miss what is new.
    start("a.z64");
    pack_missing = file_exists_now = true;
    for (int i = 0; image_search.state.step < 3; i++) {
        run_frames(1);
        assert(i < 10);
    }
    browser_grid_forget_missing();
    assert(image_search.key == 0 && image_search.state.step == 0);
    assert(run(10) == 5 && looks == 1);

    // An image that is damaged may have been replaced.
    start("a.nes");
    pack_missing = true;
    next_image = make_image(false);
    run(10);
    assert(slots[0].boxart && looks == 1);
    browser_grid_forget_missing();
    run(10);
    assert(looks > 1);

    // The card can't be read for a while.
    start("a.z64");
    pack_missing = card_fails = true;
    run(10);
    assert(reads >= 5 && reads <= 12);
    card_fails = false;
    file_exists_now = true;
    next_image = make_image(false);
    run(2);
    reads = 0;
    assert(image_loads == 1 && run(10) == 0 && reads == 0);

    // An error in the middle of an image
    start("a.z64");
    pack_missing = file_exists_now = true;
    next_image = make_image(true);
    run(1);
    next_image = make_image(false);
    run(3);
    assert(image_loads == 2 && run(10) == 0);

    // The covers can't be read, the images can.
    start("a.z64");
    pack_unreadable = file_exists_now = true;
    next_image = make_image(false);
    assert(run(10) == 6 && image_loads == 1);

    // Four places for the image of an emulated game, one per frame
    start("a.nes");
    pack_missing = true;
    assert(run(10) == 6 && looks == 4);

    // Two of them are next to the game. Its folder is read first.
    start("a.nes");
    pack_missing = true;
    picture = PICTURE_NONE;
    folder_reads = 20;
    assert(run(10) >= 20 && looks == 2);

    // Nobody looks again when the tab opens the next time, until files have changed.
    browser_grid_clear();
    browser_grid_refresh();
    assert(run(10) == 1 && looks == 2 && !is_cover_loading(NULL, get_key(&(browser_grid_list_t) { .count = 1, .get_path = get_path }, 0)));
    browser_grid_forget_missing();
    assert(run(10) > 1 && looks == 4);
    browser_grid_forget_missing();      // Also without another tab in between
    assert(run(10) > 1 && looks == 6);

    // While the folder can't be read, the tile shows the name. Later the picture comes.
    start("a.nes");
    pack_missing = true;
    folder_reads = 1000;
    run(1);
    assert(tile_waits(0, slots[0].key, &slots[0], false, true));
    folder_reads = 0;
    folder_fails = true;
    run(1);
    assert(slots[0].key && !tile_waits(0, slots[0].key, &slots[0], false, true));
    folder_fails = false;
    slots[0].failed = false;
    assert(is_cover_loading(&slots[0], slots[0].key) && !tile_waits(0, slots[0].key, &slots[0], false, true));   // The name stays
    slots[0].failed = true;
    next_image = make_image(false);
    run(2);
    assert(image_loads == 1);

    // A cover that couldn't be read is not a missing one.
    start("a.nes");
    pack_missing = pack_gave_up = true;
    run(10);
    pack_missing = pack_gave_up = false;
    browser_grid_clear();
    run(1);
    assert(slots[0].cover);

    // Without an Expansion Pak, a cover that has no room is not freed while the cartridge still writes it.
    start("a.z64");
    is_expanded = false;
    surfaces = 0;
    cover_loads = 0;
    run(3);
    assert(cover_loads == 1 && !slots[0].cover);   // It is tried again after something was freed, or for another game.
    path = "b.z64";
    browser_grid_refresh();
    run(3);
    assert(cover_loads == 2);
    free_memory += 500;
    run(1);
    assert(cover_loads == 2);
    surfaces = 1000;
    free_memory += 5000;
    run(2);
    assert(cover_loads == 3);
    assert(slots[0].cover && slots[0].cover->width == COVER_PACK_WIDTH / 2 && !slots[0].failed);

    // The same for a folder, and for its small copy
    for (int i = 0; i < 2; i++) {
        start("folder");
        is_expanded = false;
        folder_games = 2;
        surfaces = i;
        run(1);
        assert(!slots[0].cover && slots[0].failed);
        surfaces = 1000;
        run(3);
        assert(slots[0].cover && run(10) == 0);
    }

    // A held direction waits between rows, a new press doesn't.
    menu_t menu = { .actions = { .go_down = true } };
    int selected = 0;
    assert(browser_grid_move(&menu, &selected, 1000) && browser_grid_move(&menu, &selected, 1000) && selected == 2 * COLUMNS);
    menu.actions.repeated = true;
    ticks += ROW_TICKS - 1;
    assert(!browser_grid_move(&menu, &selected, 1000));
    ticks++;
    assert(browser_grid_move(&menu, &selected, 1000) && selected == 3 * COLUMNS);
    menu.actions.go_fast = menu.actions.go_left = true;
    ticks += ROW_TICKS;
    assert(!browser_grid_move(&menu, &selected, 1000) && !menu.actions.go_left);    // It would change the tab
    ticks += PAGE_TICKS - ROW_TICKS;
    assert(browser_grid_move(&menu, &selected, 1000) && selected == (3 * COLUMNS) + PAGE);
    menu.actions = (typeof(menu.actions)) { .go_right = true, .repeated = true };
    assert(browser_grid_move(&menu, &selected, 1000) && browser_grid_move(&menu, &selected, 1000));

    // The covers stay for the next grid while a game is open, however the free memory is split up. A long list needs one piece.
    start("a.z64");
    run(1);
    assert(slots[0].cover);
    largest_piece = 100 * 1024;
    browser_grid_leave(NULL, true);
    assert(slots[0].cover);
    is_expanded = false;
    browser_grid_leave(NULL, true);
    assert(!slots[0].cover);
    is_expanded = true;
    browser_grid_refresh();
    run(1);
    assert(slots[0].cover);
    browser_grid_leave(NULL, false);
    assert(!slots[0].cover);
    run(1);
    pieces = 5;
    browser_grid_leave(NULL, true);
    assert(!slots[0].cover);
    pieces = 16;
    run(1);
    assert(slots[0].cover);
    browser_grid_free_kept();
    assert(!slots[0].cover);

    browser_grid_clear();
    return 0;
}
