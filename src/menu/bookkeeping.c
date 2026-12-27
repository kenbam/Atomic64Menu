/**
 * @file bookkeeping.c
 * @brief Bookkeeping functions for history and favorites
 * @ingroup menu
 */

#include <libdragon.h>

#include "bookkeeping.h"
#include "game_type.h"
#include "utils/fs.h"
#include "utils/ini_file.h"
#include "utils/safe_file.h"
#include "path.h"
#include "save_retry.h"

static char *history_path = NULL;
static bookkeeping_t init;
static save_retry_t retry;
static bool unsaved = false;

static bool bookkeeping_item_fill_game_id(bookkeeping_item_t *item) {
    if (!item || item->game_id[0] != '\0') {
        return (item != NULL);
    }

    const char *source_path = NULL;
    if (item->bookkeeping_type == BOOKKEEPING_TYPE_ROM && item->primary_path) {
        source_path = path_get(item->primary_path);
    } else if (item->bookkeeping_type == BOOKKEEPING_TYPE_DISK && item->secondary_path) {
        source_path = path_get(item->secondary_path);
    }

    if (!source_path || source_path[0] == '\0') {
        return false;
    }

    return rom_info_get_stable_id_for_path(source_path, item->game_id, sizeof(item->game_id));
}

/**
 * @brief Initialize the bookkeeping system with the specified path.
 * 
 * @param path Path to the history file.
 */
void bookkeeping_init (char *path) {
    if (history_path) {
        free(history_path);
    }
    history_path = path ? strdup(path) : NULL;
}

/**
 * @brief Load a list of bookkeeping items from an INI file.
 * 
 * @param list Pointer to the list of bookkeeping items.
 * @param count Number of items in the list.
 * @param ini Pointer to the INI file structure.
 * @param group Name of the group in the INI file.
 */
void bookkeeping_ini_load_list(bookkeeping_item_t *list, uint16_t count, mini_t *ini, const char *group) {
    char buf[64];
    for(uint16_t i = 0; i < count; i++) {
        snprintf(buf, sizeof(buf), "%d_primary_path", i);
        path_free(list[i].primary_path);
        list[i].primary_path = path_create(mini_get_string(ini, group, buf, ""));

        snprintf(buf, sizeof(buf), "%d_secondary_path", i);
        path_free(list[i].secondary_path);
        list[i].secondary_path = path_create(mini_get_string(ini, group, buf, ""));

        snprintf(buf, sizeof(buf), "%d_game_id", i);
        snprintf(list[i].game_id, sizeof(list[i].game_id), "%s", mini_get_string(ini, group, buf, ""));
        
        snprintf(buf, sizeof(buf), "%d_type", i);
        list[i].bookkeeping_type = mini_get_int(ini, group, buf, BOOKKEEPING_TYPE_EMPTY);
        if (list[i].bookkeeping_type > BOOKKEEPING_TYPE_EMULATED) {
            list[i].bookkeeping_type = BOOKKEEPING_TYPE_EMPTY;
        } else if (list[i].bookkeeping_type == BOOKKEEPING_TYPE_ROM && game_type_is_emulated(path_get(list[i].primary_path))) {
            // Favorites were saved like this before.
            list[i].bookkeeping_type = BOOKKEEPING_TYPE_EMULATED;
            list[i].game_id[0] = '\0';
        }
        bookkeeping_item_fill_game_id(&list[i]);
    }
}

/** The file is there but could not be read, so it must not be replaced with an empty list. */
static bool load_failed = false;

bool bookkeeping_is_unreadable (void) {
    return load_failed;
}

/**
 * @brief Load the bookkeeping history and favorites from the history file.
 * 
 * @param history Pointer to the bookkeeping structure.
 */
void bookkeeping_load (bookkeeping_t *history) {
    mini_t *bookkeeping_ini = history_path ? ini_load(history_path) : NULL;
    load_failed = history_path && !bookkeeping_ini && !file_is_missing(history_path);
    unsaved = false;
    if (!bookkeeping_ini) {
        bookkeeping_save(&init);
    }
    bookkeeping_ini_load_list(history->history_items, HISTORY_COUNT, bookkeeping_ini, "history");
    bookkeeping_ini_load_list(history->favorite_items, FAVORITES_COUNT, bookkeeping_ini, "favorite");

    mini_free(bookkeeping_ini);
}

