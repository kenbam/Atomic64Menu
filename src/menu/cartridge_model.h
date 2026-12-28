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

// The largest flat part on the front and the back, from the bottom edge up
#define CARTRIDGE_FLAT_X    (52.0f)
#define CARTRIDGE_FLAT_TOP  (63.0f)
#define CARTRIDGE_FLAT_Z    (8.9f)

/** What tools/covers/make_large_box_pack.py cuts out of a scan: the label in the middle of the front, with plastic around it for the edge
 *  of the screen. */
#define CARTRIDGE_LABEL_WIDTH       (64.4f)
#define CARTRIDGE_LABEL_HEIGHT      (69.9f)
#define CARTRIDGE_LABEL_MIDDLE      (39.0f)     // Above the bottom edge
#define CARTRIDGE_LABEL_BORDER_X    (2.2f)
#define CARTRIDGE_LABEL_BORDER_Y    (1.7f)
#define CARTRIDGE_LABEL_CORNER_X    (4.6f)      // Here a picture of the label would be over the curved top
#define CARTRIDGE_LABEL_CORNER_Y    (0.9f)

typedef struct {
    color_t shell;
    const surface_t *scan;      // Picture of the whole front, or NULL
    const surface_t *cover;     // For the label when there is no scan, or NULL
    float reading_light;        // From 0 to 1. At 1, the front has the colors around the label of the scan.
    bool is_label_covered;      // Something is drawn over it, so that it can be left out
} cartridge_look_t;

/** @brief The color a game was sold in, by its game code. */
color_t cartridge_model_get_shell (const char game_code[4]);

/** @brief If the image has a size of the scans, so that it is known where the label is. */
bool cartridge_model_is_scan (const surface_t *image);

/** @brief The color of the plastic in a scan. */
color_t cartridge_model_find_shell (const surface_t *scan);

void cartridge_model_draw (const pose_t *pose, const cartridge_look_t *look);

#endif
