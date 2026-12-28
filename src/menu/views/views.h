/**
 * @file views.h
 * @brief Declarations for all menu view modules and their display/init functions.
 * @ingroup menu
 *
 * This header provides prototypes for all view initialization and display routines used in the menu system.
 */

#ifndef VIEWS_H__
#define VIEWS_H__

#include <stdint.h>

#include "../ui_components.h"
#include "../menu_state.h"
#include "../save_history.h"

/**
 * @addtogroup view
 * @{
 * @brief Menu view modules and their interface functions.
 */

/**
 * @brief Initialize the startup view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_startup_init(menu_t *menu);

/**
 * @brief Display the startup view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_startup_display(menu_t *menu, surface_t *display);

/** @brief Saves the state of a game that was just suspended. */
void view_suspended_init(menu_t *menu);
void view_suspended_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the browser view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_browser_init(menu_t *menu);

/**
 * @brief Display the browser view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_browser_display(menu_t *menu, surface_t *display);

/**
 * @brief Deinitialize the browser view, freeing all allocations.
 *
 * @param menu Pointer to the menu structure.
 */
void view_browser_deinit(menu_t *menu);

/**
 * @brief Let the player pick a file.
 *
 * @param menu Pointer to the menu structure.
 * @param picker What the file is for.
 * @param directory Folder to start in, created if it is missing.
 * @param current The file in use, selected if it is in that folder. NULL or empty for none.
 * @param return_mode Screen to go back to, a tab or the settings.
 */
void view_browser_pick(menu_t *menu, browser_picker_t picker, const char *directory, const char *current, menu_mode_t return_mode);

/** @brief Open the search from any tab. Closing it goes back there. An action of a context menu. */
void view_browser_open_search(menu_t *menu, void *arg);

void browser_playlist_perf_note_screensaver_logo_reload(uint32_t ms);

/**
 * @brief Initialize the file info view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_file_info_init(menu_t *menu);

/**
 * @brief Display the file info view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_file_info_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the system info view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_system_info_init(menu_t *menu);

/**
 * @brief Display the system info view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_system_info_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the image viewer view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_image_viewer_init(menu_t *menu);

/**
 * @brief Display the image viewer view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_image_viewer_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the text viewer view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_text_viewer_init(menu_t *menu);

/**
 * @brief Display the text viewer view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_text_viewer_display(menu_t *menu, surface_t *display);

/** @brief Open a manual from the current view, which B leads back to. Takes over the path. */
void view_manual_viewer_open (menu_t *menu, path_t *path);

/** @brief Read the pages that are needed next. Call it at the end of each frame. */
void view_manual_viewer_poll (menu_t *menu);

/** @brief Continue a read of the manual between two frames. */
void view_manual_viewer_continue (menu_t *menu);

/**
 * @brief Initialize the manual viewer view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_manual_viewer_init(menu_t *menu);

/**
 * @brief Display the manual viewer view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_manual_viewer_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the music player view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_music_player_init(menu_t *menu);

/**
 * @brief Display the music player view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_music_player_display(menu_t *menu, surface_t *display);

/** @brief Go on with the next song when one ends. Only for the screensaver, the view does it itself. */
void view_music_player_poll(menu_t *menu);

/**
 * @brief Initialize the credits view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_credits_init(menu_t *menu);

/**
 * @brief Display the credits view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_credits_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the settings view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_settings_init(menu_t *menu);

/**
 * @brief Display the settings view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_settings_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the RTC view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_rtc_init(menu_t *menu);

/**
 * @brief Display the RTC view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_rtc_display(menu_t *menu, surface_t *display);

/** @brief The saves on a real Controller Pak. */
void view_controller_pak_init(menu_t *menu);
void view_controller_pak_display(menu_t *menu, surface_t *display);

/** @brief The virtual paks, and the way back from one after a game. */
void view_virtual_paks_init(menu_t *menu);
void view_virtual_paks_display(menu_t *menu, surface_t *display);
void view_virtual_paks_deinit(menu_t *menu);

/** @brief The copies of earlier save files of a game. Open it with older_saves_open(). */
void view_older_saves_init(menu_t *menu);
void view_older_saves_display(menu_t *menu, surface_t *display);

/**
 * @brief Show the older saves of a game.
 *
 * @param title Name of the game.
 * @param back_mode The view to go back to.
 */
void older_saves_open(menu_t *menu, const game_save_t *save, const char *title, menu_mode_t back_mode);

/** @brief The players. Open it with one of the functions below. */
void view_players_init(menu_t *menu);
void view_players_display(menu_t *menu, surface_t *display);

