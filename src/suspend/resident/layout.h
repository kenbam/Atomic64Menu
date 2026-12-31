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
/** @brief Behind the code: MODE_, how many frames it may take, and how many go by first. */
#define TRANSFER_MODE_OFFSET    0x84

/** @brief Memory the panel borrows from the game while it is open. */
#define PANEL_ADDRESS           0x807FE000
#define PANEL_SIZE              0x2000
/** @brief Where suspend_config_t is in the panel, and behind it the transfers that open the panel. */
#define PANEL_CONFIG_OFFSET     0x08
#define PANEL_OPEN_OFFSET       0x20
/** @brief What an emulator needs changed in the exception handler: an address and the new word. It counts the reads of the buttons then,
 * because emulators set the clock of the CPU all the time. */
#define PANEL_COUNT_OFFSET      0xD0
#define PANEL_COUNT_WORDS       6
/** @brief More memory that is borrowed while a state is taken or loaded. */
#define SCRATCH_ADDRESS         0x807FA000
#define SCRATCH_SIZE            0x4000
/** @brief A part of it is for the code that doesn't fit into PANEL_SIZE. */
#define STATE_MORE_ADDRESS      SCRATCH_ADDRESS
#define STATE_MORE_SIZE         0x2000

/** @brief What the exception handler does when the graphics chips are idle. */
#define MODE_PANEL              0
#define NO_TRIES_LEFT           0xFFFFFFFF
#define MODE_SUSPEND            0x53555350      /* at the next clean moment */
#define MODE_CONTINUE           0x434F4E54      /* the same, some seconds after the start */

/** @brief Frames without a write to a Controller Pak before a game is suspended. The longest pause measured in a save was 0.6 seconds, in Fighters Destiny. */
#define PAK_QUIET_FRAMES        60

/** @brief Cartridge memory for a suspended game, see state_format.h. Below the heartbeat and the caches of the menu. */
#define STATE_CART_ADDRESS      0x12BE0000
#define STATE_CART_END          0x133F0000

/** @brief Cartridge memory for all of this. Above the game, below the saves at 0x13FE0000. */
#define RESIDENT_CART_ADDRESS   0x13F00000
/** @brief Runs in the cartridge before the panel opens. Checks that the game hasn't written over the code in its memory. */
#define GUARD_CART_ADDRESS      0x13F00000
#define GUARD_MAX_SIZE          0x380
/** @brief Where arm.c finds what it has to change in the exception handler: twice an address, the new and the old word. */
#define GUARD_ARM_OFFSET        8
#define GUARD_ARM_WORDS         6
/** @brief What the code in the memory of the game has to be. */
#define TRANSFER_COPY_ADDRESS   0x13F00380
#define WATCH_COPY_ADDRESS      0x13F00410
#define STUB_COPY_ADDRESS       0x13F00480
/** @brief The panel waits here, and the code that takes and loads a state. Both use the same memory of the console. */
#define PANEL_CART_ADDRESS      0x13F00800
#define STATE_CODE_CART_ADDRESS 0x13F03000
#define STATE_MORE_CART_ADDRESS 0x13F05000
/** @brief Has LEFT_GAME when the panel starts the menu. For the menu it looks like the console was turned on. */
#define LEFT_GAME_CART_ADDRESS  0x13F07000
#define LEFT_GAME               0x4C454654
/** @brief What went wrong and wasn't said, for the menu. Anything else means nothing did. */
#define FAILURE_CART_ADDRESS    0x13F07004
#define FAILURE_SUSPENDING      0x4641494C  // And the game did not go on
#define FAILURE_NOT_SUSPENDED   0x4E4F5045  // The game went on
#define FAILURE_GOING_ON        0x474F4F4E
/** @brief Has EMULATOR_MARK when the panel is there for an emulator, which then puts the handler into its memory itself. */
#define EMULATOR_CART_ADDRESS   0x13F07008
#define EMULATOR_MARK           0x50414E4C
/** @brief state_origin_t in state_format.h. The menu writes it for the game that starts. */
#define ORIGIN_CART_ADDRESS     0x13F07010
/** @brief Holds SCRATCH_ADDRESS until it is certain that a state can be loaded. */
#define SCRATCH_CART_ADDRESS    0x13F08000
/** @brief Holds the lines of the picture that are under the panel. */
#define SCREEN_CART_ADDRESS     0x13F10000
#define SCREEN_CART_SIZE        0x000B0000
/** @brief letters.h */
#define LETTERS_CART_ADDRESS    0x13FC0000
#define LETTERS_MAX_SIZE        0x10000

/** @brief Saves other than EEPROM. */
#define SAVE_CART_ADDRESS       0x13FE0000

/** @brief Buffer in the SC64. Holds the borrowed memory. */
#define SC64_BUFFER_ADDRESS     0x1FFE0000
#define EEPROM_CART_ADDRESS     0x1FFE2000
#define EEPROM_MAX_SIZE         0x800
#define SC64_REGS_ADDRESS       0x1FFF0000
#define SC64_REG_KEY            0x10
#define SC64_KEY_RESET          0x00000000
#define SC64_KEY_UNLOCK_1       0x5F554E4C
#define SC64_KEY_UNLOCK_2       0x4F434B5F
#define SC64_KEY_LOCK           0xFFFFFFFF

#define UNCACHED_ADDRESS(address)   (0xA0000000 | (address))

#endif // SUSPEND_LAYOUT_H__
