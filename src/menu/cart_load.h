/**
 * @file cart_load.h
 * @brief ROM/save loading functions
 * @ingroup menu
 */

#ifndef CART_LOAD_H__
#define CART_LOAD_H__

#include "disk_info.h"
#include "flashcart/flashcart.h"
#include "genesis_header.h"
#include "menu_state.h"
#include "rom_info.h"
#include "save_history.h"
#include "save_path.h"

/** @brief Cart load state enumeration. */
typedef enum {
    /** @brief Returned no error. */
    CART_LOAD_OK,
    /** @brief Failed to load the ROM correctly. */
    CART_LOAD_ERR_ROM_LOAD_FAIL,
    /** @brief Failed to load the save correctly. */
    CART_LOAD_ERR_SAVE_LOAD_FAIL,
    CART_LOAD_ERR_SAVE_UNFINISHED,
    CART_LOAD_ERR_SAVE_TOO_LARGE,
    CART_LOAD_ERR_NAME_TOO_LONG,
    /** @brief Failed to set the next boot mode. */
    CART_LOAD_ERR_BOOT_MODE_FAIL,
    /** @brief The 64DD is available for use. */
    CART_LOAD_ERR_64DD_PRESENT,
    /** @brief Failed to find the 64DD IPL (BIOS) file. */
    CART_LOAD_ERR_64DD_IPL_NOT_FOUND,
    /** @brief Failed to load the 64DD IPL (BIOS) file. */
    CART_LOAD_ERR_64DD_IPL_LOAD_FAIL,
    /** @brief Failed to find the 64DD disk. */
    CART_LOAD_ERR_64DD_DISK_LOAD_FAIL,
    /** @brief Failed to find the emulator required. */
    CART_LOAD_ERR_EMU_NOT_FOUND,
    /** @brief Failed to load the emulator required. */
    CART_LOAD_ERR_EMU_LOAD_FAIL,
    /** @brief Failed to load the emulator ROM. */
    CART_LOAD_ERR_EMU_ROM_LOAD_FAIL,
    /** @brief Failed to create the save sub-directory. */
    CART_LOAD_ERR_CREATE_SAVES_SUBDIR_FAIL,
    /** @brief Nobody knows whose saves to use. */
    CART_LOAD_ERR_PLAYER_UNKNOWN,
    /** @brief There was not enough system memory available (expected an Expansion PAK). */
    CART_LOAD_ERR_EXP_PAK_NOT_FOUND,
    /** @brief An unexpected response. */
    CART_LOAD_ERR_FUNCTION_NOT_SUPPORTED,
    /** @brief The chosen mod does not exist. */
    CART_LOAD_ERR_MOD_MISSING,
    /** @brief The mod could not be applied. */
    CART_LOAD_ERR_MOD_FAIL,
} cart_load_err_t;

/** @brief Cart load type enumeration */
typedef enum {
    /** @brief The ROM is designed for a Nintendo Entertainment System or Famicom. */
    CART_LOAD_EMU_TYPE_NES,
    /** @brief The ROM is designed for a Super Nintendo Entertainment System or Super Famicom. */
    CART_LOAD_EMU_TYPE_SNES,
    /** @brief The ROM is designed for a Nintendo Gameboy. */
    CART_LOAD_EMU_TYPE_GAMEBOY,
    /** @brief The ROM is designed for a Nintendo Gameboy Color. */
    CART_LOAD_EMU_TYPE_GAMEBOY_COLOR,
    /** @brief The ROM is designed for a Sega 8Bit system (Game Gear or Master System). */
    CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT,
    /** @brief The ROM is designed for a Fairchild Channel F system. */
    CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF,
    /** @brief The ROM is designed for a Sega Genesis or Mega Drive. */
    CART_LOAD_EMU_TYPE_GENESIS,
} cart_load_emu_type_t;

/**
 * @brief Convert a cart load error code to a human-readable error message.
 * 
 * @param err The cart load error code.
 * @return char* The human-readable error message.
 */
char *cart_load_convert_error_message(cart_load_err_t err);

/** @brief Choose the emulator for the chosen game. Comes before everything else here that is about emulators, because the save depends on it. */
void cart_load_choose_emulator (menu_t *menu, cart_load_emu_type_t emu_type);

