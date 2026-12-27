/**
 * @file bookkeeping.h
 * @brief Bookkeeping of loaded ROMs.
 * @ingroup menu 
 */

#ifndef BOOKKEEPING_H__
#define BOOKKEEPING_H__

#include "rom_info.h"
#include "path.h"

#define FAVORITES_COUNT 64 /**< Maximum number of favorite items */
#define HISTORY_COUNT 16 /**< Maximum number of history items */

/** @brief Bookkeeping item types enumeration */
typedef enum {
    BOOKKEEPING_TYPE_EMPTY, /**< Empty item */
    BOOKKEEPING_TYPE_ROM, /**< ROM item */
    BOOKKEEPING_TYPE_DISK, /**< Disk item */
    BOOKKEEPING_TYPE_EMULATED, /**< Game for an emulator */
} bookkeeping_item_types_t;

/** @brief Bookkeeping item structure */
typedef struct {
    path_t *primary_path; /**< Primary path */
    path_t *secondary_path; /**< Secondary path */
    char game_id[ROM_STABLE_ID_LENGTH]; /**< Stable ROM identity (when available) */
    bookkeeping_item_types_t bookkeeping_type; /**< Bookkeeping item type */
} bookkeeping_item_t;

/** @brief ROM bookkeeping structure */
typedef struct {
    bookkeeping_item_t history_items[HISTORY_COUNT]; /**< History items */
    bookkeeping_item_t favorite_items[FAVORITES_COUNT]; /**< Favorite items */
    uint32_t favorite_changes; /**< Counts the changes of the favorites since the start */
} bookkeeping_t;

/**
 * @brief Initialize ROM bookkeeping path.
 * 
 * @param path The path to initialize.
 */
void bookkeeping_init(char *path);

/**
 * @brief Load ROM bookkeeping.
 * 
 * @param history Pointer to the bookkeeping structure to load.
 */
void bookkeeping_load(bookkeeping_t *history);

/** @brief Whether the file is there but could not be read. Nothing is saved then, or the file would be lost. */
bool bookkeeping_is_unreadable (void);

/**
 * @brief Save ROM bookkeeping.
 * 
 * @param history Pointer to the bookkeeping structure to save.
 */
void bookkeeping_save(bookkeeping_t *history);

/** @brief Save again if that failed a moment ago. */
void bookkeeping_poll(bookkeeping_t *history);

/** @brief Try a failed save again now. For the start of a game. */
void bookkeeping_save_again(bookkeeping_t *history);

/** @brief Save the last changes if that failed before. Returns false if they are still not on the card. */
bool bookkeeping_flush(bookkeeping_t *history);

/** @brief Whether a change could not be saved, also not later. True once until a save works again. */
bool bookkeeping_take_failure(void);

/**
 * @brief Add a ROM to the history.
 * 
 * @param bookkeeping The bookkeeping structure.
 * @param primary_path The primary path of the ROM.
 * @param secondary_path The secondary path of the ROM.
 * @param type The type of the bookkeeping item.
 */
void bookkeeping_history_add(bookkeeping_t *bookkeeping, path_t *primary_path, path_t *secondary_path, bookkeeping_item_types_t type);

/**
 * @brief Add a ROM to the favorites.
 * 
 * @param bookkeeping The bookkeeping structure.
 * @param primary_path The primary path of the ROM.
 * @param secondary_path The secondary path of the ROM.
 * @param type The type of the bookkeeping item.
 */
void bookkeeping_favorite_add(bookkeeping_t *bookkeeping, path_t *primary_path, path_t *secondary_path, bookkeeping_item_types_t type);

/**
 * @brief Find a favorite. Never reads the SD card.
 *
 * @param bookkeeping Pointer to the bookkeeping structure.
 * @param primary_path The path of the game or disk.
 * @param game_id Stable ID of the game, or an empty string. Finds copies of the same game too.
 * @return int The index of the favorite, or -1.
 */
int bookkeeping_favorite_find(const bookkeeping_t *bookkeeping, const path_t *primary_path, const char *game_id);

/**
 * @brief Remove a ROM from the favorites.
 * 
 * @param bookkeeping The bookkeeping structure.
 * @param selection The index of the favorite item to remove.
 */
void bookkeeping_favorite_remove(bookkeeping_t *bookkeeping, int selection);

/** @brief Remove a game from the history. `selection` is its index. */
void bookkeeping_history_remove(bookkeeping_t *bookkeeping, int selection);

#endif /* BOOKKEEPING_H__ */
