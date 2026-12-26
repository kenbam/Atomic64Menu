/**
 * @file layout.h
 * @brief Where everything of the in-game panel lives. Shared by C, assembly and resident.ld.
 * @ingroup suspend
 */

#ifndef SUSPEND_LAYOUT_H__
#define SUSPEND_LAYOUT_H__

/** @brief Moves the exception vector of the game, and goes back to the game after the panel. Behind the vector for 64-bit TLB misses, which games don't use. */
#define WATCH_ADDRESS           0x80000090
#define WATCH_MAX_SIZE          0x70

/** @brief Exception handler that watches the buttons. The place cheat_patcher copies cheat_stub to. */
#define STUB_ADDRESS            0x80000190
#define STUB_MAX_SIZE           0x170

/** @brief Loads the panel and puts the memory of the game back. Behind the variables of libultra. */
#define TRANSFER_ADDRESS        0x80000360
#define TRANSFER_MAX_SIZE       0x90

/** @brief Memory the panel borrows from the game while it is open. */
#define PANEL_ADDRESS           0x807FE000
#define PANEL_SIZE              0x2000
/** @brief Where suspend_config_t is in the panel. */
#define PANEL_CONFIG_OFFSET     8

/** @brief Cartridge memory for a suspended game: its header, then the memory of the console. Below the heartbeat and the caches of the menu. */
#define STATE_CART_ADDRESS      0x12BE0000
#define STATE_SIZE              0x00810000

/** @brief Cartridge memory for all of this. Above the game, below the saves at 0x13FE0000. */
#define RESIDENT_CART_ADDRESS   0x13F00000
/** @brief Runs in the cartridge before the panel opens. Checks that the game hasn't written over the code in its memory. */
#define GUARD_CART_ADDRESS      0x13F00000
#define GUARD_MAX_SIZE          0x100
/** @brief What the code in the memory of the game has to be. */
#define TRANSFER_COPY_ADDRESS   0x13F00100
#define WATCH_COPY_ADDRESS      0x13F00200
/** @brief The panel waits here. */
#define PANEL_CART_ADDRESS      0x13F00400
/** @brief Holds the lines of the picture that are under the panel. */
#define SCREEN_CART_ADDRESS     0x13F10000
#define SCREEN_CART_SIZE        0x000C0000

/** @brief Buffer in the SC64. Holds the borrowed memory. */
#define SC64_BUFFER_ADDRESS     0x1FFE0000
#define SC64_REGS_ADDRESS       0x1FFF0000
#define SC64_REG_KEY            0x10
#define SC64_KEY_RESET          0x00000000
#define SC64_KEY_UNLOCK_1       0x5F554E4C
#define SC64_KEY_UNLOCK_2       0x4F434B5F
#define SC64_KEY_LOCK           0xFFFFFFFF

#define UNCACHED_ADDRESS(address)   (0xA0000000 | (address))

#endif // SUSPEND_LAYOUT_H__
