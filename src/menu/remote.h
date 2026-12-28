/**
 * @file remote.h
 * @brief Control of the menu over USB for tests on a console, built only with FEATURE_PERF_TRACE
 * @ingroup menu
 */

#ifndef REMOTE_H__
#define REMOTE_H__

#ifdef FEATURE_PERF_TRACE

#include <libdragon.h>

/** @brief Add a line of a test script: press, wait, mark or shot, as in tools/emulator but without the stick, or draw all/changes.
 *
 * "open /folder/game.z64" opens the page of a game from any tab, "start /folder/game.z64" presses A if
 * "open" opened the page of this game. "expect BROWSER" ends the script if another view is open, and so does a button that
 * doesn't exist. */
void remote_add_step (const char *line);

/** @brief The page of a game is open. Tests print the path, and "start" compares it. */
void remote_page_opened (const char *path);

/** @brief The button of the page that A presses, for the line that "start" prints. */
void remote_page_button (const char *text);

/** @brief The path of the game whose page the script wants to open, or NULL. The caller frees it. */
char *remote_take_page (void);

/** @brief The song that the script wants to hear, or NULL. The caller frees it. */
char *remote_take_song (void);

/** @brief End the script and mark its numbers as not valid. */
void remote_fail (const char *reason);

/** @brief Go one frame further. Call it once per frame after pad_update. */
void remote_update (void);

/** @brief Stop here if the card is locked. A test must not add to the owner's play time, or let a game write to a pak. */
void remote_stop_before_game (void);

/** @brief The work for a frame is done. Call it at the end of the main loop. */
void remote_end_frame (void);

/** @brief The step with this name is done. A frame that took too long prints what its steps took. */
void remote_end_step (const char *name);

/** @brief As debugf(), but during a script the line is only sent at the next mark. Sending one takes about 7 ms. */
void remote_note (const char *format, ...) __attribute__((format(printf, 1, 2)));

/** @brief A song was loaded. Its line comes with the next mark, because the first song loads before anybody listens. */
void remote_song (const char *path, int hz, int channels);

/** @brief The view that draws this frame. A test prints them, so that one sees if its script went somewhere else. */
void remote_in_view (const char *name);

/** @brief As the joypad functions, but with the buttons of the script in controller 1. */
joypad_buttons_t remote_get_buttons (joypad_port_t port);
joypad_buttons_t remote_get_buttons_pressed (joypad_port_t port);
joypad_8way_t remote_get_direction (joypad_port_t port, joypad_2d_t axes);
void remote_ignore_held (void);

#else

#include "pad.h"

#define remote_update()                         ((void)0)
#define remote_end_frame()                      ((void)0)
#define remote_end_step(name)                   ((void)(name))
#define remote_stop_before_game()               ((void)0)
#define remote_note(...)                        ((void)0)
#define remote_song(path, hz, channels)         ((void)0)
#define remote_in_view(name)                    ((void)(name))
#define remote_page_opened(path)                ((void)(path))
#define remote_page_button(text)                ((void)(text))
#define remote_get_buttons(port)                pad_get_buttons(port)
#define remote_get_buttons_pressed(port)        pad_get_buttons_pressed(port)
#define remote_get_direction(port, axes)        pad_get_direction(port, axes)
#define remote_ignore_held()                    pad_ignore_held()

#endif

#endif /* REMOTE_H__ */
