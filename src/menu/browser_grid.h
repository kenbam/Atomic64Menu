/**
 * @file browser_grid.h
 * @brief A list of games as a grid of covers.
 * @ingroup menu
 *
 * Every list that ui_components_list_draw() can show works here too. The covers come from the cover pack, or
 * from the pictures of a game, one per frame. Until then, and for all other files, a tile has the name.
 */

#ifndef BROWSER_GRID_H__
#define BROWSER_GRID_H__

#include "menu_state.h"
#include "ui_components.h"

typedef enum {
    GRID_FILE,                  /**< Shown with its name */
    GRID_GAME,
    GRID_FOLDER,
} grid_file_t;

typedef struct {
    const void *id;             /**< Another one for another list. See also browser_grid_refresh(). */
    int count;
    int selected;
    list_get_row_t get_row;
    /** The full path of a game or folder. Not needed for a GRID_FILE. */
    grid_file_t (*get_path)(void *arg, int index, char *path, size_t size);
    /** Whether a game is no longer on the card. May be NULL. */
    bool (*is_gone)(void *arg, int index);
    /** In the library, or -1 */
    int (*get_game)(void *arg, int index);
    /** Whether the folder has a PNG with the name of an emulated game. NULL to read its folder, a bit per frame. */
    bool (*has_picture)(void *arg, int index);
    void *arg;                  /**< For all of them */
} browser_grid_list_t;

/** @brief Move the selection with the D-pad, and by pages with C-Up and C-Down. Returns false if it is where it was. */
bool browser_grid_move(menu_t *menu, int *selected, int count);

/**
 * @brief Load a cover that is missing, on this page or the next one. Call it once per frame before drawing.
 *
 * @param defer_work Don't read the card in this frame.
 * @return true if there is more to load
 */
bool browser_grid_prepare(menu_t *menu, const browser_grid_list_t *list, bool defer_work);

/** @brief Draw the page with the selected game, and its name above. */
void browser_grid_draw(const browser_grid_list_t *list);

/**
 * @brief Draw one cover.
 *
 * @param cover   Image from the cover pack, or NULL.
 * @param boxart  Used without a cover, may be NULL.
 * @param name    Shown when there is no image, with ^ and $ escaped.
 */
void browser_grid_draw_tile(surface_t *cover, struct component_boxart *boxart, const char *name, int x0, int y0, int width, int height, bool selected);

/** @brief Free an image from the cover pack once the last frame is drawn. May be NULL. */
void browser_grid_cover_free(surface_t *cover);

/** @brief Let the cover of the selected game move to its page. Call it before that page opens. */
void browser_grid_leave_to_game(const browser_grid_list_t *list);

/**
 * @brief Free the covers if the memory is short, for the next screen or a long list.
 *
 * @param list    The grid that was shown last. The cover of its selected game stays. NULL to free them all.
 * @param to_game The page of a game is next. It needs no large piece of memory.
 */
void browser_grid_leave(const browser_grid_list_t *list, bool to_game);

/** @brief Free the covers that were kept for the next grid, for something that needs the memory now. */
void browser_grid_free_kept(void);

/** @brief The list has other files or another order now. */
void browser_grid_refresh(void);

/**
 * @brief Free the oldest cover that isn't on the screen while a grid is shown. Its memory can be used in the next frame.
 *
 * @return false if there is none
 */
bool browser_grid_free_oldest(void);

/** @brief Free all covers. */
void browser_grid_clear(void);

/** @brief Look again for the covers that were not there. Call it when files on the card have changed. */
void browser_grid_forget_missing(void);

#endif /* BROWSER_GRID_H__ */
