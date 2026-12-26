/**
 * @file pad.c
 * @brief The buttons of the controllers, with every press between two frames
 * @ingroup menu
 *
 * A frame can take longer than a short press. A timer notes every change, and each frame of the menu gets
 * one of them.
 */

#include <string.h>

#include "pad.h"

#define CHANGES_MAX     (16)
#define STICK_CHANGES_MAX   (3)
#define POLL_MS         (10)        // libdragon reads the controllers once per picture of the TV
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

void pad_init (void) {
    disable_interrupts();
    first = count = 0;
    memset(&now, 0, sizeof(now));
    JOYPAD_PORT_FOREACH (port) {
        now.ports[port].direction = now.ports[port].c_direction = JOYPAD_8WAY_NONE;
    }
    before = newest = now;
    enable_interrupts();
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
        first = (first + 1) % CHANGES_MAX;
        count--;
    }
    if (count > 0) {
        now = changes[first].state;
        first = (first + 1) % CHANGES_MAX;
        count--;
    }
    enable_interrupts();
}

void pad_forget (void) {
    disable_interrupts();
    note_change();
    now = before = newest;
    count = 0;
    enable_interrupts();
}

joypad_buttons_t pad_get_buttons (joypad_port_t port) {
    return now.ports[port].buttons;
}

joypad_buttons_t pad_get_buttons_pressed (joypad_port_t port) {
    return (joypad_buttons_t) { .raw = now.ports[port].buttons.raw & ~before.ports[port].buttons.raw };
}

joypad_8way_t pad_get_direction (joypad_port_t port, joypad_2d_t axes) {
    return axes == JOYPAD_2D_C ? now.ports[port].c_direction : now.ports[port].direction;
}
