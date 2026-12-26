/**
 * @file launch_scene.h
 * @brief A cartridge that goes into the slot while its game loads
 * @ingroup menu
 */

#ifndef LAUNCH_SCENE_H__
#define LAUNCH_SCENE_H__

#include "ui_components.h"

/** @brief Start from the model in the viewer, or else from where the image is on the page. */
bool launch_scene_start (menu_t *menu, component_rect_t from);

/** @brief The cartridge is above the slot. `message` says what happens before the game loads. */
void launch_scene_draw_waiting (const char *message);

/** @brief How deep the cartridge is in the slot, is how much of the game is loaded. */
void launch_scene_draw_progress (float progress);

void launch_scene_end (void);

#endif
