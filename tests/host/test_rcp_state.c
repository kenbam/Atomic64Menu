// How the speed of the sound is measured and set, and how the RDP is put back.
// The RDP can hang if it gets commands before a full sync is done. Its busy bits go off early then, except for the one of the pipe.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "boot/boot_io.h"

// In place of resident/hardware.h
#define SUSPEND_HARDWARE_H__
#include "suspend/resident/layout.h"
#define TICKS_PER_MS                (46875)
#define PHYSICAL_ADDRESS(address)   ((uint32_t) (uintptr_t) (address) & 0x1FFFFFFF)
#define cpu_io_read                 read_register
#define cpu_io_write                write_register

#define LIST_END                    (0x1000)
#define FOREVER                     (1 << 30)

static int now, sync_ends, starts, ends;
static bool interrupt;

static double sample_ticks;                     // 0: no sound to measure
static int sound_start;
static uint32_t sound_size, dacrate, bitrate;
static uint32_t vi[14];

static uint32_t ticks (void) { return ++now; }
static bool timed_out (uint32_t start, uint32_t ms) { return ticks() - start > (sample_ticks ? ms * TICKS_PER_MS : 1000); }

static uint32_t read_register (io32_t *address) {
    now++;
    if (address == &AI->LEN || address == &AI->SR) {
        now += 40;
        uint32_t played = sample_ticks ? (uint32_t) ((now - sound_start) / sample_ticks) * 4 : 0;
        uint32_t left = played < sound_size ? (sound_size - played + 7) & ~7 : 0;
        return address == &AI->LEN ? left : left ? AI_SR_DMA_BUSY : 0;
    }
    if (address == &DPC->SR) {
        // For a moment after the start of a list, and long before the end of a sync, nothing but the pipe is busy
        return now < sync_ends && (sync_ends - now < 90 || sync_ends > 5000) ? DPC_SR_PIPE_BUSY : 0;
    }
    if ((uintptr_t) (address) == 0x04300008) {
        return interrupt && now >= sync_ends ? (1 << 5) : 0;
    }
    return (uintptr_t) (address) == LIST_END - 8 ? 0xE9000000 : 0;
}

static void write_register (io32_t *address, uint32_t value) {
    now++;
    if (address == &AI->LEN) {
        sound_start = now;
        sound_size = value;
    }
    if ((uintptr_t) (address) >= VI_BASE && (uintptr_t) (address) < VI_BASE + sizeof(vi)) {
        vi[((uintptr_t) (address) - VI_BASE) / 4] = value;
    }
    dacrate = address == &AI->DACRATE ? value : dacrate;
    bitrate = address == &AI->BITRATE ? value : bitrate;
    if (address == &DPC->START || address == &DPC->END) {
        assert(now >= sync_ends);
        starts += address == &DPC->START;
    }
    if (address == &DPC->END) {
        ends++;
        interrupt = true;
        sync_ends = now + 100;
    }
}

#include "suspend/resident/sound_speed.c"
#undef SAMPLE_SIZE
#include "suspend/resident/rcp_state.c"

const volatile suspend_config_t config = { .tv_type = 1 };

/** The command that the PIF gets again. The errors of the last answers have to go, and nothing else may change. */
static void test_controller_command (void) {
    static const struct { uint8_t block[JOYBUS_SIZE]; bool sent; int errors; } cases[] = {
        { { 0xFF, 1, 4, 1, 0, 0, 0, 0, 0xFF, 1, 0x84, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE }, true, 10 },
        { { 1, 4, 1, 0, 0, 0, 0, 1, 0x84, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE }, true, 8 },
        { { 0, 0xFF, 1, 0x84, 1, 0, 0, 0, 0, 0xFE }, true, 3 },
        { { 0xFF, 1, 0x83, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 1, 3, 0, 5, 0, 1, 0xFF, 0xFE }, true, 2 },
        { { 0xFF, 1, 4, 1, 0, 0, 0, 0, 0xFF, 35, 1, 3, 5, 0 }, false, 0 },
        { { 0xFF, 3, 33, 2, 5, 0 }, false, 0 },
        { { 0xFE }, false, 0 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        uint8_t block[JOYBUS_SIZE], wanted[JOYBUS_SIZE];
        memcpy(block, cases[i].block, JOYBUS_SIZE);
        memcpy(wanted, cases[i].block, JOYBUS_SIZE);
        assert(make_controller_command(block) == cases[i].sent);
        if (cases[i].sent) {
            wanted[cases[i].errors] &= JOYBUS_LENGTH_MASK;
            wanted[JOYBUS_SIZE - 1] = JOYBUS_RUN;
            assert(memcmp(block, wanted, JOYBUS_SIZE) == 0);
        }
    }
}

int main (void) {
    test_controller_command();
    const state_header_t header = { .dpc_current = LIST_END, .dpc_end = LIST_END };

    // The game that runs now has a full sync going
    sync_ends = 80;
    load_rdp_position(&header);
    assert(starts == 1 && ends == 1 && now >= sync_ends);

    // It never ends
    sync_ends = FOREVER;
    load_rdp_position(&header);
    assert(starts == 1 && ends == 1);

    // The speed that a game set. It still plays, for long or nearly not any more, or the sound ran out.
    static uint32_t silence[SILENCE_FOR_SPEED / 4];
    const uint32_t speeds[] = { 0x44F, 0x4C0, 1521 - 1, 1014 - 1, 6085 - 1 };
    for (size_t i = 0; i < 5 * 50; i++) {
        uint32_t speed = speeds[i % 5];
        sample_ticks = (speed + 1) * 46875000.0 / 48681812;
        sound_start = now;
        sound_size = i * 16;
        uint32_t measured = get_dacrate(sound_speed_measure(silence));
        assert(measured * 200 >= speed * 199 && measured * 200 <= speed * 201);
    }
    // The game has not turned it on
    sample_ticks = 0;
    sound_size = 0;
    assert(sound_speed_measure(silence) == 0 && get_dacrate(0) == 0);
    load_sound_speed(0);
    assert(dacrate == 0);
    load_sound_speed(0x4C0);
    assert(dacrate == 0x4C0 && bitrate == 15);
    load_sound_speed(48681812 / 96000 - 1);
    assert(bitrate == 6);

    // Before going on, the menu starts the game with the picture off. All that the game had set for it has to come back.
    state_header_t shown = { .dpc_current = LIST_END, .dpc_end = LIST_END, .si_dram_addr = 1 };
    for (int i = 0; i < 14; i++) {
        shown.vi[i] = 0x100 + i;
        vi[i] = 0;
    }
    sync_ends = 0;
    rcp_load(&shown);
    for (int i = 0; i < 14; i++) {
        assert(vi[i] == (i == 4 ? 0 : shown.vi[i]));
    }
    return 0;
}
