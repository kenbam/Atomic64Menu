/**
 * @file hardware.h
 * @brief Registers and timing for the panel, which runs without libdragon
 * @ingroup suspend
 */

#ifndef SUSPEND_HARDWARE_H__
#define SUSPEND_HARDWARE_H__

#include <stdbool.h>
#include <stdint.h>

#include "boot/boot_io.h"
#include "layout.h"
#include "registers.h"

#define TICKS_PER_MS            (46875)

#define PI_TIMEOUT_MS           (200)

#define TO_STRING(name)         #name
#define READ_C0(reg) ({ uint32_t value; asm volatile ("mfc0 %0, " TO_STRING(reg) "\n nop" : "=r" (value)); value; })
#define WRITE_C0(reg, value) asm volatile ("mtc0 %0, " TO_STRING(reg) "\n nop\n nop" :: "r" (value))

static inline uint32_t ticks (void) {
    return READ_C0(C0_COUNT);
}

/** @brief Says whether a wait that began at `start` has taken too long. */
static inline bool timed_out (uint32_t start, uint32_t ms) {
    return (ticks() - start) >= (ms * TICKS_PER_MS);
}

static inline void wait_ms (uint32_t ms) {
    uint32_t start = ticks();
    while (!timed_out(start, ms));
}

#endif // SUSPEND_HARDWARE_H__
