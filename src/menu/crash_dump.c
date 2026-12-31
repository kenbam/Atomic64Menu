/**
 * @file crash_dump.c
 * @brief After a crash, a copy of the memory in the SC64 that a PC can read
 * @ingroup menu
 *
 * Read it while the crash screen is on: the next menu puts covers there. See the console-test skill.
 */

#ifdef FEATURE_CRASH_DUMP

#include <libcart/cart.h>
#include <rdk.h>

#include "crash_dump.h"
#include "flashcart/background_load.h"
#include "suspend/resident/layout.h"

#define DUMP_ADDRESS        BACKGROUND_LOAD_MEMORY_START    // Covers, which the menu doesn't need any more
#define DUMP_SIZE           (8 * 1024 * 1024)
#define DUMP_MAGIC          (0x43524153)    // CRAS

_Static_assert(DUMP_ADDRESS + DUMP_SIZE + 0x10000 <= STATE_CART_ADDRESS, "A suspended game may wait there");

typedef enum { CRASH_EXCEPTION = 1, CRASH_ASSERT, CRASH_RSP } crash_t;

/** Find it in the copy by DUMP_MAGIC. */
static struct {
    uint32_t magic;
    uint32_t kind;
    uint32_t stack;
    uint32_t caller;
    uint32_t sp_registers[8];
    uint32_t dp_registers[4];
    reg_block_t registers;      // Of an exception
    uint32_t sp_memory[0x2000 / 4];
} crash __attribute__((aligned(16)));

static bool has_sc64 = false;

/** Called from crash_dump_wrap.S too. */
__attribute__((used)) void crash_dump_write (crash_t kind, uint32_t stack, uint32_t caller) {
    if (!has_sc64 || crash.magic) {
        return;
    }
    disable_interrupts();
    crash.magic = DUMP_MAGIC;
    crash.kind = kind;
    crash.stack = stack;
    crash.caller = caller;
    for (int i = 0; i < 8; i++) {
        // Reading the last one would take the semaphore
        crash.sp_registers[i] = i == 7 ? 0 : ((volatile uint32_t *)0xA4040000)[i];
    }
    for (int i = 0; i < 4; i++) {
        crash.dp_registers[i] = ((volatile uint32_t *)0xA4100000)[i];
    }
    for (int i = 0; i < 0x2000 / 4; i++) {
        crash.sp_memory[i] = ((volatile uint32_t *)0xA4000000)[i];
    }
    data_cache_writeback_invalidate_all();
    dma_wait();
    dma_write_raw_async((void *)0x80000000, DUMP_ADDRESS, get_memory_size());
    dma_wait();
}

static void on_exception (exception_t *exception) {
    crash.registers = *exception->regs;
    crash_dump_write(CRASH_EXCEPTION, (uint32_t)exception->regs->sp, exception->regs->epc);
    exception_default_handler(exception);
}

void crash_dump_init (void) {
    has_sc64 = cart_type == CART_SC;
    register_exception_handler(on_exception);
}

#endif
