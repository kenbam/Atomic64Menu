/**
 * @file hardware.h
 * @brief Registers and timing for the panel, which runs without RDK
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

#define PHYSICAL_ADDRESS(address)   ((uint32_t) (address) & 0x1FFFFFFF)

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

/** @brief Like cpu_io_write() in boot_io.h, for the memory of the console only. */
static inline void cpu_io_write_16 (uint32_t address, uint16_t value) {
    *(volatile uint16_t *) (UNCACHED_ADDRESS(address)) = value;
}

/** @brief The clock of the game while it stands still. */
typedef struct {
    uint32_t count;
    uint32_t compare;
    uint32_t watch;
    bool timer_was_due;
} clock_state_t;

static inline clock_state_t clock_stop (void) {
    clock_state_t clock = { .count = ticks(), .compare = READ_C0(C0_COMPARE), .timer_was_due = READ_C0(C0_CAUSE) & CAUSE_TIMER };
    // It would survive a reset
    clock.watch = READ_C0(C0_WATCH_LO);
    WRITE_C0(C0_WATCH_LO, 0);
    return clock;
}

/** @brief For the game no time went by. Writing Compare clears a timer interrupt that came up meanwhile. */
static inline void clock_go_on (const clock_state_t *clock) {
    WRITE_C0(C0_COUNT, clock->count);
    if (!clock->timer_was_due) {
        WRITE_C0(C0_COMPARE, clock->compare);
    }
    WRITE_C0(C0_WATCH_LO, clock->watch);
}

#endif // SUSPEND_HARDWARE_H__
