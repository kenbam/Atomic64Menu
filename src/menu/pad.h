/**
 * @file pad.h
 * @brief The buttons of the controllers, with every press between two frames
 * @ingroup menu
 */

#ifndef PAD_H__
#define PAD_H__

#include <libdragon.h>

/** @brief What is down on the first controller that is connected, for the start: Z is the safe start, START stops the autoload. */
joypad_buttons_t pad_get_first_controller (void);

/** @brief Start to note what is pressed, after timer_init() and joypad_init(). */
void pad_init (void);

/** @brief Stop it, before timer_close() and joypad_close(). */
void pad_close (void);

/** @brief Go on to the next change. Call it once per frame. */
void pad_update (void);

/** @brief Forget what was pressed and not used yet, because it was meant for another screen. */
void pad_forget (void);

/** @brief Ignore each button and direction that is down now until it is released. The others work at once. */
void pad_ignore_held (void);

joypad_buttons_t pad_get_buttons (joypad_port_t port);
joypad_buttons_t pad_get_buttons_pressed (joypad_port_t port);

/** @brief Direction of the C buttons for JOYPAD_2D_C, or else of the stick and the D-pad. */
joypad_8way_t pad_get_direction (joypad_port_t port, joypad_2d_t axes);

/** @brief Whether a stick moved since the last call, also less than a direction needs. One that rests off center doesn't count. */
bool pad_stick_moved (void);

/** @brief For those who read the stick itself. */
bool pad_is_direction_ignored (joypad_port_t port);

#endif
