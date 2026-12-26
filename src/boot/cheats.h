/**
 * @file cheats.h
 * @brief Header file for cheat installation functions.
 * @ingroup boot
 */

#ifndef CHEATS_H__
#define CHEATS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cic.h"

/** @brief Codes after this many are ignored. */
#define CHEATS_MAX_CODES (512)

/**
 * @brief Space for the machine code made from the cheats, in bytes.
 *
 * A code takes 12 bytes, or 24 with a 16-bit value for an odd address. A repeater (50) takes that
 * for every repetition. A condition (D0 to D3) takes 16 bytes. Cheats that don't fit are skipped.
 */
#define CHEATS_MAX_ENGINE_SIZE (0x10000)
/** @brief The same for Donkey Kong 64, which uses almost all of the memory. */
#define CHEATS_MAX_ENGINE_SIZE_DK64 (0x200)
/** @brief And for Perfect Dark. */
#define CHEATS_MAX_ENGINE_SIZE_PD (0x2000)
/**
 * @brief The same for Ocarina of Time and Majora's Mask.
 *
 * They clear all of the memory when they start. This is the size of the spare copy the cheats come back
 * from. Another game that does the same runs without cheats if they are larger.
 */
#define CHEATS_MAX_SPARE_SIZE (0xF80)

/**
 * @brief Check if all codes of a cheat write to memory that cheats may use in the game that is loaded.
 *
 * Without one of its codes a cheat can crash the game, so none of them should run then.
 *
 * @param codes Address and value pairs.
 * @param count How many pairs.
 */
bool cheats_can_run(const uint32_t *codes, size_t count);

/**
 * @brief Prepare the game that is about to start to run with cheats.
 *
 * Call it after the IPL3 was copied to DMEM. Overwrites memory from 0x80700000.
 *
 * @param cic_type The type of CIC of the game.
 * @param cheat_list GameShark codes as address and value pairs. Two zeros end the list.
 * @return true if the cheats will run. The RDRAM must not be reset then.
 *         false if there are none, or the game doesn't start with a known IPL3. Nothing is changed then.
 */
bool cheats_install(cic_type_t cic_type, uint32_t *cheat_list);

#endif // CHEATS_H__
