/**
 * @file cartridge_model.h
 * @brief A Game Pak in 3D, in millimeters. The center of its bottom edge is at 0, the label is in front.
 * @ingroup menu
 */

#ifndef CARTRIDGE_MODEL_H__
#define CARTRIDGE_MODEL_H__

#include "scene3d.h"

#define CARTRIDGE_WIDTH     (116.0f)
#define CARTRIDGE_HEIGHT    (75.5f)
#define CARTRIDGE_DEPTH     (19.2f)

typedef struct {
    color_t shell;
    const surface_t *scan;      // Picture of the whole front, or NULL
    const surface_t *cover;     // For the label when there is no scan, or NULL
} cartridge_look_t;

/** @brief The color a game was sold in, by its game code. */
color_t cartridge_model_get_shell (const char game_code[4]);

/** @brief If the image has a size of the scans, so that it is known where the label is. */
bool cartridge_model_is_scan (const surface_t *image);

/** @brief The color of the plastic in a scan. */
color_t cartridge_model_find_shell (const surface_t *scan);

void cartridge_model_draw (const pose_t *pose, const cartridge_look_t *look);

#endif
