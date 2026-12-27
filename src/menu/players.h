/**
 * @file players.h
 * @brief The people who play on this console, each with their own saves
 * @ingroup menu
 *
 * The first player is what was there before: no folder, and every path as it always was. Another player has
 * a folder with a name such as "Alice - player K3F9Z", which never changes and is never used for somebody else.
 */

#ifndef PLAYERS_H__
#define PLAYERS_H__

#include <stdbool.h>
#include <stddef.h>

#define PLAYERS_MAX             (8)
#define PLAYER_COLORS           (8)
#define PLAYER_NAME_LENGTH      (40)    /**< In bytes. Somebody can write a longer one on a PC. */
#define PLAYER_NAME_TYPED       (12)    /**< Letters */
#define PLAYER_FOLDER_LENGTH    (32)

typedef struct {
    char name[PLAYER_NAME_LENGTH];
    char folder[PLAYER_FOLDER_LENGTH];  /**< Empty for the first player */
    int color;                          /**< 0 to PLAYER_COLORS - 1 */
} player_t;

typedef enum {
    PLAYERS_OK,
    PLAYERS_FROM_COPY,      /**< The list was damaged or gone. Who played last is not known. */
    PLAYERS_FROM_FOLDERS,   /**< The same, and the copy too. These are the folders on the card, with their first names. */
    PLAYERS_UNREADABLE,     /**< The card can't tell. Nobody's files may be used. */
} players_state_t;

/** @brief Load the list. Writes nothing, unless a power cut left the list half replaced. */
void players_init (const char *storage_prefix);

players_state_t players_get_state (void);
int players_count (void);
const player_t *players_get (int player);
int players_current (void);

/** @brief The color for the next player. */
int players_next_color (void);

/** @brief Whether the first player still has the name nobody chose. */
bool players_first_is_unnamed (void);

/** @brief Name of the current player, or NULL if there is only one, so that nothing has to be told apart. */
const char *players_shown_name (void);

/** @brief Whether to ask who plays when the console is turned on. */
bool players_asks (void);

/* These write the list. If they return false, it is as before. */
bool players_select (int player);
bool players_set_asks (bool asks);
bool players_rename (int player, const char *name);
bool players_set_color (int player, int color);
/** @brief Add a player. `first_name` also renames the first one, unless it is NULL. */
bool players_add (const char *name, const char *first_name);
bool players_bring_back (const player_t *player);
/** @brief Take a player off the list. All files stay. Not for the first or the current one. */
bool players_remove (int player);

/** @brief Find folders of players who are not in the list. Returns how many, at most `max`. */
int players_find_removed (player_t *found, int max);

/**
 * @brief Whether the card is sure to have the current player as the last one. Tries to write it again if not.
 *
 * Whoever starts a game asks first, because after the game the menu believes the card.
 */
bool players_is_settled (void);

/** @brief Get "sd:/menu/<name>" or the same in the folder of the current player. All files of a player have to use it. */
void players_get_path (const char *name, char *out, size_t size);

/** @brief The same for any player. */
void players_get_path_of (int player, const char *name, char *out, size_t size);

/** @brief Create the folder for players_get_path(). Does nothing for the first player. */
bool players_create_folder (int player);

#endif
