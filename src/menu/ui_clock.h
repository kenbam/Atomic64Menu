/**
 * @file ui_clock.h
 * @brief Time base for animations and key repeat
 * @ingroup menu
 *
 * Counts 30 ticks per second at every frame rate. The value only changes between frames.
 */

#ifndef UI_CLOCK_H__
#define UI_CLOCK_H__

#include <stdint.h>

#define UI_CLOCK_RATE   (30)

/** @brief Start a new frame. */
void ui_clock_update (void);

/** @brief Ticks since the menu started. */
uint32_t ui_clock_ticks (void);

/** @brief Ticks since the previous frame, usually 0 or 1. A long stall counts as a few ticks. */
uint32_t ui_clock_elapsed (void);

#endif
