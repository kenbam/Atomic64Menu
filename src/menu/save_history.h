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

/** @brief What the save file is now, and what happens to it when a copy is put back. */
typedef enum {
    SAVE_PRESENT_GOOD,      /**< It becomes a copy first */
    SAVE_PRESENT_NONE,
    SAVE_PRESENT_BLANK,     /**< Only 0x00 or 0xFF. It is replaced. */
    SAVE_PRESENT_UNUSABLE,  /**< It has the wrong size or can't be read. It is renamed to "<path>.bak". */
    SAVE_PRESENT_MIX,       /**< Power was lost while a copy was put back. It is made of two saves that are both copies. */
    SAVE_PRESENT_UNKNOWN,   /**< The card can't tell. Nothing can be put back. */
} save_present_t;

typedef enum {
    SAVE_HISTORY_OK,
    SAVE_HISTORY_ERR_KEEP,      /**< The present save can't be kept. Nothing was changed. */
    SAVE_HISTORY_ERR_DAMAGED,   /**< The copy can't be read or is damaged. Nothing was changed. */
    SAVE_HISTORY_ERR_WRITE,     /**< The copy can't be written. The present save is as it was. */
    SAVE_HISTORY_ERR_UNSURE,    /**< The same, but the present save may be damaged or missing. The copy is still there. */
} save_history_err_t;

typedef enum {
    SAVE_KEEP_OK,
    SAVE_KEEP_FAILED,       /**< There is something to copy, but that failed. The game can start. */
    /**
     * Putting a copy back was interrupted, and the save file may be a mix of two saves or damaged. Don't start the game.
     * If nobody can tell, this is only returned once.
     */
    SAVE_KEEP_UNFINISHED,
} save_keep_t;

/** @brief Set the folder with the copies. Each player has another one, because the copies only know the game and not whose save it was. */
void save_history_use_folder (const char *path);

/** @brief Set the path of a save. Returns false if it is too long, then it has no history. */
bool save_history_set_path (game_save_t *save, const char *path);

/**
 * @brief Copy the save file if it differs from all copies. Removes the oldest copy if there are too many.
 *
 * An empty or incomplete save is not copied. The save file only changes if power was lost while a copy was put back.
 * Then this finishes it, but only if the save is still made of the two saves.
 */
save_keep_t save_history_keep (const game_save_t *save, time_t now);

/** @brief Get the copies that the game can use. Returns false if there are none. */
bool save_history_list (const game_save_t *save, save_history_t *history);

/** @brief Look at the save file. `index` gets the copy with the same contents, or -1. */
save_present_t save_history_find_present (const game_save_t *save, const save_history_t *history, int *index);

/** @brief Make a copy of a save that is blank, because something else will take its place.
 * No copy if that would push out an older save. Returns false if the save must not be replaced. */
bool save_history_keep_unused (const game_save_t *save, time_t now);

/** @brief Delete a save file that is blank, unless it may be a part of a save that was put back. */
void save_history_remove_unused (const game_save_t *save);

/** @brief Put a copy back. See save_present_t for what happens to the present save. */
save_history_err_t save_history_restore (const game_save_t *save, const save_copy_t *copy, time_t now);

/** @brief Get the date of a copy, or false if the clock was not set. */
bool save_history_get_date (const save_copy_t *copy, struct tm *date);

#endif
