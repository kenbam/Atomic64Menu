/**
 * @file pad.c
 * @brief The buttons of the controllers, with every press between two frames
 * @ingroup menu
 *
 * A frame can take longer than a short press. A timer notes every change, and each frame of the menu gets
 * one of them.
 */

#include <stdlib.h>
#include <string.h>

#include "pad.h"

#define CHANGES_MAX     (16)
#define STICK_CHANGES_MAX   (3)
#define POLL_MS         (10)        // libdragon reads the controllers once per picture of the TV
#define STICK_NOISE     (4)         // A worn stick never rests completely
#define TOO_OLD_MS      (1000)      // Whoever pressed then has pressed again, or meant another screen

typedef struct {
    struct {
        joypad_buttons_t buttons;
        int8_t direction;       // JOYPAD_8WAY_NONE is -1
        int8_t c_direction;
    } ports[JOYPAD_PORT_COUNT];
} state_t;

static struct {
    state_t state;
    uint32_t ms;
} changes[CHANGES_MAX];
static timer_link_t *timer = NULL;
static int first = 0;
static int count = 0;
static state_t newest;              // The last one that was noted
static state_t now, before;         // In this frame and in the one before
static struct {
    uint16_t buttons;
    bool direction;
} ignored[JOYPAD_PORT_COUNT];       // Until they are released


static bool has_same_buttons (const state_t *a, const state_t *b) {
    JOYPAD_PORT_FOREACH (port) {
        if (a->ports[port].buttons.raw != b->ports[port].buttons.raw) {
            return false;
        }
    }
    return true;
}

/** Runs with interrupts off. */
static void note_change (void) {
    joypad_poll();
    state_t state = { 0 };
    JOYPAD_PORT_FOREACH (port) {
        state.ports[port].buttons = joypad_get_buttons(port);
        state.ports[port].direction = joypad_get_direction(port, JOYPAD_2D_DPAD | JOYPAD_2D_STICK);
        state.ports[port].c_direction = joypad_get_direction(port, JOYPAD_2D_C);
    }
    if (memcmp(&state, &newest, sizeof(state)) == 0) {
        return;
    }
    newest = state;
    // A stick that moves a lot must not hold up the buttons.
    bool is_only_stick = count >= STICK_CHANGES_MAX && has_same_buttons(&state, &changes[(first + count - 1) % CHANGES_MAX].state);
    if (count < CHANGES_MAX && !is_only_stick) {
        count++;
    }
    // When it is full, the last one is replaced: no button may seem to stay down.
    int last = (first + count - 1) % CHANGES_MAX;
    changes[last].state = state;
    changes[last].ms = get_ticks_ms();
}

static void on_timer (int overflow) {
    note_change();
}

static bool has_direction (const state_t *state, joypad_port_t port) {
    return state->ports[port].direction != JOYPAD_8WAY_NONE || state->ports[port].c_direction != JOYPAD_8WAY_NONE;
}

static void ignore_port (joypad_port_t port) {
    ignored[port].buttons = now.ports[port].buttons.raw;
    ignored[port].direction = has_direction(&now, port);
}

/** Runs with interrupts off. */
static void take_change (void) {
    state_t last = now;
    now = changes[first].state;
    first = (first + 1) % CHANGES_MAX;
    count--;
    JOYPAD_PORT_FOREACH (port) {
        ignored[port].buttons &= now.ports[port].buttons.raw;
        ignored[port].direction &= has_direction(&now, port);
    }
    JOYPAD_PORT_FOREACH (port) {
        if (!has_direction(&now, port) || has_direction(&last, port)) {
            continue;
        }
        // The newest direction counts. Another one may come from something that lies on a controller.
        JOYPAD_PORT_FOREACH (other) {
            if (other != port && has_direction(&now, other) && has_direction(&last, other)) {
                ignore_port(other);
            }
        }
    }
}

joypad_buttons_t pad_get_first_controller (void) {
    joypad_poll();
    JOYPAD_PORT_FOREACH (port) {
        if (joypad_is_connected(port)) {
            return joypad_get_buttons(port);
        }
    }
    return (joypad_buttons_t) { 0 };
}

void pad_init (void) {
    disable_interrupts();
    first = count = 0;
    memset(&now, 0, sizeof(now));
    JOYPAD_PORT_FOREACH (port) {
        now.ports[port].direction = now.ports[port].c_direction = JOYPAD_8WAY_NONE;
    }
    newest = now;
    enable_interrupts();
    // Something may lie on a controller. What is down now does nothing until it is released.
    pad_forget();
    pad_ignore_held();
    timer = new_timer(TICKS_FROM_MS(POLL_MS), TF_CONTINUOUS, on_timer);
}

void pad_close (void) {
    delete_timer(timer);
    timer = NULL;
}

void pad_update (void) {
    before = now;
    disable_interrupts();
    note_change();          // What was read since the timer
    while (count > 1 && (uint32_t)get_ticks_ms() - changes[first].ms > TOO_OLD_MS) {
        take_change();
    }
    if (count > 0) {
        take_change();
    }
    enable_interrupts();
}

void pad_forget (void) {
    disable_interrupts();
    note_change();
    while (count > 0) {
        take_change();
    }
    before = now;
    enable_interrupts();
}

void pad_ignore_held (void) {
    JOYPAD_PORT_FOREACH (port) {
        ignore_port(port);
    }
}

joypad_buttons_t pad_get_buttons (joypad_port_t port) {
    return (joypad_buttons_t) { .raw = now.ports[port].buttons.raw & ~ignored[port].buttons };
}

joypad_buttons_t pad_get_buttons_pressed (joypad_port_t port) {
    return (joypad_buttons_t) { .raw = pad_get_buttons(port).raw & ~before.ports[port].buttons.raw };
}

joypad_8way_t pad_get_direction (joypad_port_t port, joypad_2d_t axes) {
    if (ignored[port].direction) {
        return JOYPAD_8WAY_NONE;
    }
    return axes == JOYPAD_2D_C ? now.ports[port].c_direction : now.ports[port].direction;
}

bool pad_stick_moved (void) {
    static struct {
        int x, y;
    } last[JOYPAD_PORT_COUNT];
    bool moved = false;
    JOYPAD_PORT_FOREACH (port) {
        joypad_inputs_t inputs = joypad_get_inputs(port);
        if (abs(inputs.stick_x - last[port].x) > STICK_NOISE || abs(inputs.stick_y - last[port].y) > STICK_NOISE) {
            last[port].x = inputs.stick_x;
            last[port].y = inputs.stick_y;
            moved = true;
        }
    }
    return moved;
}

bool pad_is_direction_ignored (joypad_port_t port) {
    return ignored[port].direction;
}
