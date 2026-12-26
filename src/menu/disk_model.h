/**
 * @file disk_model.h
 * @brief A 64DD disk in 3D, in millimeters. Its middle is at 0, the label is in front and the shutter is on the back.
 * @ingroup menu
 */

#ifndef DISK_MODEL_H__
#define DISK_MODEL_H__

#include "scene3d.h"

#define DISK_WIDTH          (101.0f)
#define DISK_LENGTH         (103.0f)
#define DISK_THICKNESS      (10.0f)

typedef struct {
    color_t shell;
    const surface_t *label;     // Cut to its shape, or NULL
    const surface_t *edge;      // The strip with the name on the edge that stays outside, or NULL
} disk_look_t;

/** @brief Gray as they were sold, or blue for development. */
color_t disk_model_get_shell (bool development);

/** @brief Cover what is outside of the label in the attached picture. The label is 1.82 times as wide as high. */
void disk_model_cut_label (int width, int height, color_t shell);

void disk_model_draw (const pose_t *pose, const disk_look_t *look);

#endif
