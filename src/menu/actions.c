#include <libdragon.h>

#include "actions.h"
#include "remote.h"
#include "ui_clock.h"


#define ACTIONS_REPEAT_DELAY    (8)     // In ticks of the UI clock


static uint32_t dir_held_ticks;
static joypad_8way_t last_dir = JOYPAD_8WAY_NONE;
static bool waits_for_release = false;


static void actions_clear (menu_t *menu) {
    menu->actions.go_up = false;
    menu->actions.go_down = false;
    menu->actions.go_left = false;
    menu->actions.go_right = false;
    menu->actions.go_fast = false;
    menu->actions.repeated = false;

    menu->actions.enter = false;
    menu->actions.back = false;
    menu->actions.options = false;
    menu->actions.settings = false;
    menu->actions.lz_context = false;
    menu->actions.toggle_view = false;
    menu->actions.look = false;
}

static void actions_update_direction (menu_t *menu) {
    joypad_8way_t held_dir = JOYPAD_8WAY_NONE;
    joypad_8way_t fast_dir = JOYPAD_8WAY_NONE;

    JOYPAD_PORT_FOREACH (i) {
        held_dir = remote_get_direction(i, JOYPAD_2D_DPAD | JOYPAD_2D_STICK);
        fast_dir = remote_get_direction(i, JOYPAD_2D_C);
        if (held_dir != JOYPAD_8WAY_NONE || fast_dir != JOYPAD_8WAY_NONE) {
            break;
        }
    }

    if (fast_dir != JOYPAD_8WAY_NONE) {
        held_dir = fast_dir;
        menu->actions.go_fast = true;
    }

    joypad_8way_t final_dir = held_dir;

    if ((last_dir != held_dir) && (last_dir == JOYPAD_8WAY_NONE)) {
        dir_held_ticks = 0;
    } else {
        // Repeats once per tick after the delay
        menu->actions.repeated = true;
        dir_held_ticks += ui_clock_elapsed();
        if (dir_held_ticks < ACTIONS_REPEAT_DELAY || ui_clock_elapsed() == 0) {
            final_dir = JOYPAD_8WAY_NONE;
        }
    }

    switch (final_dir) {
        case JOYPAD_8WAY_NONE:
            break;
        case JOYPAD_8WAY_RIGHT:
            menu->actions.go_right = true;
            break;
        case JOYPAD_8WAY_UP_RIGHT:
            menu->actions.go_up = true;
            menu->actions.go_right = true;
            break;
        case JOYPAD_8WAY_UP:
            menu->actions.go_up = true;
            break;
        case JOYPAD_8WAY_UP_LEFT:
            menu->actions.go_up = true;
            menu->actions.go_left = true;
            break;
        case JOYPAD_8WAY_LEFT:
            menu->actions.go_left = true;
            break;
        case JOYPAD_8WAY_DOWN_LEFT:
            menu->actions.go_down = true;
            menu->actions.go_left = true;
            break;
        case JOYPAD_8WAY_DOWN:
            menu->actions.go_down = true;
            break;
        case JOYPAD_8WAY_DOWN_RIGHT:
            menu->actions.go_down = true;
            menu->actions.go_right = true;
            break;
    }

    last_dir = held_dir;
}

static void actions_update_buttons (menu_t *menu) {    
    joypad_buttons_t pressed = {0};

    JOYPAD_PORT_FOREACH (i) {
        pressed = remote_get_buttons_pressed(i);
        if (pressed.raw) {
            break;
        }
    }

    // Z and C-Left in any order. The other actions of C-Left must not happen then, also when it repeats.
    bool grid_buttons = false;
    JOYPAD_PORT_FOREACH (i) {
        joypad_buttons_t down = remote_get_buttons(i);
        grid_buttons = grid_buttons || (down.z && down.c_left);
    }

    if (grid_buttons) {
        menu->actions.go_left = false;
        menu->actions.go_fast = false;
        menu->actions.toggle_view = pressed.z || pressed.c_left;
    } else if (pressed.a) {
        menu->actions.enter = true;
    } else if (pressed.b) {
        menu->actions.back = true;
    } else if (pressed.r) {
        menu->actions.options = true;
    } else if (pressed.start) {
        menu->actions.settings = true;
    } else if (pressed.l) {
        menu->actions.lz_context = true;
    } else if (pressed.z) {
        menu->actions.look = true;
    }
}


void actions_init (void) {
    JOYPAD_PORT_FOREACH (port) {
        joypad_set_rumble_active(port, false);
    }
}

bool actions_any (const menu_t *menu) {
    return menu->actions.go_up ||
        menu->actions.go_down ||
        menu->actions.go_left ||
        menu->actions.go_right ||
        menu->actions.go_fast ||
        menu->actions.enter ||
        menu->actions.back ||
        menu->actions.options ||
        menu->actions.settings ||
        menu->actions.lz_context ||
        menu->actions.toggle_view ||
        menu->actions.look;
}

static bool is_anything_held (void) {
    JOYPAD_PORT_FOREACH (i) {
        if (remote_get_buttons(i).raw || remote_get_direction(i, JOYPAD_2D_DPAD | JOYPAD_2D_STICK) != JOYPAD_8WAY_NONE) {
            return true;
        }
    }
    return false;
}

void actions_ignore_until_released (menu_t *menu) {
    actions_clear(menu);
    waits_for_release = true;
}

void actions_update (menu_t *menu) {
    joypad_poll();
    remote_update();

    actions_clear(menu);
    if (waits_for_release && is_anything_held()) {
        return;
    }
    if (waits_for_release) {
        waits_for_release = false;
        last_dir = JOYPAD_8WAY_NONE;
    }
    actions_update_direction(menu);
    actions_update_buttons(menu);
}
