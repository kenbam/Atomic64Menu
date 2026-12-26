/**
 * @file game_model.h
 * @brief The box and the cartridge or disk of a game as 3D objects
 * @ingroup menu
 */

#ifndef GAME_MODEL_H__
#define GAME_MODEL_H__

#include "disk_info.h"
#include "menu_state.h"
#include "scene3d.h"

#define CARTRIDGE_SCALE     (0.0128f)   // Makes the cartridge as wide as the box
#define DISK_SCALE          (0.0118f)

typedef enum {
    GAME_MODEL_BOX,
    GAME_MODEL_CARTRIDGE,
    GAME_MODEL_DISK,
} game_model_kind_t;

typedef struct game_model game_model_t;

/** @brief 3D needs the Expansion Pak, and can be turned off in the settings. */
bool game_model_is_enabled (const menu_t *menu);

/** @brief Prepare the models of the game that is open. Images that are not loaded yet follow.
 *         `with_scans` also loads the large images of all sides, to look at them closely. */
game_model_t *game_model_create (menu_t *menu, bool with_scans);

/** @brief The same for a 64DD disk. The disk only has to stay for the call. */
game_model_t *game_model_create_disk (menu_t *menu, const disk_info_t *disk, const char *title, const char *description, bool with_scans);
void game_model_free (game_model_t *model);

/** @brief Wait a moment for the front, and give up large images that are not there yet. Call it before a start. */
void game_model_load_images (game_model_t *model);

/** @brief Draw text on the box and on the label of a disk. Call it before attaching to the display. */
void game_model_prepare (game_model_t *model);

void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose);

/** @brief What is in the box: a cartridge or a disk. */
game_model_kind_t game_model_get_content (const game_model_t *model);

/** @brief The size of the front of the box. */
void game_model_get_box_size (game_model_t *model, float *width, float *height);

/** @brief The strongest color of the cover. */
color_t game_model_get_color (const game_model_t *model);

#endif
