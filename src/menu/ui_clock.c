/**
 * @file ui_clock.c
 * @brief Time base for animations and key repeat
 * @ingroup menu
 */

#include <libdragon.h>

#include "ui_clock.h"

#define MAX_ELAPSED     (3)

static uint64_t last_time = 0;
static uint32_t ticks = 0;
static uint32_t elapsed = 0;

void ui_clock_update (void) {
    uint64_t time = (get_ticks_us() * UI_CLOCK_RATE) / 1000000;
    uint64_t passed = time - last_time;
    last_time = time;
    elapsed = (passed > MAX_ELAPSED) ? MAX_ELAPSED : passed;
    ticks += elapsed;
}

uint32_t ui_clock_ticks (void) {
    return ticks;
}

uint32_t ui_clock_elapsed (void) {
    return elapsed;
}
