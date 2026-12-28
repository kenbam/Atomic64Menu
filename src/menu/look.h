/**
 * @file look.h
 * @brief Looks: other fonts, colors, shapes and places for the whole menu
 *
 * The views don't know which look is active. The shared components (ui_components.h) ask here, and
 * draw as before while no look is active (Classic). A look is a table and some drawing functions,
 * see looks/look_table.h.
 *
 * @ingroup menu
 */

#ifndef LOOK_H__
#define LOOK_H__

#include <libdragon.h>

#include "damage.h"
#include "menu_state.h"
#include "ui_components.h"

/** @brief The number of looks with Classic, which is 0. */
int look_count (void);
const char *look_name (int look);

/** @brief Without an Expansion Pak there is only Classic. */
bool look_can_change (void);

/**
 * @brief Switch to another look at once.
 *
 * @param theme The colors of Classic.
 * @return false if it can't be loaded. Then the menu has Classic, like always without an Expansion Pak.
 */
bool look_use (int look, int theme);

/** @brief Whether any look but Classic is active. */
bool look_is_active (void);

/** @brief Call it after each frame: loads the covers that were missing in it. */
void look_poll (menu_t *menu);

/** @brief Whether the look still has to load a cover that was drawn in this frame. */
bool look_covers_are_loading (void);

/**
 * @brief Between two frames: free memory that the menu only uses to look good or to be fast.
 *
 * Try again after each call. The first one frees what comes back by itself, such as the covers of the grid, the next one also the pictures of the look.
 *
 * @return false if there is nothing left to free.
 */
bool look_make_room (void);

/** @brief Whether somebody still needs the memory of look_make_room(). Only they may give it back. */
bool look_has_made_room (void);

/** @brief How often the pictures of a look were freed. What was recorded before may still draw them. */
int look_get_images_freed (void);

/** @brief The memory isn't needed any more. */
void look_made_room (void);

typedef enum {
    LOOK_PLAIN,         /**< All other screens: a page, with tabs or a title, and the controls */
    LOOK_LIST,          /**< A list of games, with the selected one next to it */
    LOOK_DISCOVER,      /**< Shelves */
    LOOK_GAME,          /**< The page of a game */
    LOOK_GRID,          /**< A list of games as covers. A plain screen if the look has nothing for it. */
    LOOK_SCREENS
} look_screen_t;

/** @brief Call it before ui_components_background_draw if the next screen isn't a plain one. */
void look_begin_screen (look_screen_t screen);

/** @brief The style on a plain page, for text that is laid out before the page is drawn. */
int look_page_style (int style);

/** @brief The selected entry of the next list is this folder. */
void look_set_folder (const char *directory, const char *name, int count);

/** @brief The song that plays, between the title and the bar with the time. Returns false if the look has nothing for it. */
bool look_draw_music (const char *name, float progress, bool is_playing);

/** @brief Call it before the message box of an error. */
void look_begin_error (void);

/** @brief Call it before the text of a dialog is laid out. */
void look_begin_dialog (void);

/** @brief The style of the selected choice in a dialog. */
int look_dialog_selected_style (void);

/** @brief Whether the components should draw a list, shelves or a game in the way of the look. */
bool look_is_screen (look_screen_t screen);

/** @brief A row of Discover */
typedef struct {
    char title[96];
    const uint16_t *games;     /**< In the library */
    int count, selected;
    char nothing[32];          /**< What to say when it is empty and selected */
    const char *nothing_more;  /**< A second line, or "" */
} look_shelf_t;

/** @brief The rows on the screen, which start with `first` */
void look_draw_shelves (const look_shelf_t *shelves, int count, int first, int selected);

/** @brief Somebody who plays, see player_tile.h */
typedef struct {
    int x, y, w, h;
    color_t color;
    const char *name;       /**< Empty while it is typed */
    bool is_new;            /**< It adds a player */
    bool is_named;          /**< The name belongs to the tile. If not, it is written next to it. */
    bool selected;
} look_player_t;

/** @brief Returns false if the look has nothing for it. */
bool look_draw_player (const look_player_t *player);

/** @brief The cartridges of other systems, drawn for a game without a cover. */
typedef enum {
    LOOK_CARTRIDGE_N64,
    LOOK_CARTRIDGE_NES,
    LOOK_CARTRIDGE_SNES,
    LOOK_CARTRIDGE_GAME_BOY,
    LOOK_CARTRIDGE_GAME_BOY_COLOR,
    LOOK_CARTRIDGE_MASTER_SYSTEM,
    LOOK_CARTRIDGE_GAME_GEAR,
} look_cartridge_t;

