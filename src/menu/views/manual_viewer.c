/**
 * @file manual_viewer.c
 * @brief Shows a scanned manual
 * @ingroup view
 *
 * A sheet is shown as a whole first. A reads it: each press shows the next part, down the page and on to the next one.
 */

#include <math.h>
#include <string.h>

#include "views.h"
#include "../look.h"
#include "../manual_cache.h"
#include "../manual_file.h"
#include "../manual_pages.h"
#include "../sound.h"
#include "../ui_components/constants.h"
#include "utils/utils.h"

#define SPREAD              (1.15f)     // An old picture that is wider than this has two pages
#define MARGIN              (0.02f)     // What to leave out at the sides of a page in an old picture
#define LARGE               (1.5f)      // The higher zoom level
#define READ_STEP           (0.85f)     // Of the screen, so that some lines stay on it
#define LINE_STEP           (16.0f)
#define FAST_STEP           (40.0f)
#define JUMP_SHEETS         (5)
#define TURN_MS             (120)       // While the direction is held
#define HINTS_MS            (3000)
#define NUMBER_MS           (1200)
#define LOADER_AFTER_MS     (300)       // Most pages are there sooner
#define HINTS_Y             (LAYOUT_ACTIONS_SEPARATOR_Y + 6)
#define QUARTER             (MANUAL_BLOCK / 2)
#define BLOCK_PITCH         (MANUAL_BLOCK / 2)      // Bytes per line of a block in the texture memory
#define OLD_COLUMNS         (120)       // With a neighbor pixel for scaling, 16 lines of these fill the texture memory
#define OLD_LINES           (15)
#define BANDS_ON_SCREEN_MAX (40)

typedef enum { ZOOM_SHEET, ZOOM_PAGE, ZOOM_LARGE } zoom_t;

/** What a place in the manual looks like. */
typedef struct {
    int sheet;
    manual_part_t part;
    const manual_picture_t *picture;
    float x, y, width, height;      // In the picture
    float scale;
    float screen_x, screen_y;
} view_t;

static struct {
    int sheet;
    int page;               // Of the sheet, 0 or 1
    zoom_t zoom;
    float x, y;             // From the corner of the page, in pixels of the picture
    float target_x, target_y;
} place;

static view_t shown;        // Stays on the screen until the next one is loaded
static bool is_shown;       // `shown` is where the reader is
static bool unreadable;
static manual_cache_state_t cache_state;
static bool at_end;
static uint64_t hints_until_ms;     // They cover a part of the page
static uint64_t number_until_ms;
static uint64_t turned_ms;

static int get_page_count (int sheet) {
    const manual_picture_t *picture = manual_file_get(sheet, manual_file_is_old() ? MANUAL_SHEET : MANUAL_PAGE_RIGHT);
    if (!picture) {
        return 1;
    }
    return manual_file_is_old() ? (picture->width > picture->height * SPREAD ? 2 : 1) : (picture->width > 0 ? 2 : 1);
}

/** The part of the picture with a page. Returns NULL if it can't be read. */
static const manual_picture_t *get_page (int sheet, int page, manual_part_t *part, float *x, float *y, float *width, float *height) {
    *part = page == 0 ? MANUAL_PAGE : MANUAL_PAGE_RIGHT;
    const manual_picture_t *picture = manual_file_get(sheet, *part);
    if (!picture) {
        return NULL;
    }
    *x = *y = 0;
    *width = picture->width;
    *height = picture->height;
    if (manual_file_is_old()) {
        *width /= get_page_count(sheet);
        float margin = *width * MARGIN;
        *x = (page * *width) + margin;
        *y = margin;
        *width -= 2 * margin;
        *height -= 2 * margin;
    }
    return picture;
}

