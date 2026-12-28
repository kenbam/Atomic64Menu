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

#include "damage.h"

typedef struct {
    float x, y, z;
} vec3_t;

/** @brief Where an object is and how it is turned. */
typedef struct {
    float rotation[3][3];
    vec3_t position;
    float scale;
} pose_t;

/** @brief A point of a curved surface. */
typedef struct {
    vec3_t position;
    vec3_t normal;
} surface_point_t;

typedef struct {
    float ambient;
    float diffuse;
    float shine;
    int sharpness;      // Of the highlight, 1 is wide and 6 is small
} material_t;

extern const material_t scene3d_glossy;

/** @brief Turn by yaw, then pitch, then roll, in radians. */
pose_t scene3d_pose (float yaw, float pitch, float roll, vec3_t position, float scale);

/** @brief Turned so that a side is straight in front of the camera. The directions are those of the object, with a length of 1. */
void scene3d_face (pose_t *pose, vec3_t right, vec3_t down, vec3_t normal);

/** @brief The scale that makes one unit of an object as wide as this on the screen, at the center of the scene. */
float scene3d_get_scale (float pixels);

/** @brief Look down by this angle, with the center of the scene at this height on the screen. */
void scene3d_set_camera (float down, float screen_x, float screen_y);

/** @brief How everything that follows reflects the light. */
void scene3d_set_material (const material_t *material);

/** @brief How bright a side is that faces this way, without a highlight. 1 is the color as it is. */
float scene3d_get_light (vec3_t normal, const material_t *material);

/** @brief How much a flat side faces the camera: 1 is head on, and below 0 it cannot be seen. */
float scene3d_get_facing (const pose_t *pose, vec3_t point, vec3_t normal);

/** @brief Draw upside down below this height, as a reflection in a floor. It fades to the color of the floor, which goes from `far` at `horizon` to `near` at the lower end of the screen. */
void scene3d_mirror_begin (float floor_y, int horizon, color_t far, color_t near);
void scene3d_mirror_end (void);
bool scene3d_is_mirrored (void);

/** @brief Fill the screen with a gradient from `top` to `bottom` between two lines. */
void scene3d_gradient (int y0, int y1, color_t top, color_t bottom);

/** @brief The same colors in an image with the lines of the screen, RGBA16. A narrow one is enough, because they repeat after 2 pixels. */
void scene3d_gradient_to_image (surface_t *image, int y0, int y1, color_t top, color_t bottom);

/** @brief The largest upright part of the screen that a flat front or back certainly covers, false if there is none. */
bool scene3d_get_covered (const pose_t *pose, float x, float bottom, float top, float z, area_t *covered);

/** @brief The part of it that is in the area. Cutting it with the scissor is not enough, see canvas_custom(). */
void scene3d_gradient_part (int y0, int y1, color_t top, color_t bottom, const area_t *part);

/** @brief Shapes with a plain color follow. */
void scene3d_begin_plain (void);

/** @brief Shapes that darken what is there follow, by the alpha of their color. */
void scene3d_begin_shadow (void);

/** @brief Images follow. */
void scene3d_begin_images (void);

/** @brief Draw a flat convex shape, if its front is visible. The points go counterclockwise.
 *         Without a normal, the color stays as it is, for things that glow. */
void scene3d_polygon (const pose_t *pose, const vec3_t *points, int count, vec3_t normal, color_t color);

/** @brief Upright, seen from the front, or from the back when z is negative. */
void scene3d_rectangle (const pose_t *pose, float x0, float y0, float x1, float y1, float z, color_t color);

/** @brief Draw the visible side of a curved surface. Seen from outside, rows go down and columns go right. */
void scene3d_grid (const pose_t *pose, const surface_point_t *points, int columns, int rows, color_t color);

/** @brief The same with a color that changes from the first row to the last. */
void scene3d_grid_fade (const pose_t *pose, const surface_point_t *points, int columns, int rows, color_t first, color_t last);

/** @brief Make the surface look smooth. */
void scene3d_find_normals (surface_point_t *points, int columns, int rows);

/** @brief Draw a round shape. The center comes first, the edge follows counterclockwise. */
void scene3d_fan (const pose_t *pose, const surface_point_t *points, int count, color_t center, color_t edge);

void scene3d_line (const pose_t *pose, vec3_t a, vec3_t b, float width, vec3_t normal, color_t color);

/** @brief Draw a part of an image on a rectangle: top left, top right, bottom left. */
void scene3d_image (const pose_t *pose, const vec3_t corners[3], vec3_t normal, const surface_t *image, int s0, int t0, int s1, int t1);

/** @brief The place that is at this point of the screen, as far away as the center of the scene. */
vec3_t scene3d_from_screen (float x, float y);

/** @brief Where a point of an object is on the screen. */
void scene3d_project (const pose_t *pose, vec3_t point, float *x, float *y);

#endif
