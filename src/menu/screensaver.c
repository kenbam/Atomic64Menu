#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

#include <libdragon.h>

#include "screensaver.h"
#include "screensaver_attract.h"
#include "screensaver_dvd.h"
#include "screensaver_gradient.h"
#include "screensaver_mystify.h"
#include "screensaver_pipes.h"
#include "screensaver_random.h"
#include "ui_clock.h"

#define RANDOM_SECONDS      (240.0f)    /**< Until the random screensaver becomes another one */
#define LONGEST_STEP_US     (100000)

static struct {
    bool active;
    uint32_t idle_ticks;
    screensaver_style_t style;
    float style_seconds;
    uint64_t clock_us;                  // Up to where the animation is
    screensaver_attract_state_t attract;
} screensaver;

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
    } while (style == last);
    return last = style;
}

static bool menu_has_any_input(menu_t *menu) {
    return menu->actions.go_up ||
        menu->actions.go_down ||
        menu->actions.go_left ||
        menu->actions.go_right ||
        menu->actions.go_fast ||
        menu->actions.enter ||
        menu->actions.back ||
        menu->actions.options ||
        menu->actions.settings ||
        menu->actions.lz_context;
}

static bool screensaver_mode_allowed(menu_mode_t mode) {
    switch (mode) {
        case MENU_MODE_BROWSER:
        case MENU_MODE_HISTORY:
        case MENU_MODE_FAVORITE:
        case MENU_MODE_PLAYTIME:
        case MENU_MODE_DISCOVER:
        case MENU_MODE_SETTINGS_EDITOR:
        case MENU_MODE_SYSTEM_INFO:
        case MENU_MODE_FLASHCART:
        case MENU_MODE_CREDITS:
        case MENU_MODE_CONTROLLER_PAK:
            return true;
        default:
            return false;
    }
}

static int screensaver_get_idle_seconds(const menu_t *menu) {
    if (!menu) {
        return 30;
    }
    int seconds = menu->settings.screensaver_wait_seconds;
    if (seconds < 5) {
        seconds = 5;
    } else if (seconds > 300) {
        seconds = 300;
    }
    return seconds;
}

static void screensaver_stop(void) {
    if (screensaver.style == SCREENSAVER_STYLE_ATTRACT) {
        screensaver_attract_reset(&screensaver.attract);
    } else if (screensaver.style == SCREENSAVER_STYLE_PIPES) {
        screensaver_pipes_stop();
    } else if (screensaver.style == SCREENSAVER_STYLE_GRADIENT) {
        screensaver_gradient_stop();
    }
}

static void screensaver_reset(void) {
    screensaver.idle_ticks = 0;
    if (screensaver.active) {
        screensaver.active = false;
        screensaver_stop();
    }
}

static void screensaver_start(menu_t *menu) {
    srand(get_ticks());
    screensaver.style = menu->settings.screensaver_style;
    if (screensaver.style == SCREENSAVER_STYLE_RANDOM) {
        screensaver.style = pick_random_style();
    }
    if ((screensaver.style == SCREENSAVER_STYLE_PIPES && !screensaver_pipes_start())
        || (screensaver.style == SCREENSAVER_STYLE_GRADIENT && !screensaver_gradient_start())) {
        screensaver.style = SCREENSAVER_STYLE_DVD;
    }
    switch (screensaver.style) {
        case SCREENSAVER_STYLE_PIPES:
        case SCREENSAVER_STYLE_GRADIENT:
            break;
        case SCREENSAVER_STYLE_ATTRACT:
            screensaver_attract_activate(menu, &screensaver.attract);
            break;
        case SCREENSAVER_STYLE_MYSTIFY:
            screensaver_mystify_start();
            break;
        case SCREENSAVER_STYLE_DVD:
        default:
            screensaver_dvd_start(menu);
            break;
    }
    screensaver.style_seconds = 0.0f;
    screensaver.clock_us = get_ticks_us();
    screensaver.active = true;
}

void screensaver_logo_try_load(menu_t *menu) {
    screensaver_dvd_logo_try_load(menu);
}

void screensaver_logo_reload(menu_t *menu) {
    screensaver_dvd_logo_reload(menu);
}

void screensaver_update_state(menu_t *menu) {
    if (!screensaver_mode_allowed(menu->mode) || (menu->next_mode != menu->mode)) {
        screensaver_reset();
        return;
    }

    if (screensaver.active && screensaver.style == SCREENSAVER_STYLE_ATTRACT) {
        if (menu->actions.enter) {
            screensaver_attract_open_current(menu, &screensaver.attract);
        } else if (menu->actions.go_left || menu->actions.go_right) {
            screensaver_attract_cycle_current(menu, &screensaver.attract, 1);
            return;
        }
    }

    if (menu_has_any_input(menu)) {
        screensaver_reset();
        return;
    }

    if (!screensaver.active) {
        screensaver.idle_ticks += ui_clock_elapsed();
        if (screensaver.idle_ticks >= (uint32_t)screensaver_get_idle_seconds(menu) * UI_CLOCK_RATE) {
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
            rdpq_attach_clear(display, NULL);
            screensaver_attract_step(menu, &screensaver.attract, dt);
            screensaver_attract_draw(menu, display, &screensaver.attract);
            rdpq_detach_show();
            break;
        case SCREENSAVER_STYLE_DVD:
        default:
            screensaver_dvd_draw(display, dt);
            break;
    }
}

void screensaver_deinit(void) {
    screensaver_reset();
    screensaver_attract_deinit(&screensaver.attract);
    screensaver_dvd_deinit();
}
