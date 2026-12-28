/**
 * @file ui_components.h
 * @brief Menu Graphical User Interface Components
 * @ingroup menu
 */

#ifndef UI_COMPONENTS_H__
#define UI_COMPONENTS_H__

#include <libdragon.h>
#include "box_pack.h"
#include "canvas.h"
#include "menu_state.h"
#include "fonts.h"
#include "game_name.h"
#include "game_type.h"
#include "png_decoder.h"


/** 
 * @brief File image Enumeration.
 * 
 * Enumeration for different types of file images used in the user interface.
 */
typedef enum {
    IMAGE_BOXART_FRONT,    /**< Boxart image from the front */
    IMAGE_BOXART_BACK,     /**< Boxart image from the back */
    IMAGE_BOXART_TOP,      /**< Boxart image from the top */
    IMAGE_BOXART_BOTTOM,   /**< Boxart image from the bottom */
    IMAGE_BOXART_LEFT,     /**< Boxart image from the left side */
    IMAGE_BOXART_RIGHT,    /**< Boxart image from the right side */
    IMAGE_GAMEPAK_FRONT,   /**< GamePak image from the front */
    IMAGE_GAMEPAK_BACK,    /**< GamePak image from the back */
    IMAGE_BOX_FRONT,       /**< Larger scans of all sides, for the 3D box only */
    IMAGE_BOX_BACK,
    IMAGE_BOX_TOP,
    IMAGE_BOX_LEFT,
    IMAGE_BOX_RIGHT,
    IMAGE_THUMBNAIL,       /**< File image thumbnail */
    IMAGE_TYPE_END         /**< List end marker */
} file_image_type_t;

/** 
 * @brief File information Structure.
 * 
 * Structure with file information displayed used in the user interface.
 */
typedef struct {
    bool directory;                     /**< Directory rather than a file */
    bool writeable;                     /**< File is writeable */
    bool encrypted;                     /**< File is encrypted */
    time_t mtime;                       /**< Last modification time */
    uint64_t size;                      /**< File size in bytes */
    uint64_t compressed;                /**< File size in bytes while compressed */
    uint32_t crc32;                     /**< Checksum for compressed files */
} file_info_t;

/**
 * @brief Rectangular UI region in screen coordinates.
 */
typedef struct {
    int x;
    int y;
    int width;
    int height;
} ui_region_t;

/**
 * @brief Draw a box component.
 * 
 * @param x0 Starting x-coordinate.
 * @param y0 Starting y-coordinate.
 * @param x1 Ending x-coordinate.
 * @param y1 Ending y-coordinate.
 * @param color Color of the box.
 */
void ui_components_box_draw(int x0, int y0, int x1, int y1, color_t color);

/**
 * @brief Draw a border component.
 * 
 * @param x0 Starting x-coordinate.
 * @param y0 Starting y-coordinate.
 * @param x1 Ending x-coordinate.
 * @param y1 Ending y-coordinate.
 */
void ui_components_border_draw(int x0, int y0, int x1, int y1);

/**
 * @brief Draw the layout component with tabs.
 */
void ui_components_layout_draw_tabbed(void);

/**
 * @brief Draw the layout component.
 */
void ui_components_layout_draw(void);

/**
 * @brief Configure semi-transparent panel drawn behind the main content area.
 *
 * @param enabled Whether the panel is enabled.
 * @param alpha Alpha value (0-255).
 */
void ui_components_set_text_panel(bool enabled, uint8_t alpha);

/**
 * @brief Apply one of the built-in UI themes.
 *
 * @param theme_id Theme identifier (0..N).
 */
void ui_components_set_theme(int theme_id);

/**
 * @brief Get current UI theme identifier.
 *
 * @return int Theme identifier.
 */
int ui_components_get_theme(void);

/**
 * @brief Get current theme display name.
 *
 * @param theme_id Theme identifier.
 * @return const char* Theme name.
 */
const char *ui_components_theme_name(int theme_id);

/**
 * @brief Get number of available built-in UI themes.
 *
 * @return int theme count.
 */
int ui_components_theme_count(void);

/** @brief Get the current theme's highlight color for selections. */
color_t ui_components_get_highlight_color(void);

/**
 * @brief Get themed color used for file list highlight.
 *
 * @return color_t highlight color.
 */
