/**
 * @file controller.h
 * @brief Controller 1 for the panel
 * @ingroup suspend
 */

#ifndef SUSPEND_CONTROLLER_H__
#define SUSPEND_CONTROLLER_H__

#include <stdint.h>

#define BUTTON_A                (1 << 15)
#define BUTTON_B                (1 << 14)
#define BUTTON_UP               (1 << 11)
#define BUTTON_DOWN             (1 << 10)
#define BUTTON_ANY              (0xFF3F)

#ifdef PANEL_AUTO
extern uint32_t controller_real_buttons;
#endif

/** @brief Read the buttons that are down. The stick counts as up and down of the d-pad. */
uint32_t controller_read(void);

/** @brief Wait until no button is down, but not for long. */
void controller_wait_for_release(void);

#endif // SUSPEND_CONTROLLER_H__
