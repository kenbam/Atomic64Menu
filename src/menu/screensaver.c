#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

#include <libdragon.h>

#include "actions.h"
#include "canvas.h"
#include "close_view.h"
#include "look.h"
#include "menu.h"
#include "menu_files.h"
#include "pad.h"
#include "screensaver.h"
#include "screensaver_attract.h"
#include "screensaver_dvd.h"
#include "screensaver_gradient.h"
#include "screensaver_mystify.h"
#include "screensaver_pipes.h"
#include "screensaver_random.h"
#include "ui_clock.h"
#include "utils/random_seed.h"
#include "views/views.h"

#define RANDOM_SECONDS      (240.0f)    /**< Until the random screensaver becomes another one */
#define LONGEST_STEP_US     (100000)
#define READING_SECONDS     (300)
#define MEMORY_RESERVE      (128 * 1024)

static struct {
    bool active;
    uint32_t idle_ticks;
    screensaver_style_t style;
    float style_seconds;
    uint64_t clock_us;                  // Up to where the animation is
    bool room_is_ours;                  // Nobody else had made room in the memory
} screensaver;

bool screensaver_is_available(screensaver_style_t style) {
    return is_memory_expanded() || (style != SCREENSAVER_STYLE_PIPES && style != SCREENSAVER_STYLE_ATTRACT);
}

static screensaver_style_t pick_random_style(void) {
    static const screensaver_style_t styles[] = {
        SCREENSAVER_STYLE_DVD,
        SCREENSAVER_STYLE_PIPES,
        SCREENSAVER_STYLE_GRADIENT,
        SCREENSAVER_STYLE_ATTRACT,
        SCREENSAVER_STYLE_MYSTIFY,
    };
    static screensaver_style_t last = SCREENSAVER_STYLE_RANDOM;
    screensaver_style_t style;
    do {
        style = styles[random_int(sizeof(styles) / sizeof(styles[0]))];
    } while (style == last || !screensaver_is_available(style));
    return last = style;
}

static bool can_start_in(menu_mode_t mode) {
    return mode != MENU_MODE_NONE && mode != MENU_MODE_STARTUP && mode != MENU_MODE_SUSPENDED && mode != MENU_MODE_BOOT && mode != MENU_MODE_FAULT;
}

static uint32_t get_wait_seconds(const menu_t *menu) {
    // People read there without pressing anything.
    bool reads = menu->mode == MENU_MODE_MANUAL_VIEWER || menu->mode == MENU_MODE_TEXT_VIEWER || close_view_is_wanted();
    int seconds = menu->settings.screensaver_wait_seconds;
    return reads && seconds < READING_SECONDS ? READING_SECONDS : seconds;
}

void screensaver_keep_awake(void) {
    screensaver.idle_ticks = 0;
}

static void screensaver_stop(void) {
    if (screensaver.style == SCREENSAVER_STYLE_ATTRACT) {
        screensaver_attract_stop();
    } else if (screensaver.style == SCREENSAVER_STYLE_PIPES) {
        screensaver_pipes_stop();
    } else if (screensaver.style == SCREENSAVER_STYLE_GRADIENT) {
        screensaver_gradient_stop();
    } else if (screensaver.style == SCREENSAVER_STYLE_DVD && !is_memory_expanded()) {
        screensaver_dvd_deinit();
    }
}

static void screensaver_reset(void) {
    screensaver.idle_ticks = 0;
    if (screensaver.active) {
        screensaver.active = false;
        screensaver_stop();
        if (screensaver.room_is_ours) {
            look_made_room();
        }
    }
}

/** A screen can hold much memory, like the 3D box, and it stays while the screensaver runs. */
static bool has_memory_for(screensaver_style_t style) {
    // 3D Pipes borrows the background for its 600 KB of depth.
    int needed = style == SCREENSAVER_STYLE_PIPES ? (canvas_has_background() ? 86 : 700) * 1024
        : style == SCREENSAVER_STYLE_ATTRACT ? 256 * 1024
        : style == SCREENSAVER_STYLE_GRADIENT ? 16 * 1024 : 0;
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    return needed == 0 || heap.free >= needed + MEMORY_RESERVE;
}

static bool try_to_start(menu_t *menu, screensaver_style_t style) {
    if (!has_memory_for(style)) {
        return false;
    }
    switch (style) {
        case SCREENSAVER_STYLE_PIPES: return screensaver_pipes_start();
        case SCREENSAVER_STYLE_GRADIENT: return screensaver_gradient_start();
        case SCREENSAVER_STYLE_ATTRACT: return screensaver_attract_start(menu);
        case SCREENSAVER_STYLE_MYSTIFY: screensaver_mystify_start(); return true;
        default:
            screensaver_dvd_start(menu);
            if (!is_memory_expanded()) {
                screensaver_dvd_logo_reload(menu);      // It takes at least 34 KB, so it is not there before
            }
            return true;
    }
}

