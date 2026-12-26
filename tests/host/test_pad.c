// Presses that are shorter than a frame of the menu.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LIBDRAGON_H__
#define MENU_STATE_H__
typedef union {
    uint16_t raw;
    struct { uint16_t c_right : 1, c_left : 1, c_down : 1, c_up : 1, r : 1, l : 1, x : 1, y : 1,
        d_right : 1, d_left : 1, d_down : 1, d_up : 1, start : 1, z : 1, b : 1, a : 1; };
} joypad_buttons_t;
typedef enum { JOYPAD_PORT_1, JOYPAD_PORT_COUNT = 4 } joypad_port_t;
typedef enum { JOYPAD_8WAY_NONE = -1, JOYPAD_8WAY_RIGHT, JOYPAD_8WAY_UP_RIGHT, JOYPAD_8WAY_UP, JOYPAD_8WAY_UP_LEFT,
    JOYPAD_8WAY_LEFT, JOYPAD_8WAY_DOWN_LEFT, JOYPAD_8WAY_DOWN, JOYPAD_8WAY_DOWN_RIGHT } joypad_8way_t;
typedef enum { JOYPAD_2D_STICK = 1, JOYPAD_2D_DPAD = 2, JOYPAD_2D_C = 4 } joypad_2d_t;
#define JOYPAD_PORT_FOREACH(port)   for (joypad_port_t port = JOYPAD_PORT_1; port < JOYPAD_PORT_COUNT; port++)
typedef struct {
    struct { bool go_up, go_down, go_left, go_right, go_fast, repeated, enter, back, options, settings, lz_context, look; } actions;
} menu_t;

static joypad_buttons_t held[JOYPAD_PORT_COUNT], polled[JOYPAD_PORT_COUNT];
static int off = 0;
static uint64_t ms = 0;
static joypad_8way_t stick = JOYPAD_8WAY_NONE;

static void joypad_poll(void) { memcpy(polled, held, sizeof(held)); }
static joypad_buttons_t joypad_get_buttons(joypad_port_t port) { return polled[port]; }
static joypad_8way_t joypad_get_direction(joypad_port_t port, joypad_2d_t axes) {
    joypad_buttons_t b = polled[port];
    if (axes & JOYPAD_2D_C) {
        return b.c_down ? JOYPAD_8WAY_DOWN : b.c_right ? JOYPAD_8WAY_RIGHT : JOYPAD_8WAY_NONE;
    }
    return b.d_down ? JOYPAD_8WAY_DOWN : b.d_right ? JOYPAD_8WAY_RIGHT : stick;
}
static void joypad_set_rumble_active(joypad_port_t port, bool active) { }
static void disable_interrupts(void) { off++; }
static void enable_interrupts(void) { assert(off-- > 0); }
static uint64_t get_ticks_ms(void) { return ms; }
#define TICKS_FROM_MS(ms)   (ms)
#define TF_CONTINUOUS       1
typedef struct { void (*callback)(int); } timer_link_t;
static timer_link_t the_timer;
static timer_link_t *new_timer(int ticks, int flags, void (*callback)(int)) {
    assert(ticks <= 16 && flags == TF_CONTINUOUS);
    the_timer.callback = callback;
    return &the_timer;
}
static void delete_timer(timer_link_t *timer) { timer->callback = NULL; }

#include "pad.c"
#include "actions.c"

static menu_t menu;
static int ticks;
uint32_t ui_clock_elapsed(void) { return ticks; }

/** Pictures of the TV while the menu is busy. */
static void wait(int pictures) {
    for (int i = 0; i < pictures; i++) {
        ms += 17;
        the_timer.callback(0);
    }
}

static void tap(uint16_t button, int pictures) {
    held[0].raw |= button;
    wait(pictures);
    held[0].raw &= ~button;
    wait(1);
}

typedef struct { int enter, back, down, right, fast; } counts_t;

/** Frames of the menu after a long one. Returns how often something was pressed, by kind. */
static counts_t run(int frames) {
    counts_t n = { 0 };
    for (int i = 0; i < frames; i++) {
        ticks = i == 0 ? 4 : i & 1;
        actions_update(&menu);
        n.enter += menu.actions.enter;
        n.back += menu.actions.back;
        n.down += menu.actions.go_down;
        n.right += menu.actions.go_right;
        n.fast += menu.actions.go_fast && (menu.actions.go_right || menu.actions.go_down);
        assert(off == 0);
        wait(1);
    }
    return n;
}

#define B(...)  ((joypad_buttons_t) { __VA_ARGS__ }.raw)

