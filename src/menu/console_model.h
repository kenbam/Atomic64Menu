/**
 * @file console_model.h
 * @brief The Nintendo 64 in 3D, in millimeters, seen from the front and above
 * @ingroup menu
 *
 * It is drawn from the back to the front, so that no depth buffer is needed. What is in the slot goes in between.
 */

#ifndef CONSOLE_MODEL_H__
#define CONSOLE_MODEL_H__

#include "scene3d.h"

/** Where a cartridge stands. The height is that of the edge of the slot. */
#define CONSOLE_SLOT_Y      (55.0f)
#define CONSOLE_SLOT_Z      (-37.5f)
#define CONSOLE_SLOT_DEPTH  (24.0f)

/**
 * @brief Compute the shape. False without memory.
 *
 * @param on_drive It stands on a 64DD, which has the shadow on the table.
 */
bool console_model_init (bool on_drive);
void console_model_free (void);

/**
 * @brief Do a part of the work before drawing, until it returns true. All of it takes 80 ms.
 *
 * The pose and the camera must stay the same until the model is freed.
 */
bool console_model_record (const pose_t *pose);

/** @brief Draw everything that is behind the cartridge. `open` is how far the flaps are pushed in. */
void console_model_draw_behind (const pose_t *pose, float open);

/** @brief Draw the rest, with the power on or off. */
void console_model_draw_front (const pose_t *pose, bool on);

#endif
