/**
 * @file cheat_list.h
 * @brief The cheats of a game, and which of them are on
 * @ingroup menu
 */

#ifndef CHEAT_LIST_H__
#define CHEAT_LIST_H__

#include <stdbool.h>
#include <stdint.h>

/** Codes that can be on at the same time, as many as the cheat engine takes. */
#define CHEAT_LIST_MAX_CODES    (512)

typedef struct {
    uint32_t address;
    uint16_t value;
} cheat_code_t;

typedef struct {
    const char *name;
    uint32_t id;        /**< Made from the name and the codes, so it survives edits of the file */
    uint32_t codes_id;  /**< Made from the codes only, to find it again with another name */
    int first_code;
    int code_count;
    int size;           /**< The space it takes in the cheat engine, in bytes. -1 if it can't run in this game */
    bool on;
    bool unnamed;       /**< The name is only its code */
    bool broken;        /**< One of its codes can't be used. Not in a list from cheat_list_load() */
    // Set by cheat_list_sort()
    uint8_t group;
    uint8_t same_name;          /**< Cheats with this name. Files often have the codes for several versions of a game */
    uint8_t same_name_number;   /**< Which of them it is, from 1 */
} cheat_t;

typedef struct {
    char *text;         /**< Contents of the file, holds the names */
    cheat_t *cheats;
    int count;
    cheat_code_t *codes;
    const char *note;       /**< About all cheats of this game, for the player. NULL if there is none */
    int space;              /**< For all cheats that are on, in bytes */
    const char *left_out;   /**< The first cheat that was on, but there was no space for it. NULL if all fit */
    int left_out_count;
    int count_on;           /**< How many were on when it was loaded */
} cheat_list_t;

/**
 * @brief Read a cheat file: lines of "ADDRESS VALUE Name", further codes of a cheat follow without a name.
 * A code after a repeater belongs to the same cheat, whatever its name is.
 *
 * The first comment "# note: TEXT" before the first code is the note.
 *
 * Leaves out enabler codes, cheats for the button of a GameShark, conditions and repeaters without a code after them, and cheats
 * with a code that can't be used, such as "8033B1?? 0020".
 *
 * @param game_code The code in the header of the game. It decides what can run, and how much.
 * @param has_failed Set to true if the file can't be read or there is no memory, and to false if there are just no cheats.
 * @return The list, or NULL after an error and if there are no cheats
 */
cheat_list_t *cheat_list_load (const char *path, const char game_code[4], bool *has_failed);

/**
 * @brief Read only the cheats that are on, in steps, for a screen that goes on meanwhile.
 *
 * A step takes less than 1 ms, or up to 10 when it opens a file or reads a part of it. It needs 30 KB and what the cheats that are on
 * take. A whole list takes up to 2 MB, more than the page of a game has.
 */
typedef struct cheat_loader_s cheat_loader_t;

/** @brief Reads nothing yet. Returns NULL if there is no memory. */
cheat_loader_t *cheat_loader_start (const char *path, const char *ini_path, const char game_code[4]);

/** @brief Returns true if there is more to do. */
bool cheat_loader_continue (cheat_loader_t *loader);

/**
 * @brief Free the loader after its last step.
 *
 * @param has_failed Set to true if a file can't be read or there is no memory, and to false if there are just no cheats.
 * @return The cheats without their names, or NULL after an error and if none are on
 */
cheat_list_t *cheat_loader_finish (cheat_loader_t *loader, bool *has_failed);

/** @brief Free the loader before its end. */
void cheat_loader_free (cheat_loader_t *loader);

/**
 * @brief Sort a list for people: what is on, then lives, health, ammo, time, money, unlocks and level select, then the rest
 * from A to Z, codes without a name, and what can't run in this game. Cheats that are in the file twice become one.
 */
void cheat_list_sort (cheat_list_t *list);

/**
 * @brief Turn on the cheats that were on when the game was started last.
 *
 * A cheat with a new name is found by its codes, if it is the only one with them.
 *
 * @return false if it can't be read or there is no memory. The marks in the list are not the choice then, so don't save them.
 */
bool cheat_list_load_choice (cheat_list_t *list, const char *ini_path);

/**
 * @brief Remember which cheats are on in the INI file of the game.
 *
 * @return true if saved. On failure the old file is kept.
 */
bool cheat_list_save_choice (const cheat_list_t *list, const char *ini_path);

/** @brief Whether a cheat can run together with the others that are on. */
bool cheat_list_fits (const cheat_list_t *list, const cheat_t *cheat);

/** @brief Count the codes of all cheats that are on. */
int cheat_list_codes_on (const cheat_list_t *list);

/**
 * @brief Make the list of address and value pairs for the cheat engine, with two zeros at the end.
 *
 * @return The list for the caller to free, or NULL if no cheat is on.
 */
uint32_t *cheat_list_build (const cheat_list_t *list);

void cheat_list_free (cheat_list_t *list);

#endif /* CHEAT_LIST_H__ */