color_t ui_components_file_list_highlight_color(void);

/** @brief Get themed color of the part of a progress bar that is done. */
color_t ui_components_get_progress_color(void);

/** @brief Mark the selected row of a list, in the way of the look. */
void ui_components_selected_row_draw(int x0, int y0, int x1, int y1);

/** @brief The style of a text in the selected row, which is dark on the light bar of some looks. */
menu_font_style_t ui_components_selected_row_style(menu_font_style_t style);

/** @brief Get themed color of the bars in a list. */
color_t ui_components_list_bar_color(bool selected);

/**
 * @brief Get themed color used for context menu highlight.
 *
 * @return color_t highlight color.
 */
color_t ui_components_context_menu_highlight_color(void);

/**
 * @brief Draw a progress bar component.
 * 
 * @param x0 Starting x-coordinate.
 * @param y0 Starting y-coordinate.
 * @param x1 Ending x-coordinate.
 * @param y1 Ending y-coordinate.
 * @param progress Progress value (0.0 to 1.0).
 */
void ui_components_progressbar_draw(int x0, int y0, int x1, int y1, float progress);

/**
 * @brief Draw a seek bar component.
 * 
 * @param progress Progress value (0.0 to 1.0).
 */
void ui_components_seekbar_draw(float progress);

/**
 * @brief Draw a loader component.
 * 
 * @param position Position value (0.0 to 1.0).
 * @param msg Message to display, truncated to 30 characters.
 */
void ui_components_loader_draw(float progress, const char *msg);

/**
 * @brief Draw the cartridge of a game, sliding into the console while it loads.
 *
 * @param progress Progress from 0.0 to 1.0.
 * @param title Text below it, on one line.
 * @param label Picture on the cartridge, or NULL.
 */
void ui_components_launch_draw(float progress, const char *title, surface_t *label);

/**
 * @brief Draw a scrollbar component.
 * 
 * @param x Starting x-coordinate.
 * @param y Starting y-coordinate.
 * @param width Width of the scrollbar.
 * @param height Height of the scrollbar.
 * @param position Current position.
 * @param items Total number of items.
 * @param visible_items Number of visible items.
 */
void ui_components_scrollbar_draw(int x, int y, int width, int height, int position, int items, int visible_items);

/**
 * @brief Draw a list scrollbar component.
 * 
 * @param position Current position.
 * @param items Total number of items.
 * @param visible_items Number of visible items.
 */
void ui_components_list_scrollbar_draw(int position, int items, int visible_items);

/**
 * @brief Draw a dialog component.
 * 
 * @param width Width of the dialog.
 * @param height Height of the dialog.
 */
void ui_components_dialog_draw(int width, int height);

/**
 * @brief Escape text so rdpq_text can draw it. Color codes such as "^02" are kept.
 *
 * The functions below that take a format string already do this.
 *
 * @param text Text that may contain "$" or "^".
 * @return char* Copy to free after use, or NULL if the text can be drawn as it is.
 */
char *ui_components_text_escape(const char *text);

/**
 * @brief Draw a message box component.
 * 
 * @param fmt Format string for the message.
 * @param ... Additional arguments for the format string.
 */
void ui_components_messagebox_draw(char *fmt, ...);

/** @brief Show a frame with only a message, before work that takes seconds. */
void ui_components_messagebox_show(char *text);

/**
 * @brief Get the main content region for a screen.
 *
 * @param tabbed Whether the screen has top tabs.
 * @param top_padding Extra top inset inside the content region.
 * @param bottom_padding Extra bottom inset inside the content region.
 * @return ui_region_t Region bounds.
 */
ui_region_t ui_components_content_region_get(bool tabbed, int top_padding, int bottom_padding);

/**
 * @brief Draw text inside an explicit region.
 *
 * @param region Destination region.
 * @param style Font style.
 * @param fmt Format string for the text.
 * @param ... Additional arguments for the format string.
 */
void ui_components_text_draw_in_region(const ui_region_t *region, menu_font_style_t style, char *fmt, ...);

/**
 * @brief Draw the main text component.
 * 
 * @param style The font style.
 * @param align Horizontal alignment.
 * @param valign Vertical alignment.
 * @param fmt Format string for the text.
 * @param ... Additional arguments for the format string.
 */