/** @brief Ask who plays, and go on with the start of the menu after the answer. */
void players_open_question(menu_t *menu);
/** @brief For an entry of a menu: let somebody else play. */
void players_open_change(menu_t *menu, void *arg);
/** @brief For an entry of a menu: add, rename and delete players. */
void players_open_list(menu_t *menu, void *arg);

/** @brief Start a game with the save of another player. Open it with take_save_open(). */
void view_take_save_init(menu_t *menu);
void view_take_save_display(menu_t *menu, surface_t *display);

/** @brief Path of the save of a player for the open game. The caller frees it. */
typedef path_t *take_save_path_t(menu_t *menu, int player);

/** @brief Whether the current player has no save of the open game, or an unused one, and somebody else does. */
bool take_save_is_possible(menu_t *menu, take_save_path_t *get_path);
/** @param save The save of the current player. It has to stay there while the view is open. */
void take_save_open(menu_t *menu, take_save_path_t *get_path, const game_save_t *save, const char *title, menu_mode_t back_mode);

/** @brief The Controller Pak backups on the SD card. */
void view_pak_backups_init(menu_t *menu);
void view_pak_backups_display(menu_t *menu, surface_t *display);
void view_pak_backups_deinit(menu_t *menu);

/** @brief A Controller Pak file. Open it with pak_file_open(). */
void view_pak_file_init(menu_t *menu);
void view_pak_file_display(menu_t *menu, surface_t *display);
void view_pak_file_deinit(menu_t *menu);

/**
 * @brief Initialize the flashcart info view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_flashcart_info_init(menu_t *menu);

/**
 * @brief Display the flashcart info view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_flashcart_info_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the load ROM view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_load_rom_init(menu_t *menu);

/**
 * @brief Display the load ROM view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_load_rom_display(menu_t *menu, surface_t *display);

/** Of the UI clock, that a game has to stay selected before its page loads. Not between quick presses. */
#define PREPARE_PAGE_TICKS  6

/**
 * @brief Do one short step of loading the page of a game before it is opened.
 *
 * Call it once per frame while the game stays selected. This sets menu->load.rom_path.
 */
void view_load_rom_prepare(menu_t *menu, const char *path);

/** @brief Whether the page of the game that is selected in a list isn't complete yet. */
bool view_load_rom_is_preparing(void);

/**
 * @brief Prepare the page of a game that stays selected for a moment. For lists, once per frame after drawing.
 *
 * @param path The selected game, or NULL.
 * @param wait Something else has to be read first. What is prepared for this game stays.
 */
void view_load_rom_prepare_selected(menu_t *menu, const char *path, bool wait);

/** @brief Look for a game of the history or the favorites that was moved. Can take seconds. Returns false if it is gone. */
bool view_load_rom_find_moved(menu_t *menu, bookkeeping_item_t *item);

/**
 * @brief Write what a button starts, such as "Play with mod and 1 cheat".
 *
 * @param cheats How many are on, or -1 if there are some.
 */
void view_load_rom_describe_start(char *out, size_t size, bool mod, int cheats);

/** @brief Free the clip of the page. It starts again a moment after the page is drawn again. */
void view_load_rom_stop_clip(void);

/** @brief Drop what was prepared, and menu->load.rom_path with it. */
void view_load_rom_forget(menu_t *menu);

/**
 * @brief Read the page of menu->load.rom_path again, if it was freed while something covered it.
 *
 * Call it once per frame until it returns true, when the page can be shown with its box.
 */
bool view_load_rom_restore(menu_t *menu);

/** @brief Free a page that was prepared but isn't open. It is made again while the game is still selected. */
void view_load_rom_free_prepared(void);

/**
 * @brief Initialize the load disk view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_load_disk_init(menu_t *menu);

/**
 * @brief Display the load disk view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_load_disk_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the load emulator view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_load_emulator_init(menu_t *menu);

/**
 * @brief Display the load emulator view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_load_emulator_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the error view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_error_init(menu_t *menu);

/**
 * @brief Display the error view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_error_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the fault view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_fault_init(menu_t *menu);

/**
 * @brief Display the fault view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_fault_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the favorite view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_favorite_init(menu_t *menu);

/**
 * @brief Display the favorite view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_favorite_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the history view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_history_init(menu_t *menu);

/**
 * @brief Display the history view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_history_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the playtime leaderboard view.
 *
 * @param menu Pointer to the menu structure.
 */
/** @brief Choose a background picture by looking at it. */
void view_background_picker_init(menu_t *menu);
void view_background_picker_display(menu_t *menu, surface_t *display);
void view_background_picker_deinit(menu_t *menu);