/** Written line by line because mini.c searches all earlier keys for every key it adds. An empty item is one that is not there. */
static void save_list (const bookkeeping_item_t *list, int count, FILE *f, const char *group) {
    fprintf(f, "[%s]\n", group);
    for (int i = 0; i < count; i++) {
        const bookkeeping_item_t *item = &list[i];
        if (item->bookkeeping_type == BOOKKEEPING_TYPE_EMPTY) {
            continue;
        }
        fprintf(f, "%d_primary_path=%s\n", i, item->primary_path ? path_get(item->primary_path) : "");
        fprintf(f, "%d_secondary_path=%s\n", i, item->secondary_path ? path_get(item->secondary_path) : "");
        fprintf(f, "%d_game_id=%s\n", i, item->game_id);
        fprintf(f, "%d_type=%d\n", i, (int)item->bookkeeping_type);
    }
    fprintf(f, "\n");
}

/**
 * @brief Save the bookkeeping history and favorites to the history file.
 * 
 * @param history Pointer to the bookkeeping structure.
 */
void bookkeeping_save (bookkeeping_t *history) {
    if (!history_path || load_failed) {
        return;
    }
    unsaved = true;
    FILE *f = safe_file_open(history_path);
    if (!f) {
        save_retry_note(&retry, false);
        return;
    }
    save_list(history->history_items, HISTORY_COUNT, f, "history");
    save_list(history->favorite_items, FAVORITES_COUNT, f, "favorite");
    unsaved = !safe_file_commit(f, history_path);
    save_retry_note(&retry, !unsaved);
}

void bookkeeping_poll (bookkeeping_t *history) {
    if (save_retry_is_due(&retry)) {
        bookkeeping_save(history);
    }
}

void bookkeeping_save_again (bookkeeping_t *history) {
    if (retry.pending) {
        bookkeeping_save(history);
    }
}

bool bookkeeping_flush (bookkeeping_t *history) {
    if (unsaved) {
        bookkeeping_save(history);
    }
    return !unsaved;
}

bool bookkeeping_take_failure (void) {
    return save_retry_take_failure(&retry);
}

/**
 * @brief Check if two bookkeeping items match.
 * 
 * @param left Pointer to the first bookkeeping item.
 * @param right Pointer to the second bookkeeping item.
 * @return true if the items match, false otherwise.
 */
static bool bookkeeping_item_match(bookkeeping_item_t *left, bookkeeping_item_t *right) {
    if(left != NULL && right != NULL) {
        bookkeeping_item_fill_game_id(left);
        bookkeeping_item_fill_game_id(right);
        if (left->bookkeeping_type == BOOKKEEPING_TYPE_ROM &&
            right->bookkeeping_type == BOOKKEEPING_TYPE_ROM &&
            left->game_id[0] != '\0' &&
            right->game_id[0] != '\0' &&
            strcmp(left->game_id, right->game_id) == 0) {
            return true;
        }
        return path_are_match(left->primary_path, right->primary_path) && path_are_match(left->secondary_path, right->secondary_path) && left->bookkeeping_type == right->bookkeeping_type;
    }

    return false;
}

/**
 * @brief Clear a bookkeeping item.
 * 
 * @param item Pointer to the bookkeeping item.
 * @param leave_null Flag indicating whether to leave the paths as NULL.
 */
static void bookkeeping_clear_item(bookkeeping_item_t *item, bool leave_null) {
    if(item->primary_path != NULL){
        path_free(item->primary_path);

        if(leave_null) {
            item->primary_path = NULL;
        } else {
            item->primary_path = path_create("");
        }
    }
    if(item->secondary_path != NULL){
        path_free(item->secondary_path);

        if(leave_null) {
            item->secondary_path = NULL;
        } else {
            item->secondary_path = path_create("");
        }
    }
    item->bookkeeping_type = BOOKKEEPING_TYPE_EMPTY;
    item->game_id[0] = '\0';
}

/**
 * @brief Copy a bookkeeping item.
 * 
 * @param source Pointer to the source bookkeeping item.
 * @param destination Pointer to the destination bookkeeping item.
 */
static void bookkeeping_copy_item(bookkeeping_item_t *source, bookkeeping_item_t *destination) {
    bookkeeping_clear_item(destination, true);

    destination->primary_path =  source->primary_path != NULL ? path_clone(source->primary_path) : path_create("");   
    destination->secondary_path = source->secondary_path != NULL ? path_clone(source->secondary_path) : path_create("");
    snprintf(destination->game_id, sizeof(destination->game_id), "%s", source->game_id);
    destination->bookkeeping_type = source->bookkeeping_type;
}

/**
 * @brief Move bookkeeping items down in the list.
 * 
 * @param list Pointer to the list of bookkeeping items.
 * @param start Start index.
 * @param end End index.
 */
static void bookkeeping_move_items_down(bookkeeping_item_t *list, int start, int end) {
    int current = end;

    do {
        if(current <= start || current < 0) {
            break;
        }        

        bookkeeping_copy_item(&list[current - 1], &list[current]);
        current--;
    } while(true);
}

/**
 * @brief Move bookkeeping items up in the list.
 * 
 * @param list Pointer to the list of bookkeeping items.
 * @param start Start index.
 * @param end End index.
 */