static bool get_view (view_t *view) {
    float x = 0, y = 0, width, height;
    *view = (view_t) { .sheet = place.sheet, .part = MANUAL_SHEET };
    if (place.zoom == ZOOM_SHEET) {
        view->picture = manual_file_get(place.sheet, MANUAL_SHEET);
        if (!view->picture) {
            return false;
        }
        width = view->picture->width;
        height = view->picture->height;
        view->scale = MIN(VISIBLE_AREA_WIDTH / width, VISIBLE_AREA_HEIGHT / height);
    } else {
        view->picture = get_page(place.sheet, place.page, &view->part, &x, &y, &width, &height);
        if (!view->picture) {
            return false;
        }
        // A page that is as wide as the screen isn't scaled, and as sharp as it gets.
        view->scale = (VISIBLE_AREA_WIDTH / width) * (place.zoom == ZOOM_LARGE ? LARGE : 1);
    }
    view->width = MIN(width, VISIBLE_AREA_WIDTH / view->scale);
    view->height = MIN(height, VISIBLE_AREA_HEIGHT / view->scale);
    if (place.zoom == ZOOM_SHEET) {
        place.x = place.y = place.target_x = place.target_y = 0;
    }
    place.target_x = MAX(0, MIN(place.target_x, width - view->width));
    place.target_y = MAX(0, MIN(place.target_y, height - view->height));
    place.x = MAX(0, MIN(place.x, width - view->width));
    place.y = MAX(0, MIN(place.y, height - view->height));
    view->x = x + place.x;
    view->y = y + place.y;
    if (view->scale == 1.0f) {
        view->x = roundf(view->x);
        view->y = roundf(view->y);
    }
    view->screen_x = floorf(VISIBLE_AREA_X0 + ((VISIBLE_AREA_WIDTH - (view->width * view->scale)) / 2));
    view->screen_y = floorf(VISIBLE_AREA_Y0 + ((VISIBLE_AREA_HEIGHT - (view->height * view->scale)) / 2));
    return true;
}

static void show_hints (void) {
    hints_until_ms = get_ticks_ms() + HINTS_MS;
}

static bool go_to (int sheet, int page) {
    sheet = MAX(0, MIN(sheet, manual_file_count() - 1));
    if (sheet == place.sheet && page == place.page) {
        return false;
    }
    place.sheet = sheet;
    place.page = page;
    place.x = place.y = place.target_x = place.target_y = 0;
    turned_ms = get_ticks_ms();
    number_until_ms = turned_ms + NUMBER_MS;
    hints_until_ms = 0;     // Start shows them again
    at_end = false;
    manual_cache_retry();
    cache_state = MANUAL_CACHE_OK;
    return true;
}

/** Go to the next or previous page while reading, otherwise by whole sheets. */
static bool turn (int direction) {
    int page = place.page + direction;
    if (place.zoom == ZOOM_SHEET) {
        return go_to(place.sheet + direction, 0);
    }
    if (page >= 0 && page < get_page_count(place.sheet)) {
        return go_to(place.sheet, page);
    }
    int sheet = place.sheet + direction;
    if (sheet < 0 || sheet >= manual_file_count()) {
        return false;
    }
    return go_to(sheet, direction > 0 ? 0 : get_page_count(sheet) - 1);
}

static void turn_with_sound (int direction) {
    if (turn(direction)) {
        sound_play_effect(SFX_CURSOR);
    } else if (direction > 0) {
        at_end = true;
        number_until_ms = get_ticks_ms() + NUMBER_MS;
    }
}

static void set_zoom (zoom_t zoom) {
    if (zoom > ZOOM_LARGE || zoom == place.zoom) {
        return;
    }
    if (zoom == ZOOM_SHEET) {
        place.page = 0;
    }
    if (place.zoom != ZOOM_SHEET) {
        // Keep the middle of the screen
        float larger = zoom > place.zoom ? 1 - (1 / LARGE) : 1 - LARGE;
        place.target_x = place.x = place.x + (shown.width * larger / 2);
        place.target_y = place.y = place.y + (shown.height * larger / 2);
    }
    place.zoom = zoom;
    show_hints();
    sound_play_effect(SFX_SETTING);
}

