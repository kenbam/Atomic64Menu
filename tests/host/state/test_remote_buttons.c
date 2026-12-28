#include <stdint.h>

#include "host.h"

#include "libdragon.h"

#define REMOTE_BUTTONS_H__
typedef union {
    uint16_t raw;
    struct { uint16_t c_right : 1, c_left : 1, c_down : 1, c_up : 1, r : 1, l : 1, x : 1, y : 1,
        d_right : 1, d_left : 1, d_down : 1, d_up : 1, start : 1, z : 1, b : 1, a : 1; };
} joypad_buttons_t;

#include "menu/remote_buttons.c"

static joypad_buttons_t buttons;

int main (void) {
    CHECK(remote_parse_buttons("A", &buttons) && buttons.raw == (joypad_buttons_t) { .a = 1 }.raw);
    CHECK(remote_parse_buttons("L", &buttons) && buttons.raw == (joypad_buttons_t) { .d_left = 1 }.raw);
    CHECK(remote_parse_buttons("LT", &buttons) && buttons.raw == (joypad_buttons_t) { .l = 1 }.raw);
    CHECK(remote_parse_buttons("Z+START+CR", &buttons) && buttons.z && buttons.start && buttons.c_right && !buttons.a && !buttons.l);
    const char *wrong[] = { "", "SR", "SL", "a", "AB", "A+", "+A", "A+SR", "SR+A", "3", "A 3", "STARTS" };
    for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
        CHECK(!remote_parse_buttons(wrong[i], &buttons));
    }
    return 0;
}