int main(void) {
    actions_init();
    counts_t n = run(5);
    assert(!n.enter && !n.back && !n.down && !n.right && !n.fast);

    // Shorter than a frame of 150 ms: buttons, a direction and the C buttons.
    tap(B(.a = 1), 3);
    wait(5);
    assert(run(10).enter == 1);
    tap(B(.d_down = 1), 3);
    wait(5);
    assert(run(20).down == 1);
    tap(B(.c_right = 1), 2);
    wait(5);
    assert(run(20).fast == 1);

    // Several in one frame, each one arrives and in its order.
    for (int i = 0; i < 3; i++) {
        tap(B(.d_down = 1), 1);
    }
    tap(B(.a = 1), 1);
    tap(B(.b = 1), 1);
    n = run(6);
    assert(n.down == 3 && !n.enter && !n.back);
    n = run(10);
    assert(!n.down && n.enter == 1 && n.back == 1);

    // Pressed in the picture just before the frame: no picture later than without the interrupt.
    held[0].raw = B(.a = 1);
    assert(run(1).enter == 1);
    held[0].raw = 0;
    assert(run(5).enter == 0);

    // Held down through a long frame and released in it: no repeat.
    held[0].raw = B(.d_down = 1);
    assert(run(1).down == 1);
    wait(8);
    held[0].raw = 0;
    wait(1);
    assert(run(20).down == 0);

    // Held down for longer, it repeats.
    held[0].raw = B(.d_down = 1);
    assert(run(60).down > 10);
    held[0].raw = 0;
    run(2);

    // The press that ends the screensaver does nothing, the next one does.
    tap(B(.a = 1), 2);
    actions_update(&menu);
    assert(menu.actions.enter);
    actions_ignore_until_released(&menu);
    assert(run(5).enter == 0);
    tap(B(.a = 1), 2);
    assert(run(5).enter == 1);

    // A second player.
    held[1].raw = B(.b = 1);
    wait(2);
    held[1].raw = 0;
    wait(4);
    assert(run(5).back == 1);

    // More than fits: no button stays down.
    for (int i = 0; i < 20; i++) {
        tap(B(.a = 1), 1);
    }
    n = run(40);
    assert(n.enter >= 7 && !pad_get_buttons(JOYPAD_PORT_1).raw);

    // Random presses, a wobbling stick and frames of any length up to 150 ms: each press arrives once and in order.
    srand(1);
    for (int round = 0; round < 2000; round++) {
        char pressed[64], seen[64];
        int pressed_count = 0, seen_count = 0;
        for (int i = 0; i < 40; i++) {
            if (i < 20 && rand() % 3 == 0) {
                bool is_a = rand() % 2;
                pressed[pressed_count++] = is_a ? 'A' : 'B';
                tap(is_a ? B(.a = 1) : B(.b = 1), 1 + rand() % 4);
            }
            stick = rand() % 2 ? JOYPAD_8WAY_LEFT : JOYPAD_8WAY_NONE;
            wait(i < 20 ? rand() % 5 : 1);
            actions_update(&menu);
            if (menu.actions.enter || menu.actions.back) {
                seen[seen_count++] = menu.actions.enter ? 'A' : 'B';
            }
        }
        assert(seen_count == pressed_count && memcmp(seen, pressed, seen_count) == 0);
    }
    stick = JOYPAD_8WAY_NONE;
    run(5);

    // During a wait of several seconds: too old, except for what is still down.
    tap(B(.a = 1), 2);
    held[0].raw = B(.b = 1);
    wait(120);
    n = run(5);
    assert(!n.enter && n.back == 1);
    held[0].raw = 0;
    run(2);

    // Pressed during long work: forgotten, also if it is still down. The next press counts.
    tap(B(.a = 1), 2);
    held[0].raw = B(.a = 1);
    wait(5);
    pad_forget();
    assert(run(5).enter == 0 && pad_get_buttons(JOYPAD_PORT_1).a);
    held[0].raw = 0;
    run(2);
    tap(B(.a = 1), 2);
    assert(run(5).enter == 1);

    // A stick that wobbles through a long frame holds up no button, and loses none.
    for (int i = 0; i < 12; i++) {
        stick = i % 2 ? JOYPAD_8WAY_LEFT : JOYPAD_8WAY_NONE;
        wait(1);
    }
    held[0].raw = B(.b = 1);
    wait(1);
    held[0].raw = 0;
    wait(1);
    assert(run(6).back == 1);
    for (int i = 0; i < 40; i++) {
        stick = i % 2 ? JOYPAD_8WAY_LEFT : JOYPAD_8WAY_NONE;
        held[0].raw = i == 36 ? B(.a = 1) : 0;
        wait(1);
    }
    stick = JOYPAD_8WAY_NONE;
    assert(run(8).enter == 1 && last_dir == JOYPAD_8WAY_NONE);

    pad_close();
    assert(!the_timer.callback);
    return 0;
}