void ui_components_main_text_draw(menu_font_style_t style, rdpq_align_t align, rdpq_valign_t valign, char *fmt, ...);

/**
 * @brief Draw the title of a screen on one line. A name that is too long is cut.
 *
 * @param text The title.
 */
void ui_components_title_draw(const char *text);

/**
 * @brief Draw the actions bar text component.
 * 
 * @param style The font style.
 * @param align Horizontal alignment.
 * @param valign Vertical alignment.
 * @param fmt Format string for the text.
 * @param ... Additional arguments for the format string.
 */
void ui_components_actions_bar_text_draw(menu_font_style_t style, rdpq_align_t align, rdpq_valign_t valign, char *fmt, ...);

/** @brief Show a short text instead of the date and time, for some seconds from when it is drawn first. */
void ui_components_actions_bar_set_note(const char *text);

/** @brief A note after a game. Friday Night prints it on a slip. */
void ui_components_actions_bar_set_welcome(const char *text);

/** @brief The same in yellow, for what can cost a save. */
void ui_components_actions_bar_set_warning(const char *text);

/** @brief Whether a note is still on the screen or waits for it. */
bool ui_components_actions_bar_has_note(void);

/** @brief The same for a warning. */
bool ui_components_actions_bar_has_warning(void);

/** @brief Draw this text on a screen of a look that has no date and time. Nothing if there is none. */
void ui_components_actions_bar_note_draw(void);

/** @brief Draw the date and time in the middle of the actions bar. Nothing without a clock. */
void ui_components_actions_bar_clock_draw(time_t now);

/**
 * @brief Initialize the background component.
 * 
 * @param cache_location Location of the cache.
 * @param pictures Folder with the pictures one can choose.
 * @param use_own Show the user's own background. Without it, there is none until the user chooses one.
 */
void ui_components_background_init(const char *cache_location, const char *pictures, bool use_own);

/**
 * @brief Free the background component resources.
 */
void ui_components_background_free(void);

/** @brief Show another background until ui_components_background_reload_cache. */
void ui_components_background_replace_image_temporary(surface_t *image);
/**
 * @brief Make the temporary background the user's own.
 *
 * It is saved in the next frames, and then takes the place of the old one. See ui_components_background_save_failed.
 *
 * @param keep_old Move the old one to the pictures one can choose.
 * @param save_name See own_background_swap().
 */
void ui_components_background_keep(bool keep_old, bool (*save_name)(void *arg, bool is_new), void *arg);
/** @brief Check if the user's own background is not on the card yet. */
bool ui_components_background_is_saving(void);
/** @brief Don't return before it is. */
void ui_components_background_finish_save(void);
/** @brief Show no picture until ui_components_background_reload_cache. */
void ui_components_background_hide(void);
/** @brief Show no picture from now on. */
void ui_components_background_remove(void);
/** @brief Check once if the user's own background could not be saved. */
bool ui_components_background_save_failed(void);
bool ui_components_background_has_image(void);
/** @brief Check if the user has a background on the card, even if it could not be loaded. */
bool ui_components_background_exists(void);
/** @brief Move the file of the user's own background to the pictures one can choose. False if it is still in its place. */
bool ui_components_background_move_to_pictures(void);
/** @brief Check if the user's own background is shown, not one of a playlist. */
bool ui_components_background_is_main(void);
/** @brief Check if a playlist's background is shown or being read. */
bool ui_components_background_is_temporary(void);
/** @brief Start to load a playlist's background. While a look is active, it comes with Classic. False if only the PNG is there. */
bool ui_components_background_load_temporary_cached(const char *source_path);
/** @brief Start to decode the PNG of a playlist's background. A look needs the memory itself, so there it can be refused with PNG_ERR_OUT_OF_MEM. */
png_err_t ui_components_background_decode(char *source_path, png_callback_t *callback);
/** @brief Check if the last one couldn't be read to the end. */
bool ui_components_background_load_failed(void);
void ui_components_background_save_temporary_cache(const char *source_path);
/** @brief Go back to the user's own background. While a look is active, which doesn't show it, nothing is loaded. */
void ui_components_background_reload_cache(void);
/** @brief A look was chosen. It doesn't show the backgrounds, so ui_components_background_poll gives their memory back in 3 seconds. */
void ui_components_background_keep_a_moment(void);
/** @brief Load the background of the playlist or the user's own again after a look. Nothing happens if one is there. */
void ui_components_background_restore(void);

