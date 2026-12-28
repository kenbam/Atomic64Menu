/**
 * @file look_table.h
 * @brief What makes a look
 *
 * A look is one file with one look_t. Everything that is NULL or 0 has a default. The drawing
 * functions get places and draw with canvas_* and the functions of look_draw.h, never with rdpq
 * directly. Keep the state that a picture depends on in the data for canvas_custom.
 *
 * @ingroup menu
 */

#ifndef LOOK_TABLE_H__
#define LOOK_TABLE_H__

#include "../look.h"

/** @brief Text colors: 0 to STL_GRAY are for text on PANEL_PAGE and PANEL_DIALOG, STL_DARK is for text on something bright. STL_INK is not one of them. */
#define LOOK_COLORS_MAX     (STL_INK)
#define LOOK_IMAGES_MAX     (6)

/** @brief A box: left, top, width, height */
typedef struct { int16_t x, y, w, h; } box_t;

/** @brief How a text looks. The font is a place in look_t.fonts, the color a place in look_t.colors. */
typedef struct {
    uint8_t font, color;
    rdpq_align_t align;
    bool upper;             /**< All in capitals */
    int8_t spacing;         /**< Added between lines */
} type_t;
#define LOOK_TYPE(font_, color_, ...) { .font = font_, .color = color_, __VA_ARGS__ }

/** @brief A row of a list that is being drawn. The function can change it for the text that follows. */
typedef struct {
    float x, y, w, h;
    float out;              /**< How far the selected row has come out, 0 to 1, a bit more on the way */
    float bar;              /**< Share of the most played game, 0 to 1 */
    int game;               /**< In the library, or -1 */
    const char *name;
    bool selected;
    bool is_folder;
    bool moves;             /**< The list is scrolling: leave out what nobody sees */
    float text_x;           /**< Where the name starts */
    float text_right;       /**< Where the name or the detail has to end */
    int color;              /**< Of the text */
    int detail_color, detail_right;     /**< Where the detail ends if it isn't at the end of the text */
    bool is_favorite;
    bool hide_detail;       /**< There is something else in its place */
    bool hide_note;
    float drawn_to;         /**< How far to the right the look drew something that belongs to the name. Only for is_ground_seen. */
    color_t ground;         /**< Behind the name. A name that is too long fades into it, transparent for a hard edge. */
} look_row_t;

#define LOOK_PILE   (3)

/** @brief The art of the selected game. */
typedef struct {
    int game;
    const char *name;
    const surface_t *cover; /**< NULL if there is none, or not yet */
    color_t color;          /**< Of the cover */
    float x, y, w;          /**< Middle of the lower edge, and width */
    float turn;             /**< 1 when the selection has just changed, then to 0 */
    float kick;             /**< Up or down with the movement of the list */
    cartridge_t cartridge;     /**< Without a cover. A folder has the one of the system it is named after. */
    bool is_folder;
    const char *inside;     /**< Of a folder: "12 games", or empty */
    const surface_t *pile[LOOK_PILE];   /**< Covers of games in the folder */
} look_art_t;

typedef enum {
    PANEL_PAGE,             /**< Behind the text of plain screens */
    PANEL_ACTIONS,          /**< Behind the controls of plain screens */
    PANEL_DIALOG,           /**< Pop-ups and messages */
    PANEL_ABOUT,            /**< Behind the text about the selected game */
    PANEL_ERROR,            /**< As PANEL_DIALOG, for something that went wrong */
} look_panel_t;

