/*
 * Does the memory of the console keep every bit?
 *
 * Built after a crash where one bit of a word that the RSP had written was wrong. Two tests in turns, until the console is off:
 * - 8 bytes from the RSP's memory to one place, over and over, while the CPU reads there and the cartridge sends data. Mostly to PLACE.
 * - All free memory gets a pattern, waits, and is compared.
 * Doesn't touch controllers, paks or the SD card. Prints each error, and the counts now and then.
 */
#include <rdk.h>

#define PLACE       0x001927D0      // Where it happened
#define FREE_START  0x00100000
#define FREE_END    0x00700000
#define CART_TO     0x00700000      // Data from the cartridge, 64 KB
#define NOTES       2000000         // In one turn
#define WAIT_MS     3000
#define ERRORS_MAX  200

static uint32_t errors, turn;

static void wrong (const char *test, uint32_t at, uint32_t want, uint32_t got) {
    if (errors++ < ERRORS_MAX) {
        // Read again: the memory is wrong, or only what was read
        uint32_t again = *(volatile uint32_t *)(0xA0000000 | at);
        debugf("WRONG %s at %08lx: %08lx is %08lx, bits %08lx, again %08lx, turn %lu, %lu s\n",
            test, at, want, got, want ^ got, again, turn, (uint32_t)(get_ticks_ms() / 1000));
    }
}

static void cart_send (void) {
    if (!dma_busy()) {
        dma_read_raw_async((void *)(0x80000000 | CART_TO), 0x10001000, 0x10000);
    }
}

static void notes (uint32_t place, uint32_t count) {
    static uint32_t id = 0x00100000;
    volatile uint32_t *staging = (volatile uint32_t *)0xA4000100;
    volatile uint32_t *sp = (volatile uint32_t *)0xA4040000;
    volatile uint32_t *note = (volatile uint32_t *)(0xA0000000 | place);
    for (uint32_t i = 0; i < count; i++) {
        id++;
        staging[0] = staging[1] = id;
        sp[0] = 0x100;
        sp[1] = place;
        sp[3] = 7;
        while (sp[6]) {
            (void)note[0];
        }
        uint32_t a = note[0], b = note[1];
        if (a != id) wrong("note", place, id, a);
        if (b != id) wrong("note", place + 4, id, b);
        if (!(i & 63)) {
            cart_send();
        }
    }
    dma_wait();
}

static uint32_t pattern (uint32_t at) {
    uint32_t v = (at + turn * 0x01000193) * 0x9E3779B1;
    v ^= v >> 15;
    return (turn & 1) ? ~v : v;
}

static void whole (void) {
    for (uint32_t at = FREE_START; at < FREE_END; at += 4) {
        *(uint32_t *)(0x80000000 | at) = pattern(at);
    }
    data_cache_hit_writeback_invalidate((void *)(0x80000000 | FREE_START), FREE_END - FREE_START);
    uint32_t from = get_ticks_ms();
    while (get_ticks_ms() - from < WAIT_MS) {
        cart_send();
    }
    dma_wait();
    for (uint32_t at = FREE_START; at < FREE_END; at += 4) {
        uint32_t got = *(uint32_t *)(0x80000000 | at);
        if (got != pattern(at)) {
            wrong("whole", at, pattern(at), got);
        }
    }
    data_cache_hit_invalidate((void *)(0x80000000 | FREE_START), FREE_END - FREE_START);
}

int main (void) {
    debug_init_isviewer();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_RESAMPLE);
    void *end = malloc(16);
    debugf("RAM test, %d bytes, the program ends at %p\n", get_memory_size(), end);
    assertf(((uint32_t)end & 0x1FFFFFFF) < FREE_START, "the program is too large");
    dma_wait();
    for (;; turn++) {
        surface_t *s = display_get();
        graphics_fill_screen(s, errors ? graphics_make_color(160, 0, 0, 255) : graphics_make_color(0, 60, 30, 255));
        char line[64];
        graphics_set_color(0xFFFFFFFF, 0);
        graphics_draw_text(s, 40, 60, "Memory test. Please leave it on.");
        sprintf(line, "Turn %lu, errors %lu", turn, errors);
        graphics_draw_text(s, 40, 90, line);
        display_show(s);

        notes(PLACE, NOTES);
        for (int i = 0; i < 64; i++) {
            notes((FREE_START + (turn * 64 + i) * 0x5F38) % (FREE_END - FREE_START) / 8 * 8 + FREE_START, NOTES / 256);
        }
        whole();
        debugf("turn %lu, %lu s, errors %lu\n", turn, (uint32_t)(get_ticks_ms() / 1000), errors);
    }
}