typedef enum {
    UI_BACKGROUND_VISUALIZER_BARS = 0,
    UI_BACKGROUND_VISUALIZER_PULSE_WASH = 1,
    UI_BACKGROUND_VISUALIZER_SUNBURST = 2,
    UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE = 3,
} ui_background_visualizer_style_t;

/**
 * @brief Enable or disable animated visualizer background mode.
 *
 * When enabled, an animated bar visualizer is drawn instead of the cached background image.
 *
 * @param enabled True to enable visualizer background mode.
 */
void ui_components_background_set_visualizer(bool enabled);
void ui_components_background_set_visualizer_style(int style);
void ui_components_background_set_visualizer_intensity(int intensity);
void ui_components_set_selected_row_shimmer(bool enabled);

/** @brief Read or save an image a bit further. Call it between frames, it uses the SD card. */
void ui_components_background_poll(void);

/** @brief Check if the visualizer is on. */
bool ui_components_background_is_animated(void);

/** @brief Check if an image is being read or saved. */
bool ui_components_background_is_busy(void);

/**
 * @brief Draw the background component.
 */
void ui_components_background_draw(void);

/** @brief Draw Bars, Sunburst or Oscilloscope over the whole screen, with nothing behind it. It works in all looks and doesn't depend on the settings. */
void ui_components_visualizer_draw(ui_background_visualizer_style_t style);

/** @brief Darken a part of the visualizer that was just drawn, much faster than blending. False if there is none that can do it. */
bool ui_components_background_darken(int x0, int y0, int x1, int y1, uint8_t alpha);

/** @brief The colors of the shared parts */
typedef struct {
    color_t border;
    color_t progress_done;
    color_t progress_bg;
    color_t scrollbar_bg;
    color_t scrollbar_inactive;
    color_t scrollbar_position;
    color_t dialog_bg;
    color_t file_list_highlight;
    color_t context_menu_highlight;
    color_t tab_inactive_border;
    color_t tab_active_border;
    color_t tab_inactive_bg;
    color_t tab_active_bg;
} ui_theme_palette_t;

/** @brief Use other colors than those of a theme. */
void ui_components_set_palette(const ui_theme_palette_t *palette);

/** @brief One row of a list. The texts are drawn as they are, without styles. */
typedef struct {
    char text[GAME_NAME_LENGTH];
    menu_font_style_t style;
    char note[GAME_VERSION_LENGTH];     /**< In gray after the text */
    char detail[16];                    /**< At the right edge */
    menu_font_style_t detail_style;
    float bar;                          /**< Width of a bar behind the text, 0 to 1 */
    int game;                           /**< In the library, or -1. Only looks need it. */
    const game_system_t *system;        /**< Of an emulated game or the name of a folder, or NULL */
    bool is_folder;
} list_row_t;

/** @brief Fill a row. It is empty before, with the default styles. */
typedef void (*list_get_row_t)(void *arg, int index, list_row_t *row);

/**
 * @brief Draw a list in the frame of a tab.
 *
 * @param top Where the list starts on the screen, 0 for right below the tabs.
 * @param count Number of rows.
 * @param selected Index of the selected row, -1 for none.
 * @param get_row Called for each row that is visible.
 * @param arg For get_row.
 */
void ui_components_list_draw(int top, int count, int selected, list_get_row_t get_row, void *arg);

/** @brief Say why a list is empty. What to do about it comes after an empty line. */
void ui_components_list_draw_empty(const char *text);

/** @brief Show a letter next to the scroll bar of a list, to find something while it scrolls fast. `top` is the space above the list. */
void ui_components_list_draw_letter(char letter, int top, int count, int selected);

/**
 * @brief Context menu structure.
 */
