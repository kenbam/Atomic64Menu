/**
 * @file menu_state.h
 * @brief Menu State
 * @ingroup menu 
 */

#ifndef MENU_STATE_H__
#define MENU_STATE_H__


#include <miniz.h>
#include <miniz_zip.h>
#include <time.h>
#include <surface.h>

#include "boot/boot.h"
#include "disk_info.h"
#include "emulator_choice.h"
#include "game_type.h"
#include "flashcart/flashcart.h"
#include "name_blocks.h"
#include "path.h"
#include "playtime.h"
#include "rom_info.h"
#include "settings.h"
#include "bookkeeping.h"
#include "suspend/suspend.h"


/** @brief Menu mode enumeration */
typedef enum {
    MENU_MODE_NONE,
    MENU_MODE_STARTUP,
    MENU_MODE_SUSPENDED,
    MENU_MODE_BROWSER,
    MENU_MODE_FILE_INFO,
    MENU_MODE_SYSTEM_INFO,
    MENU_MODE_IMAGE_VIEWER,
    MENU_MODE_TEXT_VIEWER,
    MENU_MODE_MUSIC_PLAYER,
    MENU_MODE_CREDITS,
    MENU_MODE_SETTINGS_EDITOR,
    MENU_MODE_RTC,
    MENU_MODE_CONTROLLER_PAK,
    MENU_MODE_VIRTUAL_PAKS,
    MENU_MODE_OLDER_SAVES,
    MENU_MODE_PAK_BACKUPS,
    MENU_MODE_PAK_FILE,
    MENU_MODE_FLASHCART,
    MENU_MODE_LOAD_ROM,
    MENU_MODE_LOAD_DISK,
    MENU_MODE_LOAD_EMULATOR,
    MENU_MODE_ERROR,
    MENU_MODE_FAULT,
    MENU_MODE_BOOT,
    MENU_MODE_FAVORITE,
    MENU_MODE_HISTORY,
    MENU_MODE_PLAYTIME,
    MENU_MODE_DISCOVER,
    MENU_MODE_SIMILAR,
    MENU_MODE_CHEATS,
    MENU_MODE_EXTRACT_FILE,
    MENU_MODE_MANUAL_VIEWER,
    MENU_MODE_BACKGROUND_PICKER,
    MENU_MODE_PLAYERS,
    MENU_MODE_TAKE_SAVE
} menu_mode_t;

/** @brief File entry type enumeration */
typedef enum {
    ENTRY_TYPE_DIR,
    ENTRY_TYPE_DISK,
    ENTRY_TYPE_EMULATOR,  
    ENTRY_TYPE_IMAGE,
    ENTRY_TYPE_MUSIC,
    ENTRY_TYPE_OTHER,
    ENTRY_TYPE_PLAYLIST,
    ENTRY_TYPE_ROM,
    ENTRY_TYPE_ROM_CHEAT,
    ENTRY_TYPE_ROM_PATCH,
    ENTRY_TYPE_SAVE,
    ENTRY_TYPE_TEXT,
    ENTRY_TYPE_ARCHIVE,
    ENTRY_TYPE_ARCHIVED,
    __ENTRY_TYPE_COUNT
} entry_type_t;

/** @brief File Entry Structure */
typedef struct {
    char *name;             /**< This and path are in the names of the list */
    char *path;
    entry_type_t type;
    const game_system_t *system;    /**< That a folder is named after, or NULL. Only valid with knows_system, see browser_entry.c. */
    int64_t size;
    int32_t index;
    bool looked_up;         /**< If game and last_played are known, see browser_entry.c. For a song, if is_old is. */
    uint16_t library;       /**< Number of games in the library at that time */
    bool is_old;            /**< A WAV64 for an older menu */
    bool knows_system;
    int32_t game;           /**< In the library, -1 if it is not there */
    time_t last_played;
} entry_t;

/** @brief Browser sort mode */
typedef enum {
    BROWSER_SORT_CUSTOM,
    BROWSER_SORT_AZ,
    BROWSER_SORT_ZA,
} browser_sort_t;

typedef enum {
    BROWSER_PICKER_NONE = 0,
    BROWSER_PICKER_MENU_BGM = 1,
    BROWSER_PICKER_SCREENSAVER_LOGO = 2,
    BROWSER_PICKER_START_FOLDER = 3,
    BROWSER_PICKER_SONGS = 4,           /**< To play them, not for a setting */
} browser_picker_t;

typedef struct {
    path_t *disk_path;
    disk_info_t disk_info;
} disk_slot_entry_t;

/** @brief The disk to start with, followed by the ones the cartridge's button switches to. */
typedef struct {
    disk_slot_entry_t slot[FLASHCART_DISKS_MAX];
    int count;
} disk_slots_t;

/** @brief Menu Structure */
typedef struct {
    menu_mode_t mode;
    menu_mode_t next_mode;
    menu_mode_t tab;                    /**< The tab that was open last. What Start opens goes back to it. */

    const char *storage_prefix;
    settings_t settings;
    bookkeeping_t bookkeeping;
    playtime_db_t playtime;
    boot_params_t *boot_params;

    char *error_message;
    flashcart_err_t flashcart_err;
    flashcart_err_t fault;              /**< Why the fault screen is shown */
    suspend_failure_t suspend_failure;  /**< What went wrong in the last game, and the player doesn't know it yet */
    bool fault_can_end;                 /**< The menu had started before, so it can go on */

    bool safe_start;                    /**< Z was held at power-on: nothing the player chose is used, as it may be what stops the menu */
    time_t current_time;
    bool has_left_game;                 /**< The panel in a game started the menu, which is like a reset */
    bool after_game;                    /**< A game ran before this start of the menu */
    uint32_t after_game_seconds;        /**< How long */
    bool bgm_reload_requested;
    bool screensaver_logo_reload_requested;
    char *runtime_bgm_override_file;
    char *runtime_screensaver_logo_file;

    struct {
        bool go_up;
        bool go_down;
        bool go_left;
        bool go_right;
        bool go_fast;
        bool repeated;                  /**< The direction is held down, this is not a new press */

        bool enter;
        bool back;
        bool options;
        bool settings;
        bool lz_context;
        bool look;
    } actions;

    struct {
        bool valid;
        bool reload;
        bool archive;
        bool playlist;
        mz_zip_archive zip;
        path_t *directory;
        entry_t *list;
        name_block_t *names;
        int32_t entries;
        entry_t *entry;
        int32_t selected;
        path_t* select_file;
        browser_sort_t sort_mode;
        browser_picker_t picker;
        path_t *picker_root;
        path_t *picker_return_file;
        menu_mode_t picker_return_mode;
    } browser;

    struct {
        path_t *rom_path;
        rom_info_t rom_info;
        path_t *disk_path;          /**< Disk to open, NULL for the selected file of the browser */
        disk_slots_t disk_slots;
        path_t *emulated_path;      /**< Game to open for an emulator */
        emulator_choice_t emulator; /**< What runs it, see cart_load_choose_emulator() */
        int32_t load_history_id;
        int32_t load_favorite_id;
        menu_mode_t back_mode;
    } load;

    struct {
        bool rom_file;
        bool disk_file;
        bool emulator_file;
        bool extract_file;
    } load_pending;

    struct {
        path_t *path;           // A file, or the folder of an older manual
        menu_mode_t return_mode;
    } manual;
} menu_t;


#endif
