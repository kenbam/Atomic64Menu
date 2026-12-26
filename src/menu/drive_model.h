/**
 * @file drive_model.h
 * @brief The 64DD in 3D, in millimeters, seen from the front and above
 * @ingroup menu
 *
 * The console stands on it and hides most of its top. A disk goes in between the two parts it is drawn in.
 */

#ifndef DRIVE_MODEL_H__
#define DRIVE_MODEL_H__

#include "scene3d.h"

#define DRIVE_HEIGHT    (56.0f)     // Where the console stands
#define DRIVE_SLOT_Y    (21.5f)     // The middle of the slot
#define DRIVE_SLOT_Z    (77.0f)
#define DRIVE_FRONT_Z   (89.0f)     // What sticks out the most

/** @brief Compute the shape. False without memory. */
bool drive_model_init (void);
void drive_model_free (void);

/** @brief Do this before drawing. The pose and the camera must stay the same until it is freed. */
void drive_model_record (const pose_t *pose);

/** @brief Draw the table and everything that is behind or below the disk. */
void drive_model_draw_behind (void);

/** @brief Draw what hides a disk that is in the slot, with the light on or off. */
void drive_model_draw_front (const pose_t *pose, bool on);

#endif
