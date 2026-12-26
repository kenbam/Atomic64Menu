/**
 * @file save_history.h
 * @brief Copies of earlier save files, made when a game starts
 * @ingroup menu
 *
 * Each game has a folder in menu/save_history with files such as "007 2026-12-25 2001 K3F9ZQ.sav".
 * The first number puts them in order without a clock, the last one is a checksum of the contents.
 */

#ifndef SAVE_HISTORY_H__
#define SAVE_HISTORY_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/** @brief How many copies a game keeps. */
#define SAVE_HISTORY_COPIES         (8)
#define SAVE_HISTORY_LISTED_MAX     (16)    /**< There can be more after a power cut */
#define SAVE_HISTORY_NAME_LENGTH    (48)
#define SAVE_HISTORY_PATH_LENGTH    (512)

/** @brief The save file of a game. */
typedef struct {
    char path[SAVE_HISTORY_PATH_LENGTH];
    char game[40];      /**< Tells games with the same file name apart */
    size_t size;        /**< What the game needs, or 0 if that is not known */
} game_save_t;

/** @brief One copy. */
typedef struct {
    uint32_t number;                        /**< Higher is newer */
    uint32_t checksum;
    size_t size;
    char name[SAVE_HISTORY_NAME_LENGTH];    /**< File name */
} save_copy_t;

/** @brief The copies of a game, newest first. */
typedef struct {
    save_copy_t copies[SAVE_HISTORY_LISTED_MAX];
    int count;
} save_history_t;

typedef enum {
    SAVE_HISTORY_OK,
    SAVE_HISTORY_ERR_KEEP,      /**< The present save can't be copied first. Nothing was changed. */
    SAVE_HISTORY_ERR_DAMAGED,   /**< The copy can't be read or is damaged. Nothing was changed. */
    SAVE_HISTORY_ERR_WRITE,     /**< The copy can't be written. */
} save_history_err_t;

/** @brief Set where the copies are. */
void save_history_init (const char *storage_prefix);

/** @brief Set the path of a save. Returns false if it is too long, then it has no history. */
bool save_history_set_path (game_save_t *save, const char *path);

/**
 * @brief Copy the save file if it differs from all copies. Removes the oldest copy if there are too many.
 *
 * Never changes the save file. An empty or incomplete save is not copied.
 *
 * @return false if there is something to copy, but that failed.
 */
bool save_history_keep (const game_save_t *save, time_t now);

/** @brief Get the copies that the game can use. Returns false if there are none. */
bool save_history_list (const game_save_t *save, save_history_t *history);

/** @brief Find the copy with the same contents as the save file. Returns its index, or -1. */
int save_history_find_present (const game_save_t *save, const save_history_t *history);

/**
 * @brief Put a copy back. The present save becomes a copy first.
 *
 * A present save that can't be read or has the wrong size is renamed to "<path>.bak".
 */
save_history_err_t save_history_restore (const game_save_t *save, const save_copy_t *copy, time_t now);

/** @brief Get the date of a copy, or false if the clock was not set. */
bool save_history_get_date (const save_copy_t *copy, struct tm *date);

#endif
