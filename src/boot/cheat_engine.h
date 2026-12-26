/**
 * @file cheat_engine.h
 * @brief Addresses shared by the cheat installer and its assembly code
 * @ingroup boot
 */

#ifndef CHEAT_ENGINE_H__
#define CHEAT_ENGINE_H__

/** @brief Runs once, after IPL3 loaded the game. Not touched by the menu's stack or by IPL3. */
#define CHEAT_PATCHER_ADDRESS   0x80700000
/** @brief Where the cheats wait until IPL3 is done. */
#define CHEAT_ENGINE_SOURCE     0x80710000

/** @brief Vector for interrupts and most other exceptions. */
#define CHEAT_VECTOR            0x80000180
/** @brief Where the game's own code for that vector goes, unused by libultra. */
#define CHEAT_MOVED_VECTOR      0x80000120
/** @brief Exception handler until then, in the same place. */
#define CHEAT_EARLY             CHEAT_MOVED_VECTOR
/** @brief Exception handler that runs the cheats. Has to end before 0x80000300. */
#define CHEAT_STUB              0x80000190
#define CHEAT_STUB_MAX_SIZE     (0x80000300 - CHEAT_STUB)

/** @brief Spare copy of the cheats in the RSP memory. Some games check what is at the start of it. */
#define CHEAT_SPARE             0xA4000040

/** @brief First word of the cheats, the last is its complement. */
#define CHEAT_ENGINE_MARK       0x43484541

#ifndef __ASSEMBLER__

#include <stdint.h>

/** @brief What cheat_patcher needs to know. Follows its code. */
typedef struct {
    uint32_t memory_size;       /**< Size of the RDRAM to report to the game */
    uint32_t engine_size;       /**< In bytes */
    uint32_t spare_size;        /**< In bytes, 0 if the cheats are too large for a spare copy */
    uint32_t stub_size;         /**< In bytes */
} cheat_patcher_params_t;

/** @brief What the exception handler needs to know. Part of the patcher's code. */
typedef struct {
    uint32_t engine_address;    /**< Where the cheats run, behind their first word */
    uint32_t engine_last;       /**< Address of their last word, uncached */
    uint32_t spare_size;        /**< Size of the spare copy in bytes, at least 4 */
    uint32_t spare_sum;         /**< Sum of all its words */
} cheat_stub_params_t;

/** @brief A byte to write before the game starts. An address of 0 ends the list. */
typedef struct {
    uint32_t address;
    uint32_t value;
} cheat_boot_write_t;

extern uint32_t cheat_patcher[];
extern uint32_t cheat_patcher_end[];
extern uint32_t cheat_stub[];
extern uint32_t cheat_stub_end[];
extern uint32_t cheat_stub_params[];
extern uint32_t cheat_early[];

#endif // __ASSEMBLER__

#endif // CHEAT_ENGINE_H__