static void bookkeeping_move_items_up(bookkeeping_item_t *list, int start, int end) {
    int current = start;

    do {
        if(current >= end) {
            break;
        }        

        bookkeeping_copy_item(&list[current + 1], &list[current]);
        current++;
    } while(true);
}

static void remove_item(bookkeeping_t *bookkeeping, bookkeeping_item_t *list, int count, int selection) {
    if (list[selection].bookkeeping_type != BOOKKEEPING_TYPE_EMPTY) {
        bookkeeping_move_items_up(list, selection, count - 1);
        bookkeeping_clear_item(&list[count - 1], false);
        bookkeeping_save(bookkeeping);
    }
}

/**
 * @brief Insert a bookkeeping item at the top of the list.
 * 
 * @param list Pointer to the list of bookkeeping items.
 * @param count Number of items in the list.
 * @param new_item Pointer to the new bookkeeping item.
 * @return false if it is there already, so nothing has to be saved.
 */
static bool bookkeeping_insert_top(bookkeeping_item_t *list, int count, bookkeeping_item_t *new_item) {
    // if it matches the top of the list already then nothing to do
    if(bookkeeping_item_match(&list[0], new_item)) {
        return false;
    }

    // if the top isn't empty then we need to move things around
    if(list[0].bookkeeping_type != BOOKKEEPING_TYPE_EMPTY) {
        int found_at = -1;
        for(int i = 1; i < count; i++) {
            if(bookkeeping_item_match(&list[i], new_item)){
                found_at = i;
                break;
            }
        }

        if(found_at == -1) {
            bookkeeping_move_items_down(list, 0, count - 1);
        } else {
            bookkeeping_move_items_down(list, 0, found_at);
        }
    }
    
    bookkeeping_copy_item(new_item, &list[0]);
    return true;
}

/**
 * @brief Add a new item to the bookkeeping history.
 * 
 * @param bookkeeping Pointer to the bookkeeping structure.
 * @param primary_path Pointer to the primary path.
 * @param secondary_path Pointer to the secondary path.
 * @param type The type of the bookkeeping item.
 */
void bookkeeping_history_add(bookkeeping_t *bookkeeping, path_t *primary_path, path_t *secondary_path, bookkeeping_item_types_t type) {
    bookkeeping_item_t new_item = {
        .primary_path = primary_path,
        .secondary_path = secondary_path,
        .bookkeeping_type = type
    };
    bookkeeping_item_fill_game_id(&new_item);

    if (bookkeeping_insert_top(bookkeeping->history_items, HISTORY_COUNT, &new_item)) {
        bookkeeping_save(bookkeeping);
    }
}

/**
 * @brief Add a new item to the bookkeeping favorites.
 * 
 * @param bookkeeping Pointer to the bookkeeping structure.
 * @param primary_path Pointer to the primary path.
 * @param secondary_path Pointer to the secondary path.
 * @param type The type of the bookkeeping item.
 */
void bookkeeping_favorite_add(bookkeeping_t *bookkeeping, path_t *primary_path, path_t *secondary_path, bookkeeping_item_types_t type) {
    bookkeeping_item_t new_item = {
        .primary_path = primary_path,
        .secondary_path = secondary_path,
        .bookkeeping_type = type
    };
    bookkeeping_item_fill_game_id(&new_item);

    if (bookkeeping_insert_top(bookkeeping->favorite_items, FAVORITES_COUNT, &new_item)) {
        bookkeeping->favorite_changes++;
        bookkeeping_save(bookkeeping);
    }
}

int bookkeeping_favorite_find(const bookkeeping_t *bookkeeping, const path_t *primary_path, const char *game_id) {
    for (int i = 0; i < FAVORITES_COUNT; i++) {
        const bookkeeping_item_t *item = &bookkeeping->favorite_items[i];
        if (item->bookkeeping_type == BOOKKEEPING_TYPE_EMPTY) {
            continue;
        }
        if ((game_id[0] && strcmp(item->game_id, game_id) == 0) || path_are_match(item->primary_path, (path_t *)primary_path)) {
            return i;
        }
    }
    return -1;
}

/**
 * @brief Remove an item from the bookkeeping favorites.
 * 
 * @param bookkeeping Pointer to the bookkeeping structure.
 * @param selection Index of the item to remove.
 */
void bookkeeping_favorite_remove(bookkeeping_t *bookkeeping, int selection) {
    remove_item(bookkeeping, bookkeeping->favorite_items, FAVORITES_COUNT, selection);
    bookkeeping->favorite_changes++;
}

void bookkeeping_history_remove(bookkeeping_t *bookkeeping, int selection) {
    remove_item(bookkeeping, bookkeeping->history_items, HISTORY_COUNT, selection);
}
