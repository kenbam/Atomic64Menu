/**
 * @file pad.h
 * @brief The buttons of the controllers, with every press between two frames
 * @ingroup menu
 */

#ifndef PAD_H__
#define PAD_H__

#include <libdragon.h>

/** @brief Start to note what is pressed, after timer_init() and joypad_init(). */
void pad_init (void);

/** @brief Stop it, before timer_close() and joypad_close(). */
void pad_close (void);

/** @brief Go on to the next change. Call it once per frame. */
void pad_update (void);

/** @brief Forget what was pressed and not used yet, because it was meant for another screen. */
void pad_forget (void);

joypad_buttons_t pad_get_buttons (joypad_port_t port);
joypad_buttons_t pad_get_buttons_pressed (joypad_port_t port);

/** @brief Direction of the C buttons for JOYPAD_2D_C, or else of the stick and the D-pad. */
joypad_8way_t pad_get_direction (joypad_port_t port, joypad_2d_t axes);

#endif
