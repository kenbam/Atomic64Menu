/**
 * @file sound_speed.h
 * @brief How fast the game plays its sound
 * @ingroup suspend
 */

#ifndef SUSPEND_SOUND_SPEED_H__
#define SUSPEND_SOUND_SPEED_H__

#include <stdint.h>

/** @brief One sample per tick of the CPU. */
#define SOUND_SPEED_ONE         (256)
#define SILENCE_FOR_SPEED       (0x200)

/**
 * @brief Measure how long a sample takes.
 *
 * Plays some silence for that if the sound ran out.
 *
 * @param silence SILENCE_FOR_SPEED bytes to use, aligned to 8. They may not be in the data cache.
 * @return Ticks per sample, times SOUND_SPEED_ONE. 0 if the game has not turned on the sound.
 */
uint32_t sound_speed_measure(uint32_t *silence);

#endif // SUSPEND_SOUND_SPEED_H__
