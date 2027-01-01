/**
 * @file settings.h
 * @brief Menu Settings
 * @ingroup menu 
 */

#ifndef SETTINGS_H__
#define SETTINGS_H__

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SCREENSAVER_STYLE_DVD = 0,
    SCREENSAVER_STYLE_PIPES = 1,
    SCREENSAVER_STYLE_GRADIENT = 2,
    SCREENSAVER_STYLE_RANDOM = 3,
    SCREENSAVER_STYLE_ATTRACT = 4,
    SCREENSAVER_STYLE_PIPES_OLD = 5,    /**< Only in older settings files, now SCREENSAVER_STYLE_PIPES */
    SCREENSAVER_STYLE_MYSTIFY = 6,
} screensaver_style_t;

typedef enum {
    START_ON_LAST_TAB = 0,
    START_ON_FILES = 1,
    START_ON_DISCOVER = 2,
} start_on_t;

/** @brief Settings Structure */
typedef struct {
    /** @brief Settings version */
    int schema_revision;

    /** @brief First run of the menu */
    bool first_run;

    /** @brief Use 60 Hz refresh rate on a PAL console */
    bool pal60_enabled;
    
    /** @brief Use 60 Hz refresh rate on a PAL console with certain mods that do not properly the video output */
    bool pal60_compatibility_mode;

    /** @brief Direct the VI to force progressive scan output at 240p. Meant for TVs and other devices which struggle to display interlaced video. */
    bool force_progressive_scan;

    /** @brief Show files/directories that are filtered in the browser */
    bool show_protected_entries;

    /** @brief Tab to start on, a start_on_t */
    int start_on;

    /** @brief For START_ON_LAST_TAB, as numbered in start_tab.c */
    int last_tab;

    /** @brief Default directory to navigate to when menu loads */
    char *default_directory;

    /** @brief Put saves into separate directory */
    bool use_saves_folder;

    /** @brief What runs Game Boy games if both emulators are on the card, a game_boy_emulator_t */
    int game_boy_emulator;

    /** @brief Show saves folder in file browser */ 
    bool show_saves_folder;

    /** @brief List or covers, see list_view.h */
    int list_view;

    /** @brief Browser sort mode (0=custom, 1=A-Z, 2=Z-A) */
    int browser_sort_mode;

    /** @brief Browser random mode (0=any game, 1=unplayed, 2=underplayed, 3=favorites, 4=smart) */
    int browser_random_mode;

    /** @brief Players chosen for "Tonight" in Discover, 0 for the number of controllers. Forgotten at power off. */
    int tonight_players;

    /** @brief Number of the look (see look_name()), 0 for Classic */
    int look;

    /** @brief Color theme of the Classic look (see ui_components_theme_name()) */
    int ui_theme;

    /** @brief Draw semi-transparent panel behind main content text areas */
    bool text_panel_enabled;

    /** @brief Alpha for text panel (0-255) */
    uint8_t text_panel_alpha;

    /** @brief Show rom file extensions in browser */
    bool show_browser_file_extensions;

    /** @brief Show rom tags in browser */
    bool show_browser_rom_tags;

    /** @brief Enable Background music */
    bool bgm_enabled;
    /** @brief Name of the background picture, to show it in the settings. The picture itself is in menu/cache. */
    char *background_file;
    /** @brief Absolute SD path to selected menu music file (empty = auto default) */
    char *bgm_file;

    /** @brief Screensaver, a screensaver_style_t */
    int screensaver_style;

    /** @brief Absolute SD path to selected screensaver logo PNG (empty = auto default) */
    char *screensaver_logo_file;

    /** @brief Idle time before screensaver activates (seconds, 5-300) */
    uint16_t screensaver_wait_seconds;

    /** @brief Turn the DVD logo around inside the border that a CRT hides, not at the edge of the picture */
    bool screensaver_crt_border;

    /** @brief Use an animated bar visualizer instead of static background image */
    bool background_visualizer_enabled;
    /** @brief Visualizer style (0=bars, 1=pulse wash, 2=sunburst) */
    int background_visualizer_style;
    /** @brief Visualizer intensity (0=subtle, 1=normal, 2=full) */
    int background_visualizer_intensity;
    /** @brief Animate selected file-list row text with theme-based rainbow shimmer */
    bool selected_row_shimmer_enabled;

    /** @brief Show boxes and cartridges as 3D objects */
    bool objects_3d_enabled;

    /** @brief Enable Sound effects within the menu */
    bool soundfx_enabled;

    /** @brief Enable rumble feedback within the menu */
    bool rumble_enabled;

#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    /** @brief Show progress bar when loading a ROM */
    bool loading_progress_bar_enabled;

    /** @brief Enable the ability to bypass the menu and instantly load a ROM on power and reset button */
    bool rom_autoload_enabled;
#else
    /** @brief Enable the ability to bypass the menu and instantly load a ROM on reset button */
    bool rom_fast_reboot_enabled;

    /** @brief Open a panel in N64 games when the player holds R, Z and Start */
    bool in_game_panel;
#endif

    /** @brief A path to the autoloaded ROM */
    char *rom_autoload_path;

    /** @brief A filename of the autoloaded ROM */
    char *rom_autoload_filename;

} settings_t;


/** @brief Init settings path */
void settings_init (char *path);
/** @brief The settings to load */
void settings_load (settings_t *settings);
/** @brief Forget what config.ini says, for tests that must not depend on the card. The file stays as it is. */
void settings_set_defaults (settings_t *settings);

/** @brief Whether the file is there but could not be read. Nothing is saved then, or the file would be lost. */
bool settings_is_unreadable (void);
/** @brief The settings to save. False if they are not on the card. */
bool settings_save (settings_t *settings);
/** @brief Save a second after the last change or button, 5 seconds after the change at the latest. A scrolling list stops for about 100 ms. */
void settings_save_soon (void);
/** @brief Change a text. Without memory it stays as it was. */
void settings_set_string (char **setting, const char *value);
/** @brief Try a failed save again now. For the start of a game. */
void settings_save_again (settings_t *settings);
/** @brief Whether a change could not be saved, also not later. True once until a save works again. */
bool settings_take_failure (void);
/** @brief Do the save that settings_save_soon asked for when it is time: later while `busy`, right away if `now` is set */
void settings_poll (settings_t *settings, bool busy, bool now);
/** @brief Give all settings their defaults and save them. menu_apply_settings() makes them visible. */
void settings_reset (settings_t *settings);

#endif
