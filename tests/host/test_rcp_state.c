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
#define PHYSICAL_ADDRESS(address)   ((uint32_t) (uintptr_t) (address) & 0x1FFFFFFF)
#define cpu_io_read                 read_register
#define cpu_io_write                write_register

#define LIST_END                    (0x1000)
#define FOREVER                     (1 << 30)

static int now, sync_ends, starts, ends;
static bool interrupt;

static uint32_t ticks (void) { return ++now; }
static bool timed_out (uint32_t start, uint32_t ms) { return ticks() - start > 1000; }

static uint32_t read_register (io32_t *address) {
    now++;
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

#include "suspend/resident/rcp_state.c"

int main (void) {
    const state_header_t header = { .dpc_current = LIST_END, .dpc_end = LIST_END };

    // The game that runs now has a full sync going
    sync_ends = 80;
    load_rdp_position(&header);
    assert(starts == 1 && ends == 1 && now >= sync_ends);

    // It never ends
    sync_ends = FOREVER;
    load_rdp_position(&header);
    assert(starts == 1 && ends == 1);
    return 0;
}