typedef struct {
    const char *name;

    /** Files in assets/look without the extension, see the Makefile. The first one is for all normal text, about as wide as
        15 pixel letters. All images and fonts together may use 350 KB of memory. */
    const char *fonts[FONTS_LOOK_MAX];
    color_t colors[LOOK_COLORS_MAX];
    int color_count;
    /** Sprites, loaded with the look. look_image_get(i) can return NULL if the memory is full. */
    const char *images[LOOK_IMAGES_MAX];
    /** If PANEL_PAGE is bright: styles above STL_GRAY for its text, in place of the 7 normal ones. Same for PANEL_ERROR. */
    uint8_t page_styles[FONTS_PAGE_STYLES], error_styles[FONTS_PAGE_STYLES];
    uint8_t dialog_shade;                       /**< How dark the screen behind a dialog is, 0 to 255 */
    int dialog_selected_color;
    /** Behind the rows of a list, if it is one color. Then they are kept as pictures, which makes scrolling much faster. */
    color_t row_ground;
    /** Or the color of the moment, transparent if this row has to be drawn in the normal way. */
    color_t (*get_row_ground) (const look_row_t *row);
    bool has_text_rows;                 /**< Rows don't show the cover or the color of the game */
    bool is_background_fast;            /**< It often changes everywhere, and drawing it takes little time. So no picture of it is kept while it changes. */
    bool is_ground_seen;                /**< What is behind the rows is only close to row_ground, so it is left out of the pictures. */
    const char *never_played;                   /**< In place of the play sessions */
    const char *never_started;                  /**< Shorter, for an emulated game. NULL: never_played */
    const char *never_played_by_you;            /**< The same if somebody else could have. NULL: never_played */
    const char *menu_folder;                    /**< About the folder of the menu itself */
    bool hides_empty_about;                     /**< No panel for a folder without games */
    ui_theme_palette_t palette;         /**< For the shared parts: borders, bars, highlights */

    const char *sounds;                 /**< For sound_use_effects() */

    /* Shapes */
    void (*background) (look_screen_t screen);              /**< The whole screen. Rarely changes, so it can be expensive. */
    void (*panel) (area_t area, look_panel_t kind);         /**< Default: border and dialog_bg of the palette */
    void (*title_board) (int text_width);                   /**< Behind the title of a plain screen. */
    void (*tab) (area_t area, bool selected);               /**< The selected one is drawn last and moves */
    /** Of a list of games. With row_ground it is kept as a picture, which is only made again when the text, game, bar, is_favorite, is_folder,
        color or cover changes. So it may not depend on anything else, like the time. */
    void (*row) (look_row_t *row);
    void (*scrollbar) (area_t bar, area_t knob);            /**< Default: two rectangles in the colors of the palette */
    void (*selection) (area_t area, float speed);           /**< Bar of the selected row, also in pop-ups */
    void (*key) (area_t area, color_t color, bool round);   /**< A button of the controller. White text follows. */
    void (*button) (area_t area, bool selected);            /**< On the page of a game */
    void (*shelf) (int y, bool selected, int label_width);
    void (*tile) (const look_art_t *tile, float lift, bool selected);
    void (*art) (const look_art_t *art, look_screen_t screen);
    void (*player) (const look_player_t *player);           /**< With the name if is_named */
    void (*sign) (const char *genre, bool is_favorite);     /**< On the page of a game, over the art */
    void (*music) (const char *name, float progress, float turn);   /**< `turn` in radians goes on while it plays */
    void (*rest) (area_t area);                             /**< The part of a list without rows */
    /** A note in its own place, which comes out and goes back in as `out` goes from 0 to 1. Default: at the end of the controls */
    void (*slip) (const char *text, float out);
    int16_t slip_height;                /**< Of list_about, for no text behind it */
    void (*empty) (const char *text, const char *advice);   /**< A list without rows. Default: the text in its middle */
    void (*letter) (char letter);                           /**< While scrolling fast */
    void (*head) (const char *text);                        /**< The title of a plain screen, instead of page_title */
    void (*query) (const char *text);                       /**< What was typed in the search, behind the results */
    void (*game_name) (const look_game_t *game);            /**< Instead of the text in game_title */
    void (*shelves) (const look_shelf_t *shelves, int count, int first, int selected);     /**< All of Discover, instead of shelf and tile */
    void (*close) (void);                                   /**< Free what the look has allocated. The RDP is done with it. Can be called twice. */
    void (*launch) (float progress, const char *title);     /**< The whole screen while a game loads */
    /** The color for a text at this place, for types with a color that depends on what is behind them. */
    int (*ink) (int color, float x, float y);
    bool is_flat;                       /**< The background is only a few fills. Draw it each time, a kept picture takes longer to copy. */
    bool has_smaller_row;               /**< row_selected_smaller is for names that are too long */
    bool has_steady_rows;               /**< The selected row of a plain list doesn't shimmer */
    bool name_only_in_row;              /**< The text next to the list doesn't start with the name again */
    void (*grid_tile) (const look_grid_tile_t *tile, bool over);    /**< See look_draw_grid_tile(). Default: the grid is a plain screen */
    bool has_grid_letter;              /**< `letter` is used in the grid too */
    bool draws_whole_grid;             /**< grid_tile draws the cover too, and is only called with over = false. There is no scroll bar, and `letter` is used. */

    /* Places */
    int16_t tab_drop;                   /**< The selected tab comes down from this far above */
    box_t tabs;                         /**< Has to end above y 48. The width is for all tabs. */
    int16_t tab_gap;
    int16_t actions_y;                  /**< Of the list, Discover and the game page */
    box_t list, list_about, discover_about, game_title, game_about, buttons;
    box_t game_note;                    /**< Below the buttons, for the last text of an emulated game. Without a width, it is in game_about. */
    box_t list_art, game_art;           /**< x and y of the middle of the lower edge, width */
    box_t grid;                         /**< The upper left corner of the first tile, and from there to the next column and row */
    int8_t detail_rows;                 /**< Rows of a new list that get more than their name in each frame, 0 for all at once */
    int8_t new_rows;                    /**< Pictures of rows made in one frame. More rows than that are drawn without. */
    int16_t row_height, row_base, row_selected_base, row_indent, row_overhang, row_spread, selected_height;
    int16_t shelf_y, shelf_height, tile_y, heading_x, heading_base;
    int16_t fact_gap, body_gap;
    int16_t session_height;             /**< Of a line with a play session on the page of a game, 0 for none */

    /* Text */
    type_t page_title;                  /**< Of plain screens, in the middle */
    int8_t title_rise;                  /**< How far it is above its normal place */
    type_t tab_text, title, big_title, row_text, row_selected_text, row_selected_smaller, detail, heading, fact, body, session, button_text;
    uint8_t tab_selected_color, row_selected_color, button_selected_color, heading_selected_color;

    /* Motion */
    float bar_stiffness, bar_damping;           /**< Stiffness 0: the bar is there at once */
    float scroll_stiffness, scroll_damping;     /**< Of the list, 0 for the usual ones */
    bool art_first;                     /**< The art is behind the list */
    bool bar_over_text;                 /**< The selection covers the names, and what is on it has row_selected_color. So a name changes where the bar moves over it. */
} look_t;

extern const look_t look_friday, look_atomic, look_poster;

#endif /* LOOK_TABLE_H__ */
