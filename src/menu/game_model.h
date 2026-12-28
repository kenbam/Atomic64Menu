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

/** A side to look at closely, upright. */
typedef struct {
    vec3_t right, down, normal;     // Directions in the box, with a length of 1
    float width, height;            // As it lies then
    float whole_width, whole_height;    // The object with this side in front. A cartridge is larger than what there is to read on it.
    float up;                       // How far its middle is above that of the object
    float corner_x, corner_y;       // What the round top of a cartridge cuts from the upper corners, inside of the border
    float border_x, border_y;       // At the edges of the side, and never moved to where a TV may cut the picture
    float distance;                 // From the middle of the box
    const surface_t *image;         // NULL if it can only be drawn in 3D
    int bar;                        // Lines to leave out above and below in it
} game_model_side_t;

/** The order when turning to the right. A wide box has its name on the top, a high one on the left and the right. */
typedef enum {
    GAME_MODEL_FRONT,
    GAME_MODEL_RIGHT,
    GAME_MODEL_BACK,
    GAME_MODEL_LEFT,
    GAME_MODEL_TOP,
    GAME_MODEL_SIDES,
} game_model_place_t;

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

/** @brief Free the large images and draw those sides, for something that needs the memory. Returns false if there were none. */
bool game_model_drop_scans (game_model_t *model);

/** @brief Whether look_make_room() was needed for the large images. */
bool game_model_has_made_room (const game_model_t *model);

/** @brief The same, and now the caller has to call look_made_room(). */
bool game_model_take_made_room (game_model_t *model);

/** @brief The picture on the label of the cartridge, NULL if there is none yet. */
const surface_t *game_model_get_label_image (const game_model_t *model);

/** @brief What the front or the back certainly covers on the screen, so that nothing has to be drawn there before it. */
bool game_model_get_covered (game_model_t *model, game_model_kind_t kind, const pose_t *pose, area_t *covered);

/** @brief Draw text on the box and on the label of a disk. Call it before attaching to the display. */
void game_model_prepare (game_model_t *model);

void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose);

/** @brief From 0 to 1, how much light comes from the front, to read it. */
void game_model_set_reading_light (float amount);

/** @brief Leave out the label of the cartridge, because something is drawn over it. */
void game_model_set_label_covered (bool covered);

/** @brief Get a side. Returns false if there is nothing to see on it. A cartridge and a disk only have a front, and that of a cartridge is its label. */
bool game_model_get_side (game_model_t *model, game_model_kind_t kind, game_model_place_t place, game_model_side_t *side);

/** @brief Without it the box is plain, with the name of the game. */
bool game_model_has_box_art (const game_model_t *model);

/** @brief The folder in menu/metadata with the pictures of the box, for box_scans_open(). Returns NULL if they are not in the pack.
 *         `has_front` is false if the ROM has another front than the box in the pack. */
const char *game_model_get_scans (const game_model_t *model, bool *has_front);

/** @brief The same for the label of the cartridge. Returns NULL if it isn't known which one it has. */
const char *game_model_get_label (const game_model_t *model);

/** @brief What is in the box: a cartridge or a disk. */
game_model_kind_t game_model_get_content (const game_model_t *model);

/** @brief The size of the front of the box. */
void game_model_get_box_size (game_model_t *model, float *width, float *height);

/** @brief The strongest color of the cover. */
color_t game_model_get_color (const game_model_t *model);

#endif
