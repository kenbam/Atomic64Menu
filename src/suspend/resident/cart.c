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
#define SC64_COMMAND_SD_CARD            'i'
#define SD_CARD_GET_STATUS      (2)
#define SD_CARD_READY           (0x3)       // Inserted and initialized

#define COMMAND_TIMEOUT_MS      (1000)
// Takes 50 ms
#define TRANSFER_PIECE          (256 * 1024)
#define SWITCH_OFF_TRIES        (5)
// The SC64 takes 200 ms to erase FlashRAM and only counts it as a change of the save afterwards
#define FLASHRAM_ERASE_MS       (250)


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

bool cart_write (uint32_t address, uint32_t value) {
    if (!pi_wait()) {
        return false;
    }
    cpu_io_write((io32_t *) (address), value);
    return pi_wait();
}

static bool sc64_wait (void) {
    uint32_t start = ticks();
    while (cart_read(SC64_REG_STATUS) & SC64_STATUS_BUSY) {
        if (timed_out(start, COMMAND_TIMEOUT_MS)) {
            return false;
        }
    }
    return true;
}

/** The results are in the data registers. */
static bool sc64_command (char id, uint32_t arg_0, uint32_t arg_1) {
    // While an earlier command runs, the SC64 ignores a new one, and the end of the earlier one looks like an answer
    if (!sc64_wait()) {
        return false;
    }
    if (!cart_write(SC64_REG_DATA_0, arg_0) || !cart_write(SC64_REG_DATA_1, arg_1) || !cart_write(SC64_REG_STATUS, id)) {
        return false;
    }
    return sc64_wait() && !(cart_read(SC64_REG_STATUS) & SC64_STATUS_ERROR);
}

/** Tries for longer, because a command to switch it on may still run. */
static bool switch_off (sc64_cfg_id_t id) {
    for (int i = 0; i < SWITCH_OFF_TRIES; i++) {
        if (sc64_command(SC64_COMMAND_CONFIG_SET, id, false)) {
            return true;
        }
    }
    return false;
}

bool cart_set_writable (bool writable) {
    return writable ? sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_ROM_WRITE_ENABLE, true) : switch_off(CFG_ID_ROM_WRITE_ENABLE);
}

__attribute__((noinline)) static bool transfer_pieces (uint32_t memory, uint32_t address, size_t size, bool store) {
    bool ok = pi_wait();
    while (ok && (size > 0)) {
        size_t piece = (size > TRANSFER_PIECE) ? TRANSFER_PIECE : size;
        cpu_io_write(&PI->MADDR, PHYSICAL_ADDRESS(memory));
        cpu_io_write(&PI->PADDR, address);
        cpu_io_write(store ? &PI->RDMA : &PI->WDMA, piece - 1);
        ok = pi_wait();
        memory += piece;
        address += piece;
        size -= piece;
    }
    return ok;
}

bool cart_store (uint32_t memory, uint32_t address, size_t size) {
    return transfer_pieces(memory, address, size, true);
}

bool cart_load (uint32_t memory, uint32_t address, size_t size) {
    return transfer_pieces(memory, address, size, false);
}

bool cart_is_saving (void) {
    for (int i = 0; i < 2; i++) {
        if (i > 0) {
            wait_ms(FLASHRAM_ERASE_MS);
        }
        if (!sc64_command(SC64_COMMAND_WRITEBACK_PENDING, 0, 0) || cart_read(SC64_REG_DATA_0)) {
            return true;
        }
    }
    return false;
}

bool cart_has_sd_card (void) {
    return sc64_command(SC64_COMMAND_SD_CARD, 0, SD_CARD_GET_STATUS) && ((cart_read(SC64_REG_DATA_1) & SD_CARD_READY) == SD_CARD_READY);
}

bool cart_select_menu (void) {
    // The game may have been set to start again after a reset
    if (!sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_BOOT_MODE, BOOT_MODE_MENU)) {
        return false;
    }
    if (!sc64_command(SC64_COMMAND_CONFIG_SET, CFG_ID_BOOTLOADER_SWITCH, true)) {
        // The answer may have come too late, and the game needs its ROM
        switch_off(CFG_ID_BOOTLOADER_SWITCH);
        return false;
    }
    if (cart_set_writable(true)) {
        cart_write(LEFT_GAME_CART_ADDRESS, LEFT_GAME);
    }
    cart_set_writable(false);
    return true;
}