typedef struct component_context_menu {
    int row_count; /**< Number of rows in the context menu */
    int row_selected; /**< Index of the selected row */
    bool hide_pending; /**< Flag to indicate if hiding is pending */
    struct component_context_menu *parent; /**< Pointer to the parent context menu */
    struct component_context_menu *submenu; /**< Pointer to the submenu */
    const char *title; /**< Shown above the rows if it is not NULL. A submenu gets the text of its row. */
    int (*get_default_selection)(menu_t *menu); /**< Optional function to get the default selected row */
    /** Optional. Shows what a row does while it is selected, without changing a setting: it gets the argument of
     *  the row, and that of the default selection when the menu closes without a choice. */
    void (*preview)(menu_t *menu, void *arg);
    struct {
        const char *text; /**< Text of the menu item. One without action and submenu is gray and can't be selected. */
        void (*action)(menu_t *menu, void *arg); /**< Action function for the menu item */
        void *arg; /**< Argument for the action function */
        struct component_context_menu *submenu; /**< Pointer to the submenu */
    } list[]; /**< List of menu items */
} component_context_menu_t;

#define COMPONENT_CONTEXT_MENU_LIST_END { .text = NULL } /**< End marker for the context menu list */

/**
 * @brief Initialize the context menu component.
 * 
 * @param cm Pointer to the context menu structure.
 */
void ui_components_context_menu_init(component_context_menu_t *cm);

/**
 * @brief Show the context menu component.
 * 
 * @param cm Pointer to the context menu structure.
 */
void ui_components_context_menu_show(component_context_menu_t *cm);

/**
 * @brief Process the context menu component.
 * 
 * @param menu Pointer to the menu structure.
 * @param cm Pointer to the context menu structure.
 * @return True if the context menu was processed, false otherwise.
 */
bool ui_components_context_menu_process(menu_t *menu, component_context_menu_t *cm);

/**
 * @brief Draw the context menu component.
 * 
 * @param cm Pointer to the context menu structure.
 */
void ui_components_context_menu_draw(component_context_menu_t *cm);

/**
 * @brief Box Art Structure.
 */
typedef struct component_boxart {
    bool loading; /**< Flag to indicate if the box art is loading */
    surface_t *image; /**< The image, NULL while loading and when it could not be loaded */
    char *path; /**< Path of the PNG file */
    bool is_scan; /**< A side of the 3D box, always from the pack */
    bool is_packed; /**< From the pack of boxes */
    box_pack_entry_t packed; /**< Where it is there */
    surface_t reserved; /**< Memory that was taken for it before it loads, or without a buffer */
    bool try_again; /**< The card could not be read, or there was not enough memory */
} component_boxart_t;

/**
 * @brief Look for an image in the pack of boxes, see box_pack.h.
 *
 * @param directory The one with the images of the game
 * @param entry Only valid after FILE_FOUND, may be NULL
 */
file_state_t ui_components_boxart_find_packed(const char *storage_prefix, const char *directory, file_image_type_t view, box_pack_entry_t *entry);

/**
 * @brief Find the box art of a game and start loading it.
 * 
 * @param storage_prefix Prefix for the storage location.
 * @param game_code Game code for the box art.
 * @param rom_title Title of the ROM (may be NULL). If used, it is sanitized for filesystem safety.
 * @param current_image_view Current image view type.
 * @return Pointer to the initialized box art component, or NULL when there is no image.
 */
component_boxart_t *ui_components_boxart_init(const char *storage_prefix, uint64_t check_code, const char *game_code, const char *rom_title, file_image_type_t current_image_view);

/** @brief Take the memory of a large image that is not loaded yet. Returns false if there is no piece that large. */
bool ui_components_boxart_reserve(component_boxart_t *b);

/** @brief Whether enough memory is free for what else the 3D box needs. The large images are only loaded if this much stays. `more` bytes are asked for on top. */
bool ui_components_boxart_has_reserve(size_t more);

/** @brief Whether the memory is enough for one more of the large images of the 3D box, which takes this many bytes. */
bool ui_components_boxart_has_room_for_scan(size_t bytes);

/** @brief The same in steps, because each one can read the card. */
typedef struct {
    uint64_t check_code;
    char game_code[4];
    char title[21];
    file_image_type_t image;
    int step;
    char *directory;
    bool failed;
} boxart_search_t;

/** @brief Start to look for an image. Go on until it is found, or cancel it. */
void ui_components_boxart_search_start(boxart_search_t *search, uint64_t check_code, const char *game_code, const char *rom_title, file_image_type_t image);