/**
 * @brief Call it before the background in use is removed.
 *
 * Keeps the one in use as "Your own" if it could not be chosen again otherwise.
 *
 * @return false if it could not be kept. Then leave it in use.
 */
bool view_background_picker_keep_own(menu_t *menu);

/**
 * @brief Make the picture that is shown the user's own background. The old one is kept like above.
 *
 * @param file The picture, without the prefix of the card.
 * @param in_any_folder A PNG outside of /menu/backgrounds is enough to choose the old one again.
 */
void view_background_picker_use(menu_t *menu, const char *file, bool in_any_folder);

/** @brief The file of the background in use, also while it is being saved. */
const char *view_background_picker_get_file(menu_t *menu);

/** @brief Whether the open folder or playlist has something to show as covers. */
bool view_browser_can_be_grid(menu_t *menu);

/** @brief Whether the open folder or playlist is shown as covers. */
bool view_browser_is_grid(menu_t *menu);

/** @brief Select a game in the history, the favorites and the playtime list, where it is there. */
void view_history_select(const char *path);

/** @brief When one of these lists opens next, say that the selected game is gone from the card. */
void view_history_say_missing(void);

void view_playtime_init(menu_t *menu);

/**
 * @brief Display the playtime leaderboard view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_playtime_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the Discover tab.
 *
 * @param menu Pointer to the menu structure.
 */
void view_discover_init(menu_t *menu);

/**
 * @brief Initialize the view with games like another one. discover_open_similar() opens it.
 *
 * @param menu Pointer to the menu structure.
 */
void view_similar_init(menu_t *menu);

/**
 * @brief Display either of them.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_discover_display(menu_t *menu, surface_t *display);

/**
 * @brief Free what either of them holds.
 *
 * @param menu Pointer to the menu structure.
 */
void view_discover_deinit(menu_t *menu);

/** @brief False if there was not enough memory for it. */
bool view_discover_is_open(void);

/** @brief Free the covers of Discover. The next frame loads them again. */
void view_discover_free_covers(void);

/** @brief Open the page of a game of the library. B on it returns to the current view. */
void discover_open_game(menu_t *menu, int game);

/** @brief Check whether there are games to show for the ROM that is open. */
bool discover_has_similar(menu_t *menu);

/** @brief Show games like the ROM that is open. An action for a context menu. */
void discover_open_similar(menu_t *menu, void *arg);

/**
 * @brief Initialize the cheats editor view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_cheats_init(menu_t *menu);

/**
 * @brief Display the cheats editor view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_cheats_display(menu_t *menu, surface_t *display);

/**
 * @brief Initialize the archive browser view.
 *
 * @param menu Pointer to the menu structure.
 */
void view_extract_file_init(menu_t *menu);

/**
 * @brief Display the archive browser view.
 *
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_extract_file_display(menu_t *menu, surface_t *display);

/**
 * @brief Show an error message in the menu.
 *
 * @param menu Pointer to the menu structure.
 * @param error_message Error message to be displayed.
 */
void menu_show_error(menu_t *menu, const char *error_message);

/** @brief Name a damaged folder that was found since the last time, and say how to repair it. Returns false if there is none. */
bool menu_show_damaged_folder (menu_t *menu);

/** @brief Say that something can't be read, and name the damaged folder if that is why. */
void menu_show_card_error (menu_t *menu);

/**
 * @brief Show a message that isn't an error, then go on to the next screen.
 *
 * @param menu Pointer to the menu structure.
 * @param message The message.
 */
void menu_show_message(menu_t *menu, const char *message);

/** @brief Instead of what needs the list of games */
#define SAFE_START_NO_LIST  "A safe start doesn't read the list of your games.\n\nTurn the N64 off and on to use it."

/** @brief After a choice of music: say why nothing is heard if this is a safe start. */
void view_settings_tell_music_waits(menu_t *menu);

/** For errors that more than one screen shows. */
#define ERROR_TEXT_GAME_MISSING "This game is no longer on the SD card.\n\nCopy it to the card to play it."
#define ERROR_TEXT_CARD_READ    "The SD card can't be read.\n\nTurn the N64 off, take the card out, put it back in, and try again."
#define ERROR_TEXT_CARD_FULL    "The choice can't be saved.\n\nThe SD card may be full."
#define ERROR_TEXT_MEMORY       "There is not enough memory.\n\nTry again, or turn the N64 off and on."

/** @} */ /* view */

#endif // VIEWS_H__
