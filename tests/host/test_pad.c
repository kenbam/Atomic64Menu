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
typedef struct { int8_t stick_x, stick_y; } joypad_inputs_t;
static joypad_inputs_t sticks[JOYPAD_PORT_COUNT];

static void joypad_poll(void) { memcpy(polled, held, sizeof(held)); }
static bool connected[JOYPAD_PORT_COUNT] = { true, true };
static bool joypad_is_connected(joypad_port_t port) { return connected[port]; }
static joypad_buttons_t joypad_get_buttons(joypad_port_t port) { return polled[port]; }
static joypad_8way_t joypad_get_direction(joypad_port_t port, joypad_2d_t axes) {
    joypad_buttons_t b = polled[port];
    if (axes & JOYPAD_2D_C) {
        return b.c_down ? JOYPAD_8WAY_DOWN : b.c_right ? JOYPAD_8WAY_RIGHT : JOYPAD_8WAY_NONE;
    }
    return b.d_down ? JOYPAD_8WAY_DOWN : b.d_right ? JOYPAD_8WAY_RIGHT : stick;
}
static joypad_inputs_t joypad_get_inputs(joypad_port_t port) { return sticks[port]; }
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

static void test_safe_start(void) {
    const uint16_t z = B(.z = 1);
    assert(!pad_get_first_controller().z);
    held[1].raw = z;
    assert(!pad_get_first_controller().z);
    held[0].raw = B(.a = 1);
    assert(!pad_get_first_controller().z);
    held[0].raw = z;
    assert(pad_get_first_controller().z);
    // Nothing is in the first port: the next one counts, and only that one.
    held[0].raw = 0;
    connected[0] = false;
    assert(pad_get_first_controller().z);
    held[1].raw = 0;
    connected[2] = true;
    held[2].raw = z;
    assert(!pad_get_first_controller().z);
    connected[1] = false;
    assert(pad_get_first_controller().z);
    connected[2] = false;
    assert(!pad_get_first_controller().z);
    connected[0] = connected[1] = true;
    held[2].raw = 0;
}

/** The menu can be used with one controller, whatever lies on another one. */
static void check_other_controller(int used, int stuck, uint16_t button) {
    counts_t n = run(60);
    assert(!n.enter && !n.back && !n.down && !n.right && !n.fast && !menu.actions.look);
    assert(!actions_any(&menu));

    uint16_t keys[] = { B(.a = 1), B(.b = 1), B(.d_down = 1), B(.c_right = 1) };
    for (int i = 0; i < 4; i++) {
        held[used].raw = keys[i];
        n = run(3);
        held[used].raw = 0;
        run(3);
        assert(n.enter == (i == 0) && n.back == (i == 1) && n.down == (i == 2) && n.right == (i == 3));
    }
    held[used].raw = B(.d_down = 1);
    assert(run(60).down > 10);
    held[used].raw = 0;
    run(2);

    // The press that ends the screensaver
    for (int i = 0; i < 4; i++) {
        held[used].raw = keys[i];
        assert(run(1).enter == (i == 0));
        actions_ignore_until_released(&menu);
        run(1);
        assert(!actions_any(&menu));
        n = run(60);
        assert(!n.enter && !n.back && !n.down && !n.right);
        held[used].raw = 0;
        run(2);
    }
    held[used].raw = B(.a = 1);
    assert(run(5).enter == 1);
    held[used].raw = 0;
    run(2);

    // Other buttons of that controller work, and so does this one after it was released.
    held[stuck].raw |= B(.b = 1);
    assert(run(5).back == 1);
    held[stuck].raw = 0;
    run(2);
    held[stuck].raw = button;
    run(1);
    assert(actions_any(&menu) && pad_get_buttons(stuck).raw == button);
    held[stuck].raw = 0;
    run(2);
}

static void test_stuck(void) {
    uint16_t buttons[] = { B(.z = 1), B(.a = 1), B(.start = 1), B(.d_down = 1), B(.c_right = 1), B(.l = 1) };
    for (int stuck = 0; stuck < 2; stuck++) {
        for (int i = 0; i < 6; i++) {
            held[stuck].raw = buttons[i];
            actions_init();
            assert(!pad_get_buttons(stuck).raw);
            check_other_controller(!stuck, stuck, buttons[i]);
            pad_close();

            // It falls on the controller later: it acts once, and a direction until another one is used.
            actions_init();
            run(2);
            held[stuck].raw = buttons[i];
            run(20);
            held[!stuck].raw = B(.d_right = 1);
            assert(run(1).right == 1 && !menu.actions.repeated);
            held[!stuck].raw = 0;
            run(2);
            check_other_controller(!stuck, stuck, buttons[i]);
            pad_close();
        }
    }

    // The stick of the first controller, which only leaves its direction and comes back
    stick = JOYPAD_8WAY_DOWN;
    actions_init();
    assert(pad_is_direction_ignored(0) && !run(60).down);
    stick = JOYPAD_8WAY_DOWN_RIGHT;
    assert(!run(60).down);
    stick = JOYPAD_8WAY_NONE;
    run(2);
    assert(!pad_is_direction_ignored(0));
    stick = JOYPAD_8WAY_DOWN;
    assert(run(3).down == 1);
    stick = JOYPAD_8WAY_NONE;
    run(2);
    pad_close();
}

static void test_stick_moved(void) {
    assert(!pad_stick_moved());
    // Less than any direction needs
    sticks[0].stick_x = 10;
    assert(pad_stick_moved() && !pad_stick_moved());
    // A worn one that rests off center and wobbles
    sticks[1] = (joypad_inputs_t) { -20, 14 };
    assert(pad_stick_moved());
    for (int i = 0; i < 1000; i++) {
        sticks[1] = (joypad_inputs_t) { -20 + (i % 3) - 1, 14 + (i % 5) - 2 };
        assert(!pad_stick_moved());
    }
    // Slowly further, and from one end to the other
    int moves = 0;
    for (int y = 14; y < 60; y++) {
        sticks[1].stick_y = y;
        moves += pad_stick_moved();
    }
    assert(moves >= 5);
    sticks[1].stick_y = -128;
    assert(pad_stick_moved());
    sticks[1].stick_y = 127;
    assert(pad_stick_moved());
}

int main(void) {
    test_stick_moved();
    test_safe_start();
    test_stuck();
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
