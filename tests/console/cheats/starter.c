/**
 * @file starter.c
 * @brief Puts the test game into the memory of the SC64 and starts it like the menu does, with the boot code of the menu
 */

#include <libdragon.h>

#include "boot/boot.h"

#define GAME_SIZE   (0x1000 + 0x100000)     // What the IPL3 loads, zeros behind the game

extern const uint32_t game[], game_end[];

static uint32_t codes[] = {
#ifndef NO_CHEATS
    0xDE000400, 0x0000,     // Where the game starts. The menu knows that, so it does nothing
    0xF1200070, 0x4321,     // Once before the game starts, 16 and 8 bit
    0xF0200073, 0x0065,
    0x80200001, 0x00AB,     // 8 bit
    0x81200010, 0xBEEF,     // 16 bit
    0x81200021, 0xCAFE,     // 16 bit at an odd address
    0xD0200030, 0x0001,     // If equal, 8 and 16 bit
    0x80200034, 0x0077,
    0xD1200040, 0x1234,
    0x81200044, 0x5678,
    0xD2200050, 0x0001,     // If not equal, 8 and 16 bit
    0x80200054, 0x0099,
    0xD3200058, 0x1234,
    0x8120005C, 0x3456,
    0x50000402, 0x0001,     // 4 times, 2 bytes further, 1 more each time
    0x81200060, 0x1000,
#endif
    0, 0,
};

/** Nothing else of the SC64 is used, above all not its card. */
static void allow_rom_writes (void) {
    const uint32_t registers = 0x1FFF0000;
    static const uint32_t key[] = { 0, 0x5F554E4C, 0x4F434B5F };    // _UNLOCK_
    for (int i = 0; i < 3; i++) {
        io_write(registers + 16, key[i]);
    }
    io_write(registers + 4, 1);     // ROM_WRITE_ENABLE
    io_write(registers + 8, 1);
    io_write(registers, 'C');
    while (io_read(registers) & (1UL << 31)) {}
}

int main (void) {
    allow_rom_writes();
    // This program runs from the RDRAM, so its own ROM can go
    for (uint32_t i = 0; i < GAME_SIZE / 4; i++) {
        io_write(0x10000000 + i * 4, &game[i] < game_end ? game[i] : 0);
    }
    while (*PI_STATUS & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY)) {}

    boot_params_t params = {
        .device_type = BOOT_DEVICE_TYPE_ROM,
        .tv_type = BOOT_TV_TYPE_PASSTHROUGH,
        .detect_cic_seed = true,
        .cheat_list = codes,
    };
    disable_interrupts();
    boot(&params);
}
