#include <fenv.h>
#include <math.h>

#include "host.h"
#include "libdragon.h"
#include "menu/manual_file.h"
#include "menu/path.h"

/* The viewer is built with a menu and a screen that have only what it uses. */
#define VIEWS_H__
#define LOOK_H__
#define SOUND_H__
#define DISPLAY_WIDTH   (640)
#define DISPLAY_HEIGHT  (480)

typedef enum { MENU_MODE_LOAD_ROM, MENU_MODE_MANUAL_VIEWER } menu_mode_t;
typedef struct {
    menu_mode_t mode, next_mode;
    struct { bool go_up, go_down, go_left, go_right, go_fast, repeated, enter, back, options, settings, lz_context; } actions;
    struct { path_t *path; menu_mode_t return_mode; } manual;
} menu_t;

typedef struct { int width, height; } screen_t;
typedef struct { int x0, y0, x1, y1; } area_t;
typedef struct { int palette; } rdpq_tileparms_t;
typedef struct { int style_id, width, height, align, wrap; } rdpq_textparms_t;
#define surface_t                       screen_t
#define surface_make(pixels, format, w, h, stride) ((screen_t) { w, h })
#define PhysicalAddr(pixels)            (pixels)
#define RGBA32(r, g, b, a)              (0)
enum { TILE0, TILE4 = 4 };
enum { STL_DEFAULT, ALIGN_RIGHT, WRAP_ELLIPSES };
#define rdpq_set_texture_image_raw(...) ((void)0)
#define rdpq_load_tile(...)             ((void)0)
#define rdpq_mode_tlut(...)             ((void)0)
#define rdpq_set_tile(tile, format, address, pitch, ...) ((void)(address))
#define rdpq_set_tile_size(...)         ((void)0)
#define rdpq_mode_filter(...)           ((void)0)
#define rdpq_tex_upload_tlut(colors, ...) ((void)(colors))
#define rdpq_tex_upload_sub(tile, band, ...) ((void)(band))
#define rdpq_set_mode_fill(color)      ((void)0)
#define rdpq_fill_rectangle(...)        ((void)0)
#define rdpq_set_mode_standard()        (copy_mode = false)
#define rdpq_sync_pipe()                ((void)0)
#define canvas_set_copy_mode(part, see_through) (copy_mode = true)
#define canvas_begin(display)           ((void)0)
#define canvas_show()                   ((void)0)
#define canvas_fill(...)                ((void)0)
#define canvas_text(parms, x, y, text, length) ((void)(parms), (void)(text), (void)(x), (void)(y))
#define ui_components_box_draw(...)     ((void)0)
#define ui_components_loader_draw(...)  ((void)0)
#define ui_components_messagebox_draw(...) ((void)0)
#define ui_components_actions_bar_text_draw(style, align, valign, ...) ((void)snprintf(NULL, 0, __VA_ARGS__))
#define sound_play_effect(effect)       ((void)0)
#define fonts_get_line_height()         (19)
#define look_is_active()                (false)
#define look_draw_no_background()       ((void)0)
#define look_made_room()                ((void)0)
#define view_load_rom_restore(menu)     (is_restored)

static uint64_t now = 100000;
static bool copy_mode, is_loaded = true;
static int bands_loaded = 100;     // Of the second sheet
static area_t drawn_part;
static int pictures_drawn, errors;
static bool is_restored = true;

static uint64_t get_ticks_ms (void) { return now; }
static bool has_expansion = true;
static int lines_free;     // Without an Expansion Pak
static bool is_searching;  // For games, which takes memory
bool is_memory_expanded (void) { return has_expansion; }
static void menu_show_error (menu_t *menu, const char *text) { errors++; }

static void rdpq_texture_rectangle_scaled (int tile, float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1) {
    CHECK(x0 < x1 && y0 < y1 && s0 >= 0 && t0 >= 0);
    // The scissor of a console must not cut the left side of anything in copy mode.
    CHECK(!copy_mode || (x0 >= drawn_part.x0 && x1 <= drawn_part.x1));
    pictures_drawn++;
}

/** Draw all of it, then only the corner with the page number. */
static void canvas_custom (area_t area, void (*draw) (const void *, const area_t *), const void *data, size_t size) {
    drawn_part = area;
    draw(data, &drawn_part);
    drawn_part = (area_t) { area.x1 - 77, area.y1 - 24, area.x1, area.y1 };
    draw(data, &drawn_part);
}

#include "menu/block_image.c"
#include "menu/views/manual_viewer.c"

static const manual_picture_t pictures[] = {
    [MANUAL_SHEET] = { .width = 576, .height = 400 },
    [MANUAL_PAGE] = { .width = 576, .height = 800 },
    [MANUAL_PAGE_RIGHT] = { .width = 576, .height = 800 },
};
static uint8_t pixels[8 * BLOCK_IMAGE_SIZE * 1024];

