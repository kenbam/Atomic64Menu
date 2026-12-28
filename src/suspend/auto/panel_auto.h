/**
 * @file panel_auto.h
 * @brief The menu's part of the test without a person, see auto.h
 * @ingroup suspend
 */

#ifndef PANEL_AUTO_H__
#define PANEL_AUTO_H__

#ifdef PANEL_AUTO

#include <stdint.h>
#include <surface.h>

#include "menu/menu_state.h"

/** @brief Read the plan. Call it when the menu knows whether a game waits. */
void panel_auto_init(menu_t *menu);

/** @brief Open the next game of the plan and press A on its page. Call it after actions_update(), with the picture of the last frame. */
void panel_auto_poll(menu_t *menu);

/** @brief Say that the page starts a game now, and get the code ready that will press the buttons in it. */
void panel_auto_stage(bool goes_on);

/** @brief Change a copy of the exception handler, so that it goes to that code after each controller transfer. */
void panel_auto_lead(uint32_t *stub);

/** @brief Put that code into the memory of the console. Only just before the game starts. */
void panel_auto_install(void);

/** @brief For the view of a suspended game: its step, and state_file_err_t. */
void view_suspended_get_result(uint32_t *step, uint32_t *err);

/** @brief For the page of a game. 0 while it isn't complete, or PANEL_AUTO_PAGE_. */
uint32_t view_load_rom_get_page(void);

#define PANEL_AUTO_PAGE_DONE        (1 << 0)
#define PANEL_AUTO_PAGE_GOES_ON     (1 << 1)    // What A does
#define PANEL_AUTO_PAGE_USED        (1 << 2)
#define PANEL_AUTO_PAGE_EXISTS      (1 << 3)
#define PANEL_AUTO_PAGE_DAMAGED     (1 << 4)
#define PANEL_AUTO_PAGE_OTHER       (1 << 5)    // Of another version or ROM file
#define PANEL_AUTO_PAGE_NEWER_SAVE  (1 << 6)
#define PANEL_AUTO_PAGE_FAILURE     (1 << 7)    // A message about a failure
#define PANEL_AUTO_PAGE_QUESTION    (1 << 8)

#endif

#endif // PANEL_AUTO_H__
