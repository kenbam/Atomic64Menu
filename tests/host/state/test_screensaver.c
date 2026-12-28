#include <stdint.h>

#include "host.h"
#include "libdragon.h"

/* When the screensaver starts. The screensavers themselves do nothing here. */
#define ACTIONS_H__
#define CANVAS_H__
#define CLOSE_VIEW_H__
#define LOOK_H__
#define MENU_FILES_H__
#define MENU_H__
#define MENU_SCREENSAVER_ATTRACT_H__
#define MENU_SCREENSAVER_DVD_H__
#define MENU_SCREENSAVER_GRADIENT_H__
#define MENU_SCREENSAVER_MYSTIFY_H__
#define MENU_SCREENSAVER_PIPES_H__
#define MENU_STATE_H__
#define PAD_H__
#define RANDOM_SEED_H__
#define VIEWS_H__

typedef enum {
    MENU_MODE_NONE, MENU_MODE_STARTUP, MENU_MODE_BROWSER, MENU_MODE_TEXT_VIEWER, MENU_MODE_LOAD_ROM, MENU_MODE_BOOT,
    MENU_MODE_FAULT, MENU_MODE_MANUAL_VIEWER, MENU_MODE_SUSPENDED
} menu_mode_t;
typedef enum {
    SCREENSAVER_STYLE_DVD, SCREENSAVER_STYLE_PIPES, SCREENSAVER_STYLE_GRADIENT, SCREENSAVER_STYLE_ATTRACT,
    SCREENSAVER_STYLE_MYSTIFY, SCREENSAVER_STYLE_RANDOM
} screensaver_style_t;
typedef struct {
    menu_mode_t mode, next_mode;
    bool safe_start;
    struct { int screensaver_wait_seconds; screensaver_style_t screensaver_style; } settings;
    struct { bool enter, go_left, go_right; } actions;
} menu_t;
typedef struct { int total, used, free; } heap_stats_t;

static bool is_pressed, stick_moves, is_close;
static bool actions_any (const menu_t *menu) { return is_pressed; }
static bool pad_stick_moved (void) { return stick_moves; }
static bool close_view_is_wanted (void) { return is_close; }

bool is_memory_expanded (void) { return true; }
static void sys_get_heap_stats (heap_stats_t *heap) { heap->free = 4 * 1024 * 1024; }
static uint32_t random_seed (void) { return 0; }
uint64_t get_ticks_us (void) { return 0; }
static bool canvas_has_background (void) { return true; }
static bool look_has_made_room (void) { return false; }
static bool look_make_room (void) { return true; }
static void look_made_room (void) { }
static bool menu_files_are_there (void) { return true; }
static bool menu_is_tab (menu_mode_t mode) { return mode == MENU_MODE_BROWSER; }
static void view_load_rom_stop_clip (void) { }
static float display_get_refresh_rate (void) { return 60.0f; }

static bool screensaver_attract_start (menu_t *menu) { return true; }
static void screensaver_attract_stop (void) { }
static void screensaver_attract_draw (menu_t *menu, surface_t *display, float dt, bool can_open) { }
static void screensaver_attract_next (void) { }
static bool screensaver_attract_open (menu_t *menu) { return true; }
static void screensaver_dvd_logo_try_load (menu_t *menu) { }
static void screensaver_dvd_logo_reload (menu_t *menu) { }
static void screensaver_dvd_start (const menu_t *menu) { }
static void screensaver_dvd_draw (surface_t *display, float dt) { }
static void screensaver_dvd_deinit (void) { }
static bool screensaver_gradient_start (void) { return true; }
static void screensaver_gradient_stop (void) { }
static void screensaver_gradient_draw (surface_t *display, float dt) { }
static void screensaver_mystify_start (void) { }
static void screensaver_mystify_draw (surface_t *display, float dt) { }
static bool screensaver_pipes_start (void) { return true; }
static void screensaver_pipes_stop (void) { }
static void screensaver_pipes_draw (surface_t *display, float dt) { }

#include "menu/screensaver.c"

uint32_t ui_clock_elapsed (void) { return UI_CLOCK_RATE; }

static menu_t menu = { .mode = MENU_MODE_LOAD_ROM, .next_mode = MENU_MODE_LOAD_ROM, .settings.screensaver_wait_seconds = 60 };

/** Each call of the screensaver is one second here. Returns the seconds until it starts, or the limit. */
static int wait_for_it (int limit) {
    for (int i = 1; i <= limit; i++) {
        screensaver_update_state(&menu);
        if (screensaver_is_active()) {
            return i;
        }
    }
    return limit;
}

static void press (void) {
    is_pressed = true;
    screensaver_update_state(&menu);
    is_pressed = false;
    CHECK(!screensaver_is_active());
}

int main (void) {
    CHECK(wait_for_it(1000) == 60);
    // A stick that moves a little doesn't end it, a press does.
    stick_moves = true;
    screensaver_update_state(&menu);
    CHECK(screensaver_is_active());
    press();

    // Somebody turns the box slowly.
    CHECK(wait_for_it(1000) == 1000);
    stick_moves = false;
    CHECK(wait_for_it(1000) == 60);
    press();

    // Somebody reads the back of a box, a manual or a text.
    is_close = true;
    CHECK(wait_for_it(1000) == 300);
    press();
    menu.settings.screensaver_wait_seconds = 600;
    CHECK(wait_for_it(1000) == 600);
    press();
    menu.settings.screensaver_wait_seconds = 60;
    is_close = false;
    menu.mode = menu.next_mode = MENU_MODE_MANUAL_VIEWER;
    CHECK(wait_for_it(1000) == 300);
    press();
    menu.mode = menu.next_mode = MENU_MODE_TEXT_VIEWER;
    CHECK(wait_for_it(1000) == 300);
    press();
    menu.mode = menu.next_mode = MENU_MODE_BROWSER;
    CHECK(wait_for_it(1000) == 60);
    screensaver_deinit();
    return 0;
}