/** @brief Whether there are two emulators for the Game Boy on the card. */
bool cart_load_can_choose_game_boy (menu_t *menu);

/**
 * @brief Say what an emulated game may need that is not on the SD card.
 *
 * @param menu Pointer to the menu structure.
 * @param emu_type The type of emulator.
 * @param text Receives the text for the page of the game, or stays as it is.
 * @param size Size of text.
 * @return true if the game can't start without it.
 */
bool cart_load_emulator_find_problem(menu_t *menu, cart_load_emu_type_t emu_type, char *text, size_t size);

/** @brief Leave the panel in the game for the emulator that is loaded, or take it away. */
void cart_load_stage_emulator_panel (menu_t *menu, cart_load_emu_type_t emu_type, bool enabled);

/** @brief Whether the neon64 on the card is one that saves without the player asking for it. */
bool cart_load_neon64_has_autosave (menu_t *menu);

/**
 * @brief Path of the file that is loaded for the chosen ROM. That can be a mod.
 *
 * @param byte_swap Whether its bytes have to be swapped.
 * @return The caller frees it.
 */
char *cart_load_get_rom_file (menu_t *menu, bool *byte_swap);

/** @brief Draw the end of the progress. Until then the progress goes on whenever the menu reads or writes the card. */
void cart_load_draw_end (void);

/** @brief Path of the save file of the chosen ROM for a player, see players_get(). Each mod has its own. The caller frees it. */
path_t *cart_load_get_save_path (menu_t *menu, int player);

/** @brief Describe the save of the chosen ROM for save_history.h. Returns false if it has none. */
bool cart_load_get_save (menu_t *menu, game_save_t *save);

/** @brief The same path for the chosen game that runs in an emulator. */
path_t *cart_load_get_emulator_save_path (menu_t *menu, int player);

/** @brief What the file of a game for an emulator says. */
typedef struct {
    char id[40];            /**< Its size and start, as these games have no header that is the same for all systems. Empty after an error. */
    bool has_nes_battery;   /**< neon64 saves only if the header says so. */
    const char *missing_chip;   /**< In the cartridge of an SNES game, but not in sodium64. Or NULL. */
    genesis_check_t genesis;    /**< For a file with a name of Genesis games: whether it is one, see genesis_header.h. */
    bool has_genesis_save;      /**< It has battery memory that the emulator keeps. */
} emulated_game_t;

/** @brief Read the start of the chosen game, with one search of its folder. Returns false if the file can't be opened. */
bool cart_load_read_emulated_game (menu_t *menu, emulated_game_t *game);

/** @brief The same as cart_load_get_save() for the chosen game that runs in an emulator. */
bool cart_load_get_emulator_save (menu_t *menu, cart_load_emu_type_t emu_type, const emulated_game_t *game, game_save_t *save);

/**
 * @brief Load an N64 ROM and its save data.
 * 
 * @param menu Pointer to the menu structure.
 * @param progress Callback function for progress updates.
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_n64_rom_and_save(menu_t *menu, flashcart_progress_callback_t progress);

/**
 * @brief Check what does not depend on the card before a 64DD disk is loaded.
 *
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_64dd_check(void);

/**
 * @brief Find the 64DD IPL (BIOS) for a disk.
 *
 * @param storage_prefix Storage prefix such as `sd:/`
 * @param region Region of the disk.
 * @return The path, or NULL if there is none. The caller frees it.
 */
path_t *cart_load_find_64dd_ipl(const char *storage_prefix, disk_region_t region);

/**
 * @brief Load the 64DD IPL (BIOS) and the disks in `menu->load.disk_slots`.
 * 
 * @param menu Pointer to the menu structure.
 * @param progress Callback function for progress updates.
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_64dd_ipl_and_disks(menu_t *menu, flashcart_progress_callback_t progress);

/**
 * @brief Load an emulator and its ROM.
 * 
 * @param menu Pointer to the menu structure.
 * @param emu_type The type of emulator to load.
 * @param progress Callback function for progress updates.
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_emulator(menu_t *menu, cart_load_emu_type_t emu_type, flashcart_progress_callback_t progress);

#endif /* CART_LOAD_H__ */
