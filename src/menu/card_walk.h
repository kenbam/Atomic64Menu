/**
 * @file card_walk.h
 * @brief Goes through all folders of the card, a file at a time
 * @ingroup menu
 */

#ifndef CARD_WALK_H__
#define CARD_WALK_H__

#include <stdbool.h>

#include "utils/fs.h"

#define CARD_WALK_DEPTH     (8)     /**< Folders in folders */

typedef struct {
    char *path;
    uint32_t cluster;               /**< 0 if it isn't known */
} card_walk_folder_t;

/** Set it to 0 before the first use. */
typedef struct card_walk_s {
    bool running;
    card_walk_folder_t *folders;    /**< Still to visit */
    int count;
    int capacity;
    directory_t directory;          /**< Its name, size and time belong to the file that was found */
    char *folder;                   /**< The open one, NULL between two */

    bool (*enters) (const struct card_walk_s *walk);        /**< Whether to visit the folder in `directory` */
    int (*priority) (const char *folder);                   /**< The highest one is visited next. NULL if the order doesn't matter. */
    void (*fails) (const char *folder, bool is_permanent);  /**< A folder of which not all is known. Reading it again may help or not. */
} card_walk_t;

/** @brief Start at the top of the card, after setting the functions. */
void card_walk_start (card_walk_t *walk, const char *storage_prefix);

/** @brief Go on by one file or folder. Returns true for a file. `running` is false at the end. */
bool card_walk_step (card_walk_t *walk);

/** @brief Stop, and free the memory. */
void card_walk_stop (card_walk_t *walk);

/** @brief Get "folder/name" for the caller to free, or NULL without memory. */
char *card_walk_join (const char *folder, const char *name);

#endif /* CARD_WALK_H__ */
