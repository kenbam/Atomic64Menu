/**
 * @file menu_bgm.h
 * @brief Background music subsystem
 * @ingroup menu
 */

#ifndef MENU_BGM_H__
#define MENU_BGM_H__

#include "menu_state.h"


/**
 * @brief Poll the BGM subsystem (call every frame from the main loop).
 *
 * Handles reload requests, the init state machine, and playback control.
 *
 * @param menu Pointer to the menu structure.
 */
void menu_bgm_poll (menu_t *menu);

/**
 * @brief Load a song, to see if it works. If it doesn't, the menu music starts again.
 *
 * @param path Full path of the song.
 * @return true if it can be played
 */
bool menu_bgm_can_play (char *path);

/**
 * @brief Shut down the BGM subsystem and release resources.
 */
void menu_bgm_deinit (void);


#endif /* MENU_BGM_H__ */
