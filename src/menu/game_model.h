/**
 * @file game_model.h
 * @brief The box and the cartridge of a game as 3D objects
 * @ingroup menu
 */

#ifndef GAME_MODEL_H__
#define GAME_MODEL_H__

#include "menu_state.h"
#include "scene3d.h"

#define CARTRIDGE_HEIGHT    (1.06f)

typedef enum {
    GAME_MODEL_BOX,
    GAME_MODEL_CARTRIDGE,
} game_model_kind_t;

typedef struct game_model game_model_t;

/** @brief Prepare the models of the game that is open. Images that are not loaded yet follow. */
game_model_t *game_model_create (menu_t *menu);
void game_model_free (game_model_t *model);

/** @brief Draw text on the back and the spine of the box. Call it before attaching to the display. */
void game_model_prepare (game_model_t *model);

void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose);

/** @brief The size of the front of the box. */
void game_model_get_box_size (const game_model_t *model, float *width, float *height);

/** @brief The plastic of the cartridge, taken from the colors of the cover. */
color_t game_model_get_color (const game_model_t *model);

#endif
