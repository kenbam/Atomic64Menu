/**
 * @file remote_buttons.c
 * @brief The names of the buttons in test scripts, built only with FEATURE_PERF_TRACE
 * @ingroup menu
 */

#ifdef FEATURE_PERF_TRACE

#include <string.h>

#include "remote_buttons.h"

static const struct {
    const char *name;
    joypad_buttons_t button;
} known[] = {
    { "A", { .a = 1 } },
    { "B", { .b = 1 } },
    { "Z", { .z = 1 } },
    { "START", { .start = 1 } },
    { "U", { .d_up = 1 } },
    { "D", { .d_down = 1 } },
    { "L", { .d_left = 1 } },
    { "R", { .d_right = 1 } },
    { "LT", { .l = 1 } },
    { "RT", { .r = 1 } },
    { "CU", { .c_up = 1 } },
    { "CD", { .c_down = 1 } },
    { "CL", { .c_left = 1 } },
    { "CR", { .c_right = 1 } },
};

bool remote_parse_buttons (const char *text, joypad_buttons_t *buttons) {
    buttons->raw = 0;
    while (true) {
        size_t length = strcspn(text, "+");
        uint16_t found = 0;
        for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
            if (strlen(known[i].name) == length && strncmp(known[i].name, text, length) == 0) {
                found = known[i].button.raw;
            }
        }
        if (!found) {
            return false;
        }
        buttons->raw |= found;
        if (text[length] == '\0') {
            return true;
        }
        text += length + 1;
    }
}

#endif
