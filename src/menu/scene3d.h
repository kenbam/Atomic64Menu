/**
 * @file scene3d.h
 * @brief Draws convex 3D shapes with light and images on them, without a depth buffer
 * @ingroup menu
 *
 * One unit is about the width of a box. The camera looks at the center from the front.
 */

#ifndef SCENE3D_H__
#define SCENE3D_H__

#include <stdbool.h>
#include <libdragon.h>

typedef struct {
    float x, y, z;
} vec3_t;

/** @brief Where an object is and how it is turned. */
typedef struct {
    float rotation[3][3];
    vec3_t position;
    float scale;
} pose_t;

/** @brief Turn by yaw, then pitch, then roll, in radians. */
pose_t scene3d_pose (float yaw, float pitch, float roll, vec3_t position, float scale);

/** @brief Look down by this angle, with the center of the scene at this height on the screen. */
void scene3d_set_camera (float down, float screen_y);

/** @brief Draw upside down below this height, fading out. As a reflection in a floor. */
void scene3d_mirror (bool enabled, float floor_y);

/** @brief Fill the screen with a gradient from `top` to `bottom` between two lines. */
void scene3d_gradient (int y0, int y1, color_t top, color_t bottom);

/** @brief Shapes with a plain color follow. */
void scene3d_begin_plain (void);

/** @brief Images follow. */
void scene3d_begin_images (void);

/** @brief Draw a flat convex shape, if its front is visible. The points go counterclockwise.
 *         Without a normal, the color stays as it is, for things that glow. */
void scene3d_polygon (const pose_t *pose, const vec3_t *points, int count, vec3_t normal, color_t color);

/** @brief Draw a part of an image on a rectangle: top left, top right, bottom left. */
void scene3d_image (const pose_t *pose, const vec3_t corners[3], vec3_t normal, const surface_t *image, int s0, int t0, int s1, int t1);

/** @brief The place that is at this point of the screen, as far away as the center of the scene. */
vec3_t scene3d_from_screen (float x, float y);

#endif
