/**
 * @file cheat_list.h
 * @brief The cheats of a game, and which of them are on
 * @ingroup menu
 */

#ifndef CHEAT_LIST_H__
#define CHEAT_LIST_H__

#include <stdbool.h>
#include <stdint.h>

/** Codes that can be on at the same time, without the ones a game always needs. */
#define CHEAT_LIST_MAX_CODES    (64)

typedef struct {
    uint32_t address;
    uint16_t value;
} cheat_code_t;

typedef struct {
    const char *name;
    uint32_t id;        /**< Made from the name and the codes, so it survives edits of the file */
    int first_code;
    int code_count;
    bool on;
    bool required;      /**< Makes the other cheats work. Used when any of them is on, and not shown */
} cheat_t;

typedef struct {
    char *text;         /**< Contents of the file, holds the names */
    cheat_t *cheats;    /**< The required ones come last */
    int count;          /**< Without the required ones */
    int required_count;
    cheat_code_t *codes;
} cheat_list_t;

/**
 * @brief Read a cheat file: lines of "ADDRESS VALUE Name", further codes of a cheat follow without a name.
 *
 * @return The list, or NULL if there is no such file, or it can't be read or has no codes.
 */
cheat_list_t *cheat_list_load (const char *path);

/** @brief Turn on the cheats that were on when the game was started last. */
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
 * @return The list for the caller to free, or NULL if no cheat is on.
 */
uint32_t *cheat_list_build (const cheat_list_t *list);

void cheat_list_free (cheat_list_t *list);

#endif /* CHEAT_LIST_H__ */
