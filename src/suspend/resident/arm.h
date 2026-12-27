/**
 * @file arm.h
 * @brief Tells the exception handler of the game that a state is wanted
 * @ingroup suspend
 */

#ifndef SUSPEND_ARM_H__
#define SUSPEND_ARM_H__

#include <stdint.h>

/** @brief Look for a clean moment at every picture, and run state.c then, or after so many tries. The buttons don't open the panel meanwhile. */
void arm(uint32_t mode, uint32_t tries);

/** @brief Go back to watching the buttons. */
void disarm(void);

#endif // SUSPEND_ARM_H__
