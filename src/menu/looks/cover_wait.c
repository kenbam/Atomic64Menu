/**
 * @file cover_wait.c
 * @brief How long the place of a cover stays empty before the name of the game is drawn there
 * @ingroup menu
 */

#include <stdint.h>

#include "cover_wait.h"

#define NAME_SECONDS    (0.5f)
#define NAMES           (64)        // More than fit on the screen

static struct {
    int game;
    uint32_t drawn;     // The frame, 0 if the place is free
} names[NAMES];
static uint32_t frame = 2;
static float slow_for = 0.0f;

void cover_wait_step (bool is_slow, float dt) {
    slow_for = is_slow ? slow_for + dt : 0.0f;
    frame++;
}

bool cover_wait (int game, bool can_come) {
    int oldest = 0;
    for (int i = 0; i < NAMES; i++) {
        if (names[i].game == game && names[i].drawn >= frame - 1) {
            names[i].drawn = frame;
            return false;
        }
        oldest = names[i].drawn < names[oldest].drawn ? i : oldest;
    }
    if (can_come && slow_for < NAME_SECONDS) {
        return true;
    }
    names[oldest].game = game;
    names[oldest].drawn = frame;
    return false;
}