static void screensaver_start(menu_t *menu) {
    srand(random_seed());
    if (menu->mode == MENU_MODE_LOAD_ROM) {
        view_load_rom_stop_clip();      // Attract Mode plays clips too
    }
    screensaver.style = menu->safe_start ? SCREENSAVER_STYLE_DVD : menu->settings.screensaver_style;
    if (screensaver.style == SCREENSAVER_STYLE_RANDOM) {
        screensaver.style = pick_random_style();
    }
    if (!screensaver.active) {
        screensaver.room_is_ours = !look_has_made_room();
    }
    while (!try_to_start(menu, screensaver.style)) {
        // Attract Mode also fails without games, and the pictures of a look only come back from the files of the menu.
        bool needs_memory = !has_memory_for(screensaver.style) || screensaver.style != SCREENSAVER_STYLE_ATTRACT;
        if (!needs_memory || !screensaver_is_available(screensaver.style) || !menu_files_are_there() || !look_make_room()) {
            screensaver.style = SCREENSAVER_STYLE_DVD;
        }
    }
    screensaver.style_seconds = 0.0f;
    screensaver.clock_us = get_ticks_us();
    screensaver.active = true;
}

static bool is_logo_wanted(void) {
    return is_memory_expanded() || (screensaver.active && screensaver.style == SCREENSAVER_STYLE_DVD);
}

void screensaver_logo_try_load(menu_t *menu) {
    if (is_logo_wanted()) {
        screensaver_dvd_logo_try_load(menu);
    }
}

void screensaver_logo_reload(menu_t *menu) {
    if (is_logo_wanted()) {
        screensaver_dvd_logo_reload(menu);
    }
}

void screensaver_update_state(menu_t *menu) {
    if (!can_start_in(menu->mode) || (menu->next_mode != menu->mode)) {
        screensaver_reset();
        return;
    }

    if (screensaver.active && screensaver.style == SCREENSAVER_STYLE_ATTRACT && menu_is_tab(menu->mode)) {
        if (menu->actions.enter) {
            if (!screensaver_attract_open(menu)) {
                return;
            }
        } else if (menu->actions.go_left || menu->actions.go_right) {
            screensaver_attract_next();
            return;
        }
    }

    // Turning a box slowly is no action. Only a real press ends a screensaver.
    if (actions_any(menu) || (pad_stick_moved() && !screensaver.active)) {
        screensaver_reset();
        return;
    }

    if (!screensaver.active) {
        screensaver.idle_ticks += ui_clock_elapsed();
        if (screensaver.idle_ticks >= get_wait_seconds(menu) * UI_CLOCK_RATE) {
            screensaver_start(menu);
        }
    }
}

bool screensaver_is_active(void) {
    return screensaver.active;
}

/** Seconds since the last picture. Pictures stay for whole fields, so an even motion needs steps of whole fields too. */
static float screensaver_elapsed(void) {
    uint64_t now_us = get_ticks_us();
    int64_t passed_us = now_us - screensaver.clock_us;
    if (passed_us > LONGEST_STEP_US) {
        screensaver.clock_us = now_us;
        return LONGEST_STEP_US / 1000000.0f;
    }
    float field = 1.0f / display_get_refresh_rate();
    float step = fmaxf(1.0f, roundf((passed_us / 1000000.0f) / field)) * field;
    screensaver.clock_us += (int64_t)(step * 1000000.0f);
    return step;
}

void screensaver_draw(menu_t *menu, surface_t *display) {
    float dt = screensaver_elapsed();
    screensaver.style_seconds += dt;
    if (menu->settings.screensaver_style == SCREENSAVER_STYLE_RANDOM && screensaver.style_seconds > RANDOM_SECONDS) {
        screensaver_stop();
        screensaver_start(menu);
    }

    switch (screensaver.style) {
        case SCREENSAVER_STYLE_PIPES:
            screensaver_pipes_draw(display, dt);
            break;
        case SCREENSAVER_STYLE_MYSTIFY:
            screensaver_mystify_draw(display, dt);
            break;
        case SCREENSAVER_STYLE_GRADIENT:
            screensaver_gradient_draw(display, dt);
            break;
        case SCREENSAVER_STYLE_ATTRACT:
            screensaver_attract_draw(menu, display, dt, menu_is_tab(menu->mode));
            break;
        case SCREENSAVER_STYLE_DVD:
        default:
            screensaver_dvd_draw(display, dt);
            break;
    }
}

void screensaver_deinit(void) {
    screensaver_reset();
    screensaver_dvd_deinit();
}