/** @brief Returns false when it is done, with the image in `boxart` if there is one. */
bool ui_components_boxart_search_continue(boxart_search_t *search, const char *storage_prefix, component_boxart_t **boxart);

void ui_components_boxart_search_cancel(boxart_search_t *search);

/** @brief After ui_components_boxart_init returned NULL: the card could not be read or the queue was full, so there may be an image. */
bool ui_components_boxart_try_later(void);

/**
 * @brief Find the box art of a game for an emulator and start loading it.
 *
 * It has the name of the game: `Game.png` next to `Game.nes`, or /menu/metadata/nes/Game.png.
 *
 * @param places Where to look, some of BOXART_PLACES. Looking for a file reads the whole folder, so the grid looks in one per frame.
 */
component_boxart_t *ui_components_boxart_init_file(const char *storage_prefix, const char *game_path, int places);

#define BOXART_NEXT_TO_GAME     (3)     /**< The PNG and its .nimg */
#define BOXART_IN_METADATA      (12)
#define BOXART_PLACES           (BOXART_NEXT_TO_GAME | BOXART_IN_METADATA)

/** @brief Whether another image can wait to be loaded. Without room, ui_components_boxart_init finds none. */
bool ui_components_boxart_has_room(void);

/**
 * @brief Load the next waiting box art. Reads the SD card, so call it between frames.
 */
void ui_components_boxart_poll(void);

/** @brief Stop keeping the image that was used the longest time ago. Returns false if none is kept. */
bool ui_components_boxart_forget_oldest(void);

/** @brief Get the part of the screen that an image covers. `b` may be NULL. */
void ui_components_boxart_get_area(const component_boxart_t *b, int *x, int *y, int *width, int *height);

/** @brief A part of the screen */
typedef struct {
    float x;
    float y;
    float width;
    float height;
} component_rect_t;

/** @brief Get where the box art goes that a cover of the grid was made from. */
component_rect_t ui_components_boxart_get_cover_area(const surface_t *cover);

/**
 * @brief Let the next view move a cover from its place on the screen to where that view has it.
 *
 * @param image Cover to show until the view has a better image. It must stay valid until
 *              ui_components_cover_move_stop. May be NULL.
 * @param from Where it is now
 */
void ui_components_cover_move_start(surface_t *image, component_rect_t from);

/** @brief End the move at once and forget the image. */
void ui_components_cover_move_stop(void);

/** @brief Get the image given to ui_components_cover_move_start. It stays available after the move. */
surface_t *ui_components_cover_move_get_image(void);

/**
 * @brief Get where to draw the cover in this frame.
 *
 * @param place Where it ends up. Changed to where it is now.
 * @return false when the cover does not move
 */
bool ui_components_cover_move_update(component_rect_t *place);

/** @brief Draw an image over a part of the screen. */
void ui_components_image_draw_scaled(surface_t *image, component_rect_t place);

/**
 * @brief Free the box art component resources.
 * 
 * @param b Pointer to the box art component.
 */
void ui_components_boxart_free(component_boxart_t *b);

/**
 * @brief Draw the box art component.
 * 
 * @param b Pointer to the box art component.
 */
void ui_components_boxart_draw(component_boxart_t *b);

/**
 * @brief Draw the tabs component.
 * 
 * @param text Array of tab labels.
 * @param count Number of tabs.
 * @param selected Index of the selected tab.
 * @param width Width of the tabs.
 */
void ui_components_tabs_draw(const char **text, int count, int selected, float width);

/**
 * @brief Draw the common part of the tabs component.
 * 
 * @param selected Index of the selected tab.
 */
void ui_components_tabs_common_draw(int selected);

/**
 * @brief Draw a value editor component.
 * 
 * @param header_text Array of header text for the values.
 * @param value_text Array of value text to be displayed.
 * @param count Number of values.
 * @param selected Index of the selected value.
 * @param width_adjustment Negative width adjustment of each value box.
 */
void ui_component_value_editor(const char **header_text, const char **value_text, int count, int selected, float width_adjustment);

/**
 * @brief Draw the file info component.
 * 
 * @param filename Name of the file for which to show the information.
 * @param info Metadata information of the file to be displayed.
 */
void ui_components_file_info_draw (char* filename, file_info_t *info);

#endif /* UI_COMPONENTS_H__ */
