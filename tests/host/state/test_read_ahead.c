#include <assert.h>
#include <stdint.h>
#include <sys/stat.h>
#include "host.h"
#include "menu/read_ahead.h"

static uint64_t now = 0;

uint64_t get_ticks_us (void) {
    return now += 1000;
}

static int calls_until_read (const char *path) {
    int calls = 1;
    while (!read_ahead_directory(path)) {
        assert(++calls < 1000);
    }
    return calls;
}

int main (void) {
    mkdir("games", 0777);
    mkdir("other", 0777);
    for (int i = 0; i < 50; i++) {
        char path[32];
        snprintf(path, sizeof(path), "games/%d", i);
        fclose(fopen(path, "w"));
    }
    fclose(fopen("other/1", "w"));

    // A few files per call
    assert(calls_until_read("games/3") > 10);
    // Another file in there is ready at once
    assert(calls_until_read("games/4") == 1);

    // Moving on in the middle finishes the first directory, so that it gets closed
    assert(!read_ahead_directory("other/1"));
    assert(calls_until_read("other/1") < 5);
    assert(!read_ahead_directory("games/1"));
    assert(calls_until_read("other/1") > 10);

    // Nothing to wait for
    assert(read_ahead_directory("missing/1"));
    assert(read_ahead_directory("no directory"));
    return 0;
}