/** The next part in the order one reads: down, with the higher zoom level then the right side, then the next page. */
static void read_on (void) {
    if (unreadable) {
        manual_cache_retry();
        cache_state = MANUAL_CACHE_OK;
        turned_ms = get_ticks_ms();
        return;
    }
    if (place.zoom == ZOOM_SHEET) {
        // The first sheet is often the cover, with the back of it on the left.
        place.page = place.sheet == 0 ? get_page_count(0) - 1 : 0;
        set_zoom(ZOOM_PAGE);
        return;
    }
    hints_until_ms = 0;
    if (!is_shown) {
        return;
    }
    float x, y, width, height;
    manual_part_t part;
    if (!get_page(place.sheet, place.page, &part, &x, &y, &width, &height)) {
        turn_with_sound(1);
        return;
    }
    float last_x = width - shown.width, last_y = height - shown.height;
    if (place.target_y < last_y - 1) {
        float step = shown.height * READ_STEP;
        place.target_y += place.target_y + (step * 1.25f) >= last_y ? last_y - place.target_y : step;
    } else if (place.target_x < last_x - 1) {
        place.target_x = last_x;
        place.target_y = 0;
    } else {
        turn_with_sound(1);
        return;
    }
    sound_play_effect(SFX_CURSOR);
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        if (place.zoom != ZOOM_SHEET) {
            set_zoom(ZOOM_SHEET);
            return;
        }
        sound_play_effect(SFX_EXIT);
        manual_pages_set(path_get(menu->manual.path), place.sheet);
        menu->next_mode = menu->manual.return_mode;
    } else if (menu->actions.settings) {
        if (get_ticks_ms() < hints_until_ms) {
            hints_until_ms = 0;
        } else {
            show_hints();
        }
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.options) {
        set_zoom(place.zoom + 1);
    } else if (menu->actions.lz_context && place.zoom != ZOOM_SHEET) {
        set_zoom(place.zoom - 1);
    } else if (menu->actions.enter) {
        read_on();
    } else {
        int right = menu->actions.go_right - menu->actions.go_left;
        int down = menu->actions.go_down - menu->actions.go_up;
        bool turns = place.zoom != ZOOM_LARGE || menu->actions.go_fast;
        if (right && turns) {
            // Held down, the pages wait for each other.
            if (!menu->actions.repeated || (is_shown && get_ticks_ms() - turned_ms >= TURN_MS)) {
                turn_with_sound(right);
            }
        } else if (down && place.zoom == ZOOM_SHEET) {
            if (menu->actions.go_fast && !menu->actions.repeated && go_to(place.sheet + (down * JUMP_SHEETS), 0)) {
                sound_play_effect(SFX_CURSOR);
            }
        } else if (is_shown && (right || down)) {
            float step = (menu->actions.go_fast ? FAST_STEP : LINE_STEP) / shown.scale;
            place.target_x += right * step;
            place.target_y += down * step;
        }
    }
}

static float glide (float from, float to) {
    float distance = to - from;
    return fabsf(distance) < 1 ? to : from + (distance * 0.3f);
}

static bool want_view (const view_t *view, manual_want_t want) {
    return manual_cache_want(view->sheet, view->part, view->y, view->y + view->height, want);
}

static void want_picture (int sheet, manual_part_t part) {
    const manual_picture_t *picture = sheet >= 0 && sheet < manual_file_count() ? manual_file_get(sheet, part) : NULL;
    if (picture && picture->width > 0) {
        manual_cache_want(sheet, part, 0, picture->height - 1, MANUAL_LATER);
    }
}

/** What the reader most likely needs next. */
static void want_later (void) {
    int sheet = place.sheet;
    if (place.zoom == ZOOM_SHEET) {
        want_picture(sheet + 1, MANUAL_SHEET);
        want_picture(sheet, MANUAL_PAGE);
        want_picture(sheet - 1, MANUAL_SHEET);
        want_picture(sheet, MANUAL_PAGE_RIGHT);
    } else {
        bool is_last = place.page + 1 >= get_page_count(sheet);
        want_picture(sheet, place.page == 0 ? MANUAL_PAGE : MANUAL_PAGE_RIGHT);
        want_picture(is_last ? sheet + 1 : sheet, is_last ? MANUAL_PAGE : MANUAL_PAGE_RIGHT);
        want_picture(sheet, MANUAL_SHEET);
    }
}