/** @brief The shape for a height of `w` times look_cartridge_height(). Works in Classic too. Returns the empty part of its label. */
area_t look_draw_cartridge (look_cartridge_t cartridge, float x, float bottom, float w, color_t shell, color_t label);
float look_cartridge_height (look_cartridge_t cartridge);

/** @brief For the page of a game. Texts can be empty, but not NULL. */
typedef struct {
    int game;               /**< In the library, or -1 */
    const char *title;
    const char *played;     /**< "Played 3d ago, 12 h" */
    const char *sessions;   /**< The last ones, in lines with a date, a tab and the time. NULL if they aren't known */
    bool is_favorite;
    const char *place;      /**< "Suspended Dec 26, 5:33 PM". Shown where the play sessions are, if the look has them */
    const char *chosen;     /**< "Virtual pak 2" */
    const char *genre, *text;   /**< For what is not in the library, can be NULL */
    bool is_emulated;       /**< These are only for such a game. The genre is the name of the system. */
    const char *problem;    /**< Why it can't start, or NULL */
    const char *keys;       /**< "C◀: Y  C▲: X" in lines, can be NULL */
    look_cartridge_t cartridge;
    const surface_t *art;   /**< NULL for the cover from the library */
    bool is_photo;          /**< The art is not the front of the box */
    const char *const *buttons;
    int button_count, button_selected;
} look_game_t;

/** @brief Returns where the art is, for what starts from there. */
component_rect_t look_draw_game (const look_game_t *game);

/* For the components. Only while a look is active. */
void look_draw_background (void);
void look_draw_frame (bool tabbed);
void look_draw_tabs (const char **names, int count, int selected);
/** @brief For a page that draws all of the screen itself and still shows its controls. */
void look_draw_no_background (void);
void look_draw_title (const char *text);
void look_draw_dialog (area_t area);
void look_draw_selection (area_t area);
/** @brief Returns false if the look has nothing for it. */
bool look_draw_scrollbar (area_t bar, area_t knob);
void look_draw_query (const char *text);
bool look_has_steady_rows (void);
bool look_has_selection (void);         /**< Or rows are marked with a plain color */
#define LOOK_KEYS_HEIGHT    (20)
/** @brief Draw the controls of a dialog, "A: Delete   B: Cancel", in the middle of `width`. Returns how wide they are. */
int look_draw_keys (const char *text, int x, int y, int width, bool measure);
/** @brief Lines with one or two keys: "Z: Pause  A: Fire". Returns the height. */
int look_draw_key_table (const char *text, int x, int y, int width, int text_color, bool measure);
/** @brief Notes the controls, "A: Open | B: Back". canvas_show() draws them, so it does nothing on a screen without the canvas. */
void look_draw_actions (const char *text);
void look_draw_status (const char *text);
/** @brief Instead of the clock or the position in a list. */
void look_draw_note (const char *text, bool warning, bool is_welcome);
void look_draw_list (int count, int selected, list_get_row_t get_row, void *arg);
/** @brief In place of the list when there is nothing in it. What to do about it comes after an empty line. */
void look_draw_empty (const char *text);
void look_draw_letter (char letter);

/** @brief Returns false if the look has no screen of its own for this. */
bool look_draw_launch (float progress, const char *title);

/** @brief A game or folder in the grid. Texts can be empty, but not NULL. */
typedef struct {
    const char *name, *note, *detail;
    const char *kind;           /**< Of a game without a cover: "NES" */
    component_rect_t place;     /**< Of the tile */
    component_rect_t cover;     /**< Without a width if there is none. A folder has four of them in one picture. */
    const surface_t *image;     /**< Of the cover, NULL if there is none */
    int game;                   /**< In the library, or -1. Only of the selected one, unless the look draws the cover too. */
    bool is_folder, is_selected, is_loading;
    /* For looks that draw the cover too */
    int index;                  /**< In the list */
    bool is_gone;               /**< No longer on the card */
    bool is_new;                /**< The first frame of this page */
} look_grid_tile_t;

/** @brief Where a tile stands. The selected one is `grow` wider. */
component_rect_t look_get_grid_place (int column, int row, int width, int height, int grow);
/** @brief The parts of a tile behind the cover, or the ones over it. The caller draws the cover, unless look_draws_whole_grid(). */
void look_draw_grid_tile (const look_grid_tile_t *tile, bool over);
/** @brief Whether the look does all of it: the covers and the letter while scrolling fast */
bool look_draws_whole_grid (void);
bool look_has_grid_letter (void);
void look_draw_grid_position (int selected, int count, int page, int pages);

#endif /* LOOK_H__ */
