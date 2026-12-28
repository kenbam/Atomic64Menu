/**
 * @file close_view.h
 * @brief Holds the box or the cartridge of the 3D view so close that its text can be read
 * @ingroup menu
 *
 * The box turns until one side is straight in front of the camera. From then on that side is drawn flat, with the scan from
 * menu/boxes-large.pack if there is one. The large images of the model are there until it is loaded, and instead of it.
 * A cartridge stays in 3D, with the scan from menu/labels-large.pack on it.
 */

#ifndef CLOSE_VIEW_H__
#define CLOSE_VIEW_H__

#include "game_model.h"

/** @brief For a model that is shown from now on. */
void close_view_open (menu_t *menu, game_model_t *model);

/** @brief Free the scans. Call it before the model is freed. */
void close_view_close (void);

/** @brief Free only the scans. Returns true if look_make_room() was needed for them. Then the caller calls look_made_room(). */
bool close_view_free_scans (void);

/** @brief Whether the player wants to be close. It goes on moving for a moment. */
bool close_view_is_wanted (void);

/** @brief One step closer to the side that faces the camera most, or away from it. Returns false if there is no such step. */
bool close_view_move (int steps, game_model_kind_t kind, const pose_t *pose);

/** @brief Back to the whole box. */
void close_view_leave (void);

/** @brief To the next part of the side, or to the next side. Returns false if there is none. */
bool close_view_read_on (void);

/** @brief To the next side, 1 to the right or -1 to the left. Returns false if there is none. */
bool close_view_turn (int direction);

/** @brief Go on. x and y are the stick, from -1 to 1, and move over the side.
 *         Returns true once when the stick asks for the next side, because the whole side is on the screen. */
bool close_view_update (float seconds, float x, float y);

/** @brief How close it is, from 0 to 1. At 1, close_view_draw() draws everything. */
float close_view_get_amount (void);

/** @brief Where the box is on the way there. */
pose_t close_view_get_pose (const pose_t *whole_box);

/** @brief How the box is to be turned when it is held away again, for scene3d_pose(). */
void close_view_get_turn (float *yaw, float *pitch);

/** @brief Ask for the parts of the scan that are on the screen. Returns true if nothing in 3D is to be seen. Call it before close_view_draw(). */
bool close_view_begin (void);

/** @brief Whether close_view_draw() would draw the same as in the last frame. Call it once per frame, after close_view_begin(). */
bool close_view_is_same (void);

/** @brief Instead of close_view_draw(), when the drawing of the last frame is used again. */
void close_view_draw_again (void);

/** @brief Whether close_view_draw() covers the label of the cartridge, after close_view_begin(). */
bool close_view_covers_label (void);

/** @brief Draw the side, or the label over the cartridge. */
void close_view_draw (void);

/** @brief Whether the side has parts outside of the screen. */
bool close_view_can_move (void);

/** @brief Whether there is a closer step. */
bool close_view_has_closer (void);

/** @brief Whether there is another side. */
bool close_view_has_sides (void);

/** @brief Load what is needed next. Call it between frames. */
void close_view_poll (void);

#endif /* CLOSE_VIEW_H__ */
