/**
 * @file emulator_choice.h
 * @brief Which emulator on the SD card runs a game
 * @ingroup menu
 *
 * There can be two for the Game Boy. Both get the same kind of save, but neither can read what the other one wrote.
 */

#ifndef EMULATOR_CHOICE_H__
#define EMULATOR_CHOICE_H__

#include <stdbool.h>

#define EMULATOR_ATOMIC_FILE    "atomic-gb.z64"     /**< For .gb and .gbc */

/** @brief The setting. The numbers are in the settings file. */
typedef enum {
    GAME_BOY_GB64 = 0,
    GAME_BOY_ATOMIC = 1,
} game_boy_emulator_t;

typedef struct {
    const char *file;       /**< Name in the folder */
    bool is_atomic;         /**< Atomic64 Game Boy, which has saves of its own */
    bool has_other;         /**< The setting decides between two. */
    bool has_panel;         /**< It lets the panel in the game in, see src/suspend */
    bool is_unreadable;     /**< The card can't tell which emulator it is, so no save may be touched. */
} emulator_choice_t;

/**
 * @brief Choose the emulator for a Game Boy game. The title in the file decides which one it is, and not its name.
 *
 * @param folder Folder with the emulators.
 * @param gb64_file Name of the file of gb64 for this system.
 * @param setting A game_boy_emulator_t. If that one is not on the card, the other one is taken.
 */
emulator_choice_t emulator_choice_game_boy (const char *folder, const char *gb64_file, int setting);

/** @brief Whether the title from offset 0x20 of an emulator is that of Atomic64 Game Boy. */
bool emulator_choice_is_atomic (const char *title);

/** @brief Whether both are on the card, so that there is something to choose. */
bool emulator_choice_is_possible (const char *folder);

#endif