static void update (menu_t *menu) {
#ifdef FEATURE_PERF_TRACE
    static uint64_t traced_ms;
#endif
    place.x = glide(place.x, place.target_x);
    place.y = glide(place.y, place.target_y);

    manual_cache_begin();
    view_t view;
    is_shown = false;
    unreadable = !get_view(&view);
    if (!unreadable) {
        bool complete = want_view(&view, MANUAL_NEEDED);
        // The same picture only moves. What is missing without an Expansion Pak follows soon.
        bool same = shown.picture && shown.sheet == view.sheet && shown.part == view.part && shown.scale == view.scale;
        if (complete || same) {
#ifdef FEATURE_PERF_TRACE
            if (complete && traced_ms != turned_ms) {
                debugf("MANUAL sheet %d page %d after %d ms\n", view.sheet, (int)view.part, (int)(get_ticks_ms() - turned_ms));
                traced_ms = turned_ms;
            }
#endif
            shown = view;
            is_shown = true;
        } else if (shown.picture) {
            want_view(&shown, MANUAL_KEEP);
        }
        if (complete) {
            want_later();
        }
    }
    unreadable = unreadable || cache_state == MANUAL_CACHE_UNREADABLE;
    if (cache_state == MANUAL_CACHE_NO_MEMORY) {
        menu_show_error(menu, is_memory_expanded() ? "There is not enough memory for this page.\n\nRestart the console and try again." : "This page needs the Expansion Pak.");
    }
}

void view_manual_viewer_poll (menu_t *menu) {
    if (menu->mode == MENU_MODE_MANUAL_VIEWER && menu->next_mode == MENU_MODE_MANUAL_VIEWER) {
        cache_state = manual_cache_poll();
    }
}

typedef struct {
    view_t view;
    int picture_width, picture_height, band_height;
    bool old;
    int first_band;
    void *bands[BANDS_ON_SCREEN_MAX];
    uint32_t serials;       // The same memory can get other pixels
} drawing_t;

typedef struct { float x0, y0, x1, y1; } area_f_t;

/** Where a part of the picture is on the screen. */
static area_f_t get_screen_area (const view_t *view, float x0, float y0, float x1, float y1) {
    return (area_f_t) {
        view->screen_x + ((x0 - view->x) * view->scale), view->screen_y + ((y0 - view->y) * view->scale),
        view->screen_x + ((x1 - view->x) * view->scale), view->screen_y + ((y1 - view->y) * view->scale),
    };
}

/** Draw a strip of blocks with 16 colors for each quarter. */
static void draw_strip (const drawing_t *it, const uint8_t *strip, int strip_y) {
    const view_t *view = &it->view;
    const uint16_t *palettes = (const uint16_t *)strip;
    const uint8_t *pixels = strip + MANUAL_PALETTE_BYTES(it->picture_width);
    float x_end = view->x + view->width, y_end = view->y + view->height;
    for (int block = (int)view->x / MANUAL_BLOCK; block * MANUAL_BLOCK < x_end; block++) {
        int block_x = block * MANUAL_BLOCK;
        rdpq_tex_upload_tlut((uint16_t *)&palettes[block * MANUAL_BLOCK_COLORS], 0, MANUAL_BLOCK_COLORS);
        rdpq_set_texture_image_raw(0, PhysicalAddr(pixels), FMT_CI8, it->picture_width / 2, MANUAL_BLOCK);
        rdpq_load_tile(TILE4, block_x / 2, 0, MIN(block_x + MANUAL_BLOCK, it->picture_width) / 2, MANUAL_BLOCK);
        for (int i = 0; i < 4; i++) {
            int x = block_x + (i % 2 * QUARTER), y = strip_y + (i / 2 * QUARTER);
            float x0 = MAX(x, view->x), y0 = MAX(y, view->y);
            float x1 = MIN(x + QUARTER, x_end), y1 = MIN(y + QUARTER, y_end);
            if (x0 < x1 && y0 < y1) {
                area_f_t to = get_screen_area(view, x0, y0, x1, y1);
                rdpq_texture_rectangle_scaled(TILE0 + i, to.x0, to.y0, to.x1, to.y1, x0 - x, y0 - y, x1 - x, y1 - y);
            }
        }
    }
}

static void draw_strips (const drawing_t *it) {
    rdpq_mode_tlut(TLUT_RGBA16);
    for (int i = 0; i < 4; i++) {
        int address = (i % 2 * QUARTER / 2) + (i / 2 * QUARTER * BLOCK_PITCH);
        rdpq_set_tile(TILE0 + i, FMT_CI4, address, BLOCK_PITCH, &(rdpq_tileparms_t) { .palette = i });
        rdpq_set_tile_size(TILE0 + i, 0, 0, QUARTER, QUARTER);
    }
    rdpq_set_tile(TILE4, FMT_CI8, 0, BLOCK_PITCH, NULL);
    int strip_bytes = MANUAL_PALETTE_BYTES(it->picture_width) + (it->picture_width / 2 * MANUAL_BLOCK);
    float y_end = it->view.y + it->view.height;
    for (int y = (int)it->view.y / MANUAL_BLOCK * MANUAL_BLOCK; y < y_end; y += MANUAL_BLOCK) {
        const uint8_t *band = it->bands[(y / it->band_height) - it->first_band];
        if (band) {
            draw_strip(it, band + (y % it->band_height / MANUAL_BLOCK * strip_bytes), y);
        }
    }
}

