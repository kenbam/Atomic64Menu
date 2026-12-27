// When Discover shows the names of games whose covers are missing.
#include <assert.h>

#include "looks/cover_wait.c"

static void run (int frames, bool is_slow) {
    for (int i = 0; i < frames; i++) {
        cover_wait_step(is_slow, 1 / 60.0f);
    }
}

int main (void) {
    assert(cover_wait(0, true) && cover_wait(1, true) && !cover_wait(2, false));
    run(20, true);
    assert(cover_wait(0, true));

    // After half a second there are names. They stay when the first cover arrives, and new games wait.
    run(20, true);
    assert(!cover_wait(0, true) && !cover_wait(1, true));
    run(1, false);
    for (int i = 0; i < 100; i++) {
        assert(!cover_wait(0, true) && !cover_wait(1, true) && cover_wait(3, true));
        run(1, false);
    }

    // The same for a name that came because of the pack
    assert(!cover_wait(4, false));
    run(1, false);
    assert(!cover_wait(4, true));

    // Later on another page it waits again.
    run(10, false);
    assert(cover_wait(0, true) && cover_wait(4, true));
    return 0;
}
