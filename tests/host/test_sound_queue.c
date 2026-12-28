// The panel gives a game as much silence as it had sound ahead. Otherwise Pokemon Puzzle League has a gap in each picture.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "boot/boot_io.h"

// In place of resident/hardware.h
#define SUSPEND_HARDWARE_H__
#define TICKS_PER_MS                (46875)
#define cpu_io_read                 read_register
#define cpu_io_write                write_register
#define SILENCE_SEARCH_START        (0x400)
#define MEMORY_END                  (0x10000)

static uint32_t memory[MEMORY_END / 4];
static uint32_t size[2], address[2], next_address;
static int now, plays, searches;
static bool interrupt, hangs;

static uint32_t ticks (void) { return ++now; }
static bool timed_out (uint32_t start, uint32_t ms) { return ticks() - start > ms * 10; }

static void play_a_bit (void) {
    if (hangs) {
        return;
    }
    size[0] -= size[0] ? 8 : 0;
    if (!size[0] && size[1]) {
        size[0] = size[1];
        size[1] = 0;
        interrupt = true;
    }
}

static uint32_t read_register (io32_t *from) {
    if (from == &AI->LEN) {
        return size[0];
    }
    if (from == &AI->SR) {
        play_a_bit();
        return (size[0] ? AI_SR_DMA_BUSY : 0) | (size[1] ? AI_SR_FIFO_FULL : 0);
    }
    if ((uintptr_t) (from) == 0x04300008) {
        return interrupt ? (1 << 2) : 0;
    }
    searches += (uintptr_t) (from) == SILENCE_SEARCH_START;
    return memory[(uintptr_t) (from) / 4];
}

static void write_register (io32_t *to, uint32_t value) {
    if (to == &AI->MADDR) {
        next_address = value;
    } else if (to == &AI->LEN) {
        int slot = size[0] ? 1 : 0;
        assert(!size[slot] && value);
        size[slot] = value;
        address[slot] = next_address;
        interrupt = interrupt || (slot == 0);
        plays++;
    } else if (to == &AI->SR) {
        interrupt = false;
    }
}

#include "suspend/resident/sound_queue.h"

/** The panel opens with these buffers, and closes long after. */
static void open_and_close (uint32_t playing, uint32_t waiting, bool pending) {
    size[0] = playing;
    size[1] = waiting;
    interrupt = pending;
    plays = 0;
    searches = 0;
    sound_queue_t queue = sound_queue_get();
    for (int i = 0; i < 10000; i++) {
        play_a_bit();
    }
    hangs = true;       // Time stands still
    sound_queue_put_back(&queue, MEMORY_END);
    hangs = false;
}

int main (void) {
    memset(memory, 0xFF, sizeof(memory));
    // Ends where the chip would skip, so it has to take an earlier or a later piece
    memset((uint8_t *) (memory) + 0x1800, 0, 0x800);
    memset((uint8_t *) (memory) + 0x5004, 0, 0x1100);

    // Two buffers. Reading the status takes the first 8 bytes.
    open_and_close(0x588, 0x600, false);
    assert(plays == 2 && size[0] == 0x580 && size[1] == 0x600 && !interrupt);
    assert(searches == 1);      // A search takes longer than a buffer plays
    for (int i = 0; i < 2; i++) {
        assert((address[i] + size[i]) % 0x2000 && address[i] % 8 == 0);
        for (uint32_t at = address[i]; at < address[i] + size[i]; at += 4) {
            assert(memory[at / 4] == 0);
        }
    }

    // One, and the game hasn't seen its interrupt yet
    open_and_close(0x408, 0, true);
    assert(plays == 1 && size[0] == 0x400 && !size[1] && interrupt);

    // Exactly the piece that must not be used, so it takes the other one
    open_and_close(0x808, 0, false);
    assert(plays == 1 && address[0] >= 0x5008);

    // The game played nothing
    open_and_close(0, 0, false);
    assert(plays == 0);

    // No silence that is long enough: the interrupt of the drained buffer has to stay
    open_and_close(0x1208, 0x1200, false);
    assert(plays == 0 && interrupt);

    // It still plays when the panel closes
    size[0] = 0x100;
    size[1] = 0;
    hangs = true;
    const sound_queue_t queue = { { 0x100, 0x100 }, 0 };
    sound_queue_put_back(&queue, MEMORY_END);
    assert(plays == 0);

    // The chip never gets to the second one
    size[1] = 0x100;
    now = 0;
    sound_queue_get();
    assert(now < 2000);
    return 0;
}