/** Draw a picture of an older manual, in blocks that are as wide as the texture memory allows. */
static void draw_old (const drawing_t *it, bool scaled) {
    const view_t *view = &it->view;
    float x_end = view->x + view->width, y_end = view->y + view->height;
    for (int i = 0; i < BANDS_ON_SCREEN_MAX && (it->first_band + i) * it->band_height < y_end; i++) {
        if (!it->bands[i]) {
            continue;
        }
        int band_y = (it->first_band + i) * it->band_height;
        int lines = MIN(it->band_height, it->picture_height - band_y);
        surface_t band = surface_make(it->bands[i], FMT_RGBA16, it->picture_width, lines, it->picture_width * sizeof(uint16_t));
        float last = MIN(y_end, band_y + lines);
        for (float y0 = MAX(view->y, band_y), y1; y0 < last; y0 = y1) {
            y1 = MIN(last, floorf(y0) + OLD_LINES);
            for (float x0 = view->x, x1; x0 < x_end; x0 = x1) {
                x1 = MIN(x_end, floorf(x0) + OLD_COLUMNS);
                // Scaled pixels are mixed with their neighbors, so those are loaded too.
                rdpq_tex_upload_sub(TILE0, &band, NULL, (int)x0, (int)y0 - band_y,
                    MIN((int)ceilf(x1) + scaled, band.width), MIN((int)ceilf(y1) + scaled - band_y, lines));
                area_f_t to = get_screen_area(view, x0, y0, x1, y1);
                rdpq_texture_rectangle_scaled(TILE0, to.x0, to.y0, to.x1, to.y1, x0, y0 - band_y, x1, y1 - band_y);
            }
        }
    }
}

static void draw_view (const void *arg, const area_t *part) {
    drawing_t it = *(const drawing_t *)arg;
    view_t *view = &it.view;
    bool scaled = view->scale != 1.0f;
    // Copy mode can't scale
    if (scaled) {
        rdpq_set_mode_standard();
        rdpq_mode_filter(FILTER_BILINEAR);
    } else {
        // The RDP of a console hangs when the scissor cuts the left side of something in copy mode.
        view->x += part->x0 - view->screen_x;
        view->y += part->y0 - view->screen_y;
        view->screen_x = part->x0;
        view->screen_y = part->y0;
        view->width = part->x1 - part->x0;
        view->height = part->y1 - part->y0;
        canvas_set_copy_mode(part, false);
    }
    if (it.old) {
        draw_old(&it, scaled);
    } else {
        draw_strips(&it);
    }
}

static void draw_page (void) {
    drawing_t drawing;
    memset(&drawing, 0, sizeof(drawing));       // The canvas compares all of it
    const manual_picture_t *picture = shown.picture;
    drawing.view = shown;
    drawing.old = manual_file_is_old();
    drawing.picture_width = picture->width;
    drawing.picture_height = picture->height;
    drawing.band_height = manual_cache_band_height(picture);
    drawing.first_band = (int)shown.y / drawing.band_height;
    for (int i = 0; i < BANDS_ON_SCREEN_MAX; i++) {
        uint32_t serial = 0;
        if ((drawing.first_band + i) * drawing.band_height < shown.y + shown.height) {
            drawing.bands[i] = manual_cache_get(shown.sheet, shown.part, drawing.first_band + i, &serial);
        }
        drawing.serials = (drawing.serials * 31) + serial;
    }
    area_t area = {
        shown.screen_x, shown.screen_y,
        ceilf(shown.screen_x + (shown.width * shown.scale)), ceilf(shown.screen_y + (shown.height * shown.scale)),
    };
    canvas_custom(area, draw_view, &drawing, sizeof(drawing));
}

