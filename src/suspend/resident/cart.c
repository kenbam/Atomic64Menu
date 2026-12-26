/**
 * @file cart.c
 * @brief Cartridge access of the panel
 * @ingroup suspend
 */

#include "cart.h"
#include "flashcart/sc64/sc64_ll.h"
#include "hardware.h"

#define SC64_REG_STATUS         (SC64_REGS_ADDRESS + 0x00)
#define SC64_REG_DATA_0         (SC64_REGS_ADDRESS + 0x04)
#define SC64_REG_DATA_1         (SC64_REGS_ADDRESS + 0x08)
#define SC64_STATUS_ERROR       (1 << 30)
#define SC64_STATUS_BUSY        (1U << 31)
#define SC64_COMMAND_CONFIG_SET         'C'
#define SC64_COMMAND_WRITEBACK_PENDING  'w'

#define COMMAND_TIMEOUT_MS      (1000)
// The SC64 waits a second after the last change, then writes up to 128 KiB
#define SAVE_TIMEOUT_MS         (10000)
#define SAVE_POLL_MS            (20)


static bool pi_wait (void) {
    uint32_t start = ticks();
    while (cpu_io_read(&PI->SR) & (PI_SR_DMA_BUSY | PI_SR_IO_BUSY)) {
        if (timed_out(start, PI_TIMEOUT_MS)) {
            return false;
        }
    }
    return true;
}

uint32_t cart_read (uint32_t address) {
    return pi_wait() ? cpu_io_read((io32_t *) (address)) : 0;
}

static bool cart_write (uint32_t address, uint32_t value) {
    if (!pi_wait()) {
        return false;
    }
    cpu_io_write((io32_t *) (address), value);
    return pi_wait();
}

/** The result is only valid if the command worked. */
static bool sc64_command (char id, uint32_t arg_0, uint32_t arg_1, uint32_t *result) {
    if (!cart_write(SC64_REG_DATA_0, arg_0) || !cart_write(SC64_REG_DATA_1, arg_1) || !cart_write(SC64_REG_STATUS, id)) {
        return false;
    }
    uint32_t start = ticks();
    uint32_t status;
    while ((status = cart_read(SC64_REG_STATUS)) & SC64_STATUS_BUSY) {
        if (timed_out(start, COMMAND_TIMEOUT_MS)) {
            return false;
        }
    }
    if (result) {
        *result = cart_read(SC64_REG_DATA_0);
    }
    return !(status & SC64_STATUS_ERROR);
}

bool cart_store_screen (uint32_t memory, size_t size) {
    bool stored = sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_ROM_WRITE_ENABLE, true, NULL);
    if (stored) {
        cpu_io_write(&PI->MADDR, memory);
        cpu_io_write(&PI->PADDR, SCREEN_CART_ADDRESS);
        cpu_io_write(&PI->RDMA, size - 1);
        stored = pi_wait();
    }
    // Also after a failure, the answer may have come too late
    return sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_ROM_WRITE_ENABLE, false, NULL) && stored;
}

void cart_load_screen (uint32_t memory, size_t size) {
    if (pi_wait()) {
        cpu_io_write(&PI->MADDR, memory);
        cpu_io_write(&PI->PADDR, SCREEN_CART_ADDRESS);
        cpu_io_write(&PI->WDMA, size - 1);
        pi_wait();
    }
}

bool cart_wait_for_save (void) {
    uint32_t start = ticks();
    while (!timed_out(start, SAVE_TIMEOUT_MS)) {
        uint32_t pending;
        if (sc64_command(SC64_COMMAND_WRITEBACK_PENDING, 0, 0, &pending) && !pending) {
            return true;
        }
        wait_ms(SAVE_POLL_MS);
    }
    return false;
}

bool cart_select_menu (void) {
    // The game may have been set to start again after a reset
    if (!sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_BOOT_MODE, BOOT_MODE_MENU, NULL)) {
        return false;
    }
    if (!sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_BOOTLOADER_SWITCH, true, NULL)) {
        // The answer may have come too late, and the game needs its ROM
        sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_BOOTLOADER_SWITCH, false, NULL);
        return false;
    }
    return true;
}
