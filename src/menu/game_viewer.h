/**
 * @file game_viewer.h
 * @brief Shows the box and the cartridge or disk of the open game on the whole screen, to turn it with the stick
 * @ingroup menu
 */

#ifndef GAME_VIEWER_H__
#define GAME_VIEWER_H__

#include "game_model.h"
#include "ui_components.h"

/** @brief Pick the game up from where its image is on the page. The viewer frees the model, which can be NULL. */
void game_viewer_open (menu_t *menu, game_model_t *model, component_rect_t from);
void game_viewer_close (void);

/** @brief Each time the back of the box comes into view, one of these is shown below it. The text has to stay, see facts_pick(). */
void game_viewer_set_facts (const char *text, unsigned int turn);
bool game_viewer_is_open (void);

/** @brief Handle the controller and draw a frame. `message` is what the start waits for, or NULL. Returns true when the game is to start. */
bool game_viewer_display (menu_t *menu, surface_t *display, const char *message);

/** @brief Load what is needed next. Call it between frames. */
void game_viewer_poll (void);

/** @brief Free what the model doesn't need, before it goes to another scene. Returns true if the caller has to call look_made_room(). */
bool game_viewer_make_room (void);

/** @brief Take the model to go on with it in another scene. The viewer closes. camera_down is for scene3d_set_camera(). Returns NULL if it isn't open. */
game_model_t *game_viewer_take_model (game_model_kind_t *kind, pose_t *pose, float *camera_down);

#endif