static void draw_hints (void) {
    static const char *const sides[] = { "left", "right" };
    bool two = place.zoom != ZOOM_SHEET && get_page_count(place.sheet) == 2;
    ui_components_box_draw(VISIBLE_AREA_X0, HINTS_Y, VISIBLE_AREA_X1, VISIBLE_AREA_Y1, RGBA32(0x00, 0x00, 0x00, 0xFF));
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        "Page %d of %d%s%s\n"
        "B: %s",
        place.sheet + 1, manual_file_count(), two ? ", " : "", two ? sides[place.page] : "",
        place.zoom == ZOOM_SHEET ? "Close" : "Whole page"
    );
    static const char *const actions[] = {
        [ZOOM_SHEET] = "◀ ▶: Turn | A: Read\nC ▲ ▼: 5 pages",
        [ZOOM_PAGE] = "A: Read on | ◀ ▶: Turn\n▲ ▼: Move | R: Larger",
        [ZOOM_LARGE] = "A: Read on | C ◀ ▶: Turn\nStick: Move | L: Smaller",
    };
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "%s", actions[place.zoom]);
}

/** Just the page number, for a moment after turning. */
static void draw_number (void) {
    char text[32];
    if (at_end) {
        snprintf(text, sizeof(text), "The last page");
    } else {
        snprintf(text, sizeof(text), "%d of %d", place.sheet + 1, manual_file_count());
    }
    int width = (strlen(text) * 9) + 16;
    int x = VISIBLE_AREA_X1 - width, y = VISIBLE_AREA_Y1 - 24;
    canvas_fill(x, y, VISIBLE_AREA_X1, VISIBLE_AREA_Y1, RGBA32(0x00, 0x00, 0x00, 0xFF));
    canvas_line(STL_DEFAULT, ALIGN_CENTER, x, y + 17, width, text, NULL);
}

static void draw (menu_t *menu, surface_t *display) {
    canvas_begin(display);
    canvas_fill(0, 0, display->width, display->height, RGBA32(0x00, 0x00, 0x00, 0xFF));

    if (shown.picture && !unreadable) {
        draw_page();
    }
    if (unreadable) {
        ui_components_messagebox_draw("This page can't be read.\n\nA: Try again   ◀ ▶: Other pages   B: Back");
    } else if (!is_shown && get_ticks_ms() - turned_ms > LOADER_AFTER_MS) {
        ui_components_loader_draw(0.0f, "Loading...");
    }

    if (get_ticks_ms() < hints_until_ms) {
        draw_hints();
    } else if (get_ticks_ms() < number_until_ms) {
        draw_number();
    }
    canvas_show();
}

static void deinit (void) {
    manual_cache_clear();
    manual_file_close();
    look_made_room();
}

void view_manual_viewer_open (menu_t *menu, path_t *path) {
    path_free(menu->manual.path);
    menu->manual.path = path;
    menu->manual.return_mode = menu->mode;
    menu->next_mode = MENU_MODE_MANUAL_VIEWER;
    sound_play_effect(SFX_ENTER);
}

void view_manual_viewer_init (menu_t *menu) {
    memset(&place, 0, sizeof(place));
    memset(&shown, 0, sizeof(shown));
    is_shown = false;
    unreadable = false;
    cache_state = MANUAL_CACHE_OK;
    at_end = false;
    number_until_ms = 0;
    turned_ms = get_ticks_ms();
    show_hints();

    const char *path = menu->manual.path ? path_get(menu->manual.path) : NULL;
    if (!path || !manual_file_open(path)) {
        menu_show_error(menu, "This manual can't be read.\n\nCopy it to the SD card again.");
        return;
    }
    if (!is_memory_expanded() && manual_file_is_old()) {
        deinit();
        menu_show_error(menu, "This manual needs the Expansion Pak.");
        return;
    }
    place.sheet = MAX(0, MIN(manual_pages_get(path, manual_file_start()), manual_file_count() - 1));
}

void view_manual_viewer_display (menu_t *menu, surface_t *display) {
    process(menu);
    if (menu->next_mode == MENU_MODE_MANUAL_VIEWER) {
        update(menu);
    }
    draw(menu, display);

    if (menu->next_mode != MENU_MODE_MANUAL_VIEWER) {
        deinit();
    }
}
