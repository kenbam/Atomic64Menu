/**
 * @file launch_scene.h
 * @brief A cartridge goes into the console and a disk into the 64DD below it, while the game loads
 * @ingroup menu
 */

#ifndef LAUNCH_SCENE_H__
#define LAUNCH_SCENE_H__

#include "game_model.h"
#include "ui_components.h"

/** @brief Start from the model in the viewer, or else from where the image is on the page. */
bool launch_scene_start (menu_t *menu, component_rect_t from);

/**
 * @brief The same with a disk.
 *
 * @param disk The model of the disk, or NULL to take it from the viewer. The scene frees it.
 * @param cartridge_share The part of the progress in which a cartridge goes in first, 0 without one.
 */
bool launch_scene_start_disk (menu_t *menu, game_model_t *disk, component_rect_t from, const char *name, float cartridge_share);

/** @brief Everything is in front of its slot. `message` says what happens before the game loads. */
void launch_scene_draw_waiting (const char *message);

/** @brief How deep the cartridge and the disk are in their slots, is how much is loaded. */
void launch_scene_draw_progress (float progress);

/** @brief `starts_game` if there is nothing more to show, and the pictures of the look don't have to come back. */
void launch_scene_end (bool starts_game);

#endif
