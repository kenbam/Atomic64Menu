/**
 * @file console_parts.h
 * @brief What the 3D models of the console and of the 64DD have in common, in millimeters
 * @ingroup menu
 */

#ifndef CONSOLE_PARTS_H__
#define CONSOLE_PARTS_H__

#include "scene3d.h"

#define PARTS_FACE_Z        (86.0f)     // The front. The top of the console sticks out over it.
#define PARTS_FOOT_COLUMNS  (17)
#define PARTS_FOOT_ROWS     (6)

typedef struct {
    surface_point_t points[PARTS_FOOT_ROWS * PARTS_FOOT_COLUMNS];
} parts_foot_t;

extern const material_t parts_plastic;
extern const material_t parts_edge_plastic;

extern const color_t parts_charcoal;
extern const color_t parts_side;
extern const color_t parts_gap;
extern const color_t parts_rubber;
extern const color_t parts_light_gray;

void parts_quad (const pose_t *pose, vec3_t a, vec3_t b, vec3_t c, vec3_t d, vec3_t normal, color_t color);

/** @brief A circle on the front, with up to 16 corners. */
void parts_disc (const pose_t *pose, float x, float y, float radius, int count, float z, color_t color);

/** @brief A round front foot. Its lid falls to the front by `slope`. */
void parts_make_foot (parts_foot_t *foot, float height, float slope);
void parts_draw_feet (const pose_t *pose, const parts_foot_t *foot, float seam_y);

/** @brief The hollow curves from the feet to the front, with an edge from `edge_y` to `top_y`. */
void parts_draw_foot_sides (const pose_t *pose, float top_y, float edge_y, float seam_y);

/** @brief A long light on the front, in the color it has when it is on. */
void parts_draw_light (const pose_t *pose, float y, color_t color, bool on);

/** @brief A soft shadow on the table. */
void parts_draw_shadow (const pose_t *pose);

#endif