bool manual_file_open (const char *path) { return true; }
void manual_file_close (void) {}
int manual_file_count (void) { return 3; }
int manual_file_start (void) { return 0; }
bool manual_file_is_old (void) { return false; }
const manual_picture_t *manual_file_get (int sheet, manual_part_t part) { return &pictures[part]; }
void manual_cache_clear (void) {}
void library_check_pause (void) { is_searching = false; }
int manual_cache_reserve (int lines) { return is_searching ? 0 : MIN(lines_free, ((lines + BLOCK_IMAGE_SIZE - 1) / BLOCK_IMAGE_SIZE) * BLOCK_IMAGE_SIZE); }
int manual_cache_band_height (const manual_picture_t *picture) { return BLOCK_IMAGE_SIZE; }
void manual_cache_begin (void) {}
bool manual_cache_want (int sheet, manual_part_t part, int first, int last, manual_want_t want) { return is_loaded && (sheet != 1 || bands_loaded == 100); }
manual_cache_state_t manual_cache_poll (void) { return MANUAL_CACHE_OK; }
void manual_cache_continue (void) {}
void manual_cache_retry (void) {}
void *manual_cache_get (int sheet, manual_part_t part, int band, uint32_t *serial) { return is_loaded && (sheet != 1 || band < bands_loaded) ? pixels : NULL; }
int manual_pages_get (const char *manual, int fallback) { return fallback; }
void manual_pages_set (const char *manual, int page) {}

static menu_t menu = { .mode = MENU_MODE_LOAD_ROM };

static void open_manual (void) {
    is_searching = true;
    menu.mode = MENU_MODE_LOAD_ROM;
    view_manual_viewer_open(&menu, path_create("test.manual"));
    menu.mode = MENU_MODE_MANUAL_VIEWER;
    view_manual_viewer_init(&menu);
}

static void frame (void) {
    now += 17;
    view_manual_viewer_display(&menu, &(surface_t) { DISPLAY_WIDTH, DISPLAY_HEIGHT });
    memset(&menu.actions, 0, sizeof(menu.actions));
}

#define PRESS(button) do { menu.actions.button = true; frame(); } while (0)

int main (void) {
    feenableexcept(FE_DIVBYZERO | FE_INVALID);      // Like the console

    // Nothing is on the screen yet when the first button comes. The second time, the last manual was.
    for (int i = 0; i < 2; i++) {
        open_manual();
        is_loaded = false;
        PRESS(go_down);
        PRESS(options);
        PRESS(go_down);
        PRESS(go_right);
        PRESS(enter);
        is_loaded = true;
        frame();
        CHECK(is_shown && pictures_drawn > 0);
        PRESS(options);
        PRESS(back);
        PRESS(back);
        CHECK(menu.next_mode == MENU_MODE_LOAD_ROM);
    }

    // The next page covers this one from the top, as far as it is loaded.
    open_manual();
    frame();
    bands_loaded = 0;
    PRESS(go_right);
    CHECK(!is_shown && shown.sheet == 0 && coming.sheet == 1 && get_covered_y() == 0);
    for (int i = 1, last = 0; i < 4; i++) {
        bands_loaded = i;
        frame();
        CHECK(!is_shown && coming_lines == i * BLOCK_IMAGE_SIZE && get_covered_y() > last);
        last = get_covered_y();
    }
    // Back to the page that is still there, and forward again
    PRESS(go_left);
    CHECK(is_shown && shown.sheet == 0 && !coming.picture);
    bands_loaded = 100;
    PRESS(go_right);
    CHECK(is_shown && shown.sheet == 1 && !coming.picture);
    PRESS(back);

    // The last picture stays until the page of the game is there, but not for long.
    open_manual();
    frame();
    is_restored = false;
    PRESS(back);
    PRESS(go_right);
    CHECK(menu.next_mode == MENU_MODE_MANUAL_VIEWER && place.sheet == 0);
    is_restored = true;
    frame();
    CHECK(menu.next_mode == MENU_MODE_LOAD_ROM);
    open_manual();
    is_restored = false;
    PRESS(back);
    now += LEAVING_MS + 1;
    frame();
    CHECK(menu.next_mode == MENU_MODE_LOAD_ROM);
    is_restored = true;

    // The number is alone on the page after turning, and A reads to the last page.
    open_manual();
    frame();
    PRESS(go_right);
    CHECK(place.sheet == 1);
    for (int i = 0; i < 40; i++) {
        PRESS(enter);
        for (int j = 0; j < 20; j++) {
            frame();
        }
    }
    CHECK(place.sheet == 2 && place.page == 1 && at_end && errors == 0);

    // Without an Expansion Pak there can be room for any page, only for whole sheets, or for nothing.
    has_expansion = false;
    for (int bands = 6; bands <= 9; bands++) {
        lines_free = bands * BLOCK_IMAGE_SIZE;
        open_manual();
        CHECK((errors == 1) == (bands == 6));
        errors = 0;
        if (bands == 6) {
            continue;
        }
        frame();
        PRESS(options);
        CHECK(place.zoom == (bands == 7 ? ZOOM_SHEET : ZOOM_PAGE));
        if (bands > 7) {
            PRESS(back);
        }
        for (int i = 0; i < 4; i++) {
            PRESS(enter);
        }
        CHECK(bands != 7 || (place.sheet == 2 && place.zoom == ZOOM_SHEET && at_end));
        CHECK(errors == 0);
    }
    path_free(menu.manual.path);
    return 0;
}
