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
} cheat_list_t;

/**
 * @brief Read a cheat file: lines of "ADDRESS VALUE Name", further codes of a cheat follow without a name.
 * A code after a repeater belongs to the same cheat, whatever its name is.
 *
 * Leaves out enabler codes, cheats for the button of a GameShark, conditions and repeaters without a code after them, and cheats
 * with a code that can't be used, such as "8033B1?? 0020".
 *
 * @return The list, or NULL if there is no such file, or it can't be read or has no cheats.
 */
cheat_list_t *cheat_list_load (const char *path);

/**
 * @brief Sort a list for people: what is on, then lives, health, ammo, time, money, unlocks and level select, then the rest
 * from A to Z, and codes without a name at the end. Cheats that are in the file twice become one.
 */
void cheat_list_sort (cheat_list_t *list);

/**
 * @brief Turn on the cheats that were on when the game was started last.
 *
 * A cheat with a new name is found by its codes, if it is the only one with them.
 */
void cheat_list_load_choice (cheat_list_t *list, const char *ini_path);

/**
 * @brief Remember which cheats are on in the INI file of the game.
 *
 * @return true if saved. On failure the old file is kept.
 */
bool cheat_list_save_choice (const cheat_list_t *list, const char *ini_path);

/** @brief Count the codes of all cheats that are on. */
int cheat_list_codes_on (const cheat_list_t *list);

/**
 * @brief Make the list of address and value pairs for the cheat engine, with two zeros at the end.
 *
 * Leaves out cheats that write where the game that is loaded or the cheat engine doesn't allow it.
 *
 * @return The list for the caller to free, or NULL if no cheat is on.
 */
uint32_t *cheat_list_build (const cheat_list_t *list);

void cheat_list_free (cheat_list_t *list);

#endif /* CHEAT_LIST_H__ */
