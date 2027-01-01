#include <rdk.h>

#include "emulator_choice.h"
#include "list_view.h"
#include "save_retry.h"
#include "settings.h"
#include "utils/fs.h"
#include "utils/ini_file.h"


static char *settings_path = NULL;


static settings_t init = {
    .schema_revision = 1,
    .first_run = true,
    .pal60_enabled = false,
    .pal60_compatibility_mode = true,
    .force_progressive_scan = false,
    .show_protected_entries = false,
    .start_on = START_ON_DISCOVER,
    .last_tab = 0,
    .default_directory = "/",
    .use_saves_folder = true,
    .game_boy_emulator = GAME_BOY_GB64,     // Whoever has it also has saves for it
    .show_saves_folder = false,
    .list_view = LIST_VIEW_NOT_CHOSEN,
    .browser_sort_mode = 1,
    .browser_random_mode = 0,
    .look = 2,               // Atomic, see looks[] in look.c. Without an Expansion Pak it is Classic.
    .ui_theme = 0,
    .text_panel_enabled = true,
    .text_panel_alpha = 112,
    .objects_3d_enabled = true,
    .soundfx_enabled = false,
    .background_file = "",
    .bgm_file = "",
    .screensaver_style = SCREENSAVER_STYLE_DVD,
    .screensaver_logo_file = "",
    .screensaver_wait_seconds = 30,
    .screensaver_crt_border = false,
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    .rom_autoload_enabled = false,
    .rom_autoload_path = "",
    .rom_autoload_filename = "",
    .loading_progress_bar_enabled = true,
#else
    .rom_fast_reboot_enabled = false,
    .in_game_panel = false,
#endif    
    /* Beta feature flags (should always init to default) */
    .show_browser_file_extensions = true,
    .show_browser_rom_tags = true,
    .bgm_enabled = true,
    .background_visualizer_enabled = false,
    .background_visualizer_style = 0,
    .background_visualizer_intensity = 1,
    .selected_row_shimmer_enabled = true,
    .rumble_enabled = false,
};


void settings_init (char *path) {
    if (settings_path) {
        free(settings_path);
    }
    settings_path = strdup(path);
}

#define SAVE_DELAY_US   (1000000)
#define SAVE_LATEST_US  (5000000)

static bool save_pending = false;
static save_retry_t retry;
static uint64_t first_change_us;
static uint64_t last_change_us;

/** The file is there but could not be read, so it must not be replaced with defaults. */
static bool load_failed = false;

bool settings_is_unreadable (void) {
    return load_failed;
}

void settings_set_string (char **setting, const char *value) {
    char *copy = strdup(value);
    if (copy) {
        free(*setting);
        *setting = copy;
    }
}

static void load_string (char **setting, mini_t *ini, const char *group, const char *id, const char *fallback) {
    settings_set_string(setting, mini_get_string(ini, group, id, fallback));
}

/** Without a file, everything gets its default. */
static void read_settings (settings_t *settings, mini_t *ini) {
    settings->schema_revision = mini_get_int(ini, "menu", "schema_revision", init.schema_revision);
    settings->first_run = mini_get_bool(ini, "menu", "first_run", init.first_run);
    settings->pal60_enabled = mini_get_bool(ini, "menu", "pal60", init.pal60_enabled); // TODO: consider changing file setting name
    settings->pal60_compatibility_mode = mini_get_bool(ini, "menu", "pal60_compatibility_mode", init.pal60_compatibility_mode);
    settings->force_progressive_scan = mini_get_bool(ini, "menu", "force_progressive_scan", init.force_progressive_scan);
    settings->show_protected_entries = mini_get_bool(ini, "menu", "show_protected_entries", init.show_protected_entries);
    // Whoever used the menu before the setting existed started in the files.
    settings->start_on = mini_get_int(ini, "menu", "start_on", ini ? START_ON_LAST_TAB : init.start_on);
    settings->last_tab = mini_get_int(ini, "menu", "last_tab", init.last_tab);
    load_string(&settings->default_directory, ini, "menu", "default_directory", init.default_directory);
    settings->use_saves_folder = mini_get_bool(ini, "menu", "use_saves_folder", init.use_saves_folder);
    settings->game_boy_emulator = mini_get_int(ini, "menu", "game_boy_emulator", init.game_boy_emulator) == GAME_BOY_ATOMIC ? GAME_BOY_ATOMIC : GAME_BOY_GB64;
    settings->show_saves_folder = mini_get_bool(ini, "menu", "show_saves_folder", init.show_saves_folder);
    // Older menus saved "grid_view", also if nobody chose it. Only the grid was surely chosen.
    settings->list_view = mini_get_int(ini, "menu", "list_view", mini_get_bool(ini, "menu", "grid_view", false) ? LIST_VIEW_GRID : init.list_view);
    settings->browser_sort_mode = mini_get_int(ini, "menu", "browser_sort_mode", init.browser_sort_mode);
    settings->browser_random_mode = mini_get_int(ini, "menu", "browser_random_mode", init.browser_random_mode);
    settings->look = mini_get_int(ini, "menu", "look", ini ? 0 : init.look);    // An older menu had only Classic
    settings->tonight_players = mini_get_int(ini, "menu", "tonight_players", 0);
    if (settings->tonight_players < 0 || settings->tonight_players > 4 || (settings->tonight_players != 0 && sys_reset_type() == RESET_COLD)) {
        settings->tonight_players = 0;
        settings_save_soon();
    }
    settings->ui_theme = mini_get_int(ini, "menu", "ui_theme", init.ui_theme);
    settings->text_panel_enabled = mini_get_bool(ini, "menu", "text_panel_enabled", init.text_panel_enabled);
    int text_panel_alpha = mini_get_int(ini, "menu", "text_panel_alpha", init.text_panel_alpha);
    if (text_panel_alpha < 0) {
        text_panel_alpha = 0;
    } else if (text_panel_alpha > 255) {
        text_panel_alpha = 255;
    }
    settings->text_panel_alpha = (uint8_t)text_panel_alpha;
    settings->objects_3d_enabled = mini_get_bool(ini, "menu", "objects_3d_enabled", init.objects_3d_enabled);
    settings->soundfx_enabled = mini_get_bool(ini, "menu", "soundfx_enabled", init.soundfx_enabled);
    load_string(&settings->background_file, ini, "menu", "background_file", init.background_file);
    load_string(&settings->bgm_file, ini, "menu", "bgm_file", init.bgm_file);
    settings->screensaver_style = mini_get_int(ini, "menu", "screensaver_style", init.screensaver_style);
    if (settings->screensaver_style < SCREENSAVER_STYLE_DVD || settings->screensaver_style > SCREENSAVER_STYLE_MYSTIFY) {
        settings->screensaver_style = init.screensaver_style;
    } else if (settings->screensaver_style == SCREENSAVER_STYLE_PIPES_OLD) {
        settings->screensaver_style = SCREENSAVER_STYLE_PIPES;
    }
    load_string(&settings->screensaver_logo_file, ini, "menu", "screensaver_logo_file", init.screensaver_logo_file);
    int screensaver_wait_seconds = mini_get_int(ini, "menu", "screensaver_wait_seconds", init.screensaver_wait_seconds);
    if (screensaver_wait_seconds < 5) screensaver_wait_seconds = 5;
    if (screensaver_wait_seconds > 300) screensaver_wait_seconds = 300;
    settings->screensaver_wait_seconds = (uint16_t)screensaver_wait_seconds;
    settings->screensaver_crt_border = mini_get_bool(ini, "menu", "screensaver_crt_border", init.screensaver_crt_border);

#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    settings->rom_autoload_enabled = mini_get_bool(ini, "menu", "autoload_rom_enabled", init.rom_autoload_enabled);
    load_string(&settings->rom_autoload_path, ini, "autoload", "rom_path", init.rom_autoload_path);
    load_string(&settings->rom_autoload_filename, ini, "autoload", "rom_filename", init.rom_autoload_filename);
    settings->loading_progress_bar_enabled = mini_get_bool(ini, "menu", "loading_progress_bar_enabled", init.loading_progress_bar_enabled);
#else
    settings->in_game_panel = mini_get_bool(ini, "menu", "in_game_panel", init.in_game_panel);
    settings->rom_fast_reboot_enabled = mini_get_bool(ini, "menu", "reboot_rom_enabled", init.rom_fast_reboot_enabled);
#endif
    /* Beta feature flags, they might not be in the file */
    settings->show_browser_file_extensions = mini_get_bool(ini, "menu", "show_browser_file_extensions", init.show_browser_file_extensions);
    settings->show_browser_rom_tags = mini_get_bool(ini, "menu", "show_browser_rom_tags", init.show_browser_rom_tags);
    settings->bgm_enabled = mini_get_bool(
        ini,
        "menu",
        "bgm_enabled",
        mini_get_bool(ini, "menu_beta_flag", "bgm_enabled", init.bgm_enabled)
    );
    settings->background_visualizer_enabled = mini_get_bool(ini, "menu_beta_flag", "background_visualizer_enabled", init.background_visualizer_enabled);
    settings->background_visualizer_style = mini_get_int(ini, "menu_beta_flag", "background_visualizer_style", init.background_visualizer_style);
    if (settings->background_visualizer_style < 0 || settings->background_visualizer_style > 3) {
        settings->background_visualizer_style = init.background_visualizer_style;
    }
    settings->background_visualizer_intensity = mini_get_int(ini, "menu_beta_flag", "background_visualizer_intensity", init.background_visualizer_intensity);
    if (settings->background_visualizer_intensity < 0 || settings->background_visualizer_intensity > 2) {
        settings->background_visualizer_intensity = init.background_visualizer_intensity;
    }
    settings->selected_row_shimmer_enabled = mini_get_bool(ini, "menu_beta_flag", "selected_row_shimmer_enabled", init.selected_row_shimmer_enabled);
    settings->rumble_enabled = mini_get_bool(ini, "menu_beta_flag", "rumble_enabled", init.rumble_enabled);
}

void settings_load (settings_t *settings) {
    if (!settings_path) {
        return;
    }

    mini_t *ini = ini_load(settings_path);
    load_failed = !ini && !file_is_missing(settings_path);
    if (!ini) {
        settings_save(&init);
    }
    read_settings(settings, ini);
    mini_free(ini);
}

void settings_set_defaults (settings_t *settings) {
    read_settings(settings, NULL);
}

void settings_save_soon (void) {
    last_change_us = get_ticks_us();
    if (!save_pending) {
        first_change_us = last_change_us;
    }
    save_pending = true;
}

void settings_poll (settings_t *settings, bool busy, bool now) {
    if (busy) {
        last_change_us = get_ticks_us();
    }
    uint64_t time = get_ticks_us();
    if (save_pending && (now || time - last_change_us > SAVE_DELAY_US || time - first_change_us > SAVE_LATEST_US)) {
        settings_save(settings);
    } else if (save_retry_is_due(&retry)) {
        settings_save(settings);
    }
}

void settings_save_again (settings_t *settings) {
    if (retry.pending) {
        settings_save(settings);
    }
}

bool settings_take_failure (void) {
    return save_retry_take_failure(&retry);
}

bool settings_save (settings_t *settings) {
    save_pending = false;
    if (!settings_path || load_failed) {
        return false;
    }
    mini_t *ini = mini_create(settings_path);

    mini_set_int(ini, "menu", "schema_revision", settings->schema_revision);
    mini_set_bool(ini, "menu", "first_run", settings->first_run);
    mini_set_bool(ini, "menu", "pal60", settings->pal60_enabled);
    mini_set_bool(ini, "menu", "pal60_compatibility_mode", settings->pal60_compatibility_mode);
    mini_set_bool(ini, "menu", "force_progressive_scan", settings->force_progressive_scan);
    mini_set_bool(ini, "menu", "show_protected_entries", settings->show_protected_entries);
    mini_set_int(ini, "menu", "start_on", settings->start_on);
    mini_set_int(ini, "menu", "last_tab", settings->last_tab);
    mini_set_string(ini, "menu", "default_directory", settings->default_directory);
    mini_set_bool(ini, "menu", "use_saves_folder", settings->use_saves_folder);
    mini_set_int(ini, "menu", "game_boy_emulator", settings->game_boy_emulator);
    mini_set_bool(ini, "menu", "show_saves_folder", settings->show_saves_folder);
    mini_set_int(ini, "menu", "list_view", settings->list_view);
    mini_set_int(ini, "menu", "browser_sort_mode", settings->browser_sort_mode);
    mini_set_int(ini, "menu", "browser_random_mode", settings->browser_random_mode);
    mini_set_int(ini, "menu", "look", settings->look);
    mini_set_int(ini, "menu", "tonight_players", settings->tonight_players);
    mini_set_int(ini, "menu", "ui_theme", settings->ui_theme);
    mini_set_bool(ini, "menu", "text_panel_enabled", settings->text_panel_enabled);
    mini_set_int(ini, "menu", "text_panel_alpha", settings->text_panel_alpha);
    mini_set_bool(ini, "menu", "objects_3d_enabled", settings->objects_3d_enabled);
    mini_set_bool(ini, "menu", "soundfx_enabled", settings->soundfx_enabled);
    mini_set_string(ini, "menu", "background_file", settings->background_file);
    mini_set_string(ini, "menu", "bgm_file", settings->bgm_file ? settings->bgm_file : "");
    mini_set_int(ini, "menu", "screensaver_style", settings->screensaver_style);
    mini_set_string(ini, "menu", "screensaver_logo_file", settings->screensaver_logo_file ? settings->screensaver_logo_file : "");
    mini_set_int(ini, "menu", "screensaver_wait_seconds", settings->screensaver_wait_seconds);
    mini_set_bool(ini, "menu", "screensaver_crt_border", settings->screensaver_crt_border);
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    mini_set_bool(ini, "menu", "autoload_rom_enabled", settings->rom_autoload_enabled);
    mini_set_string(ini, "autoload", "rom_path", settings->rom_autoload_path);
    mini_set_string(ini, "autoload", "rom_filename", settings->rom_autoload_filename);
    mini_set_bool(ini, "menu", "loading_progress_bar_enabled", settings->loading_progress_bar_enabled);
#else
    mini_set_bool(ini, "menu", "in_game_panel", settings->in_game_panel);
    mini_set_bool(ini, "menu", "reboot_rom_enabled", settings->rom_fast_reboot_enabled);
#endif

    mini_set_bool(ini, "menu", "bgm_enabled", settings->bgm_enabled);

    /* Beta feature flags, they should not save until production ready! */
    // mini_set_bool(ini, "menu", "show_browser_file_extensions", settings->show_browser_file_extensions);
    // mini_set_bool(ini, "menu", "show_browser_rom_tags", settings->show_browser_rom_tags);
    // mini_set_bool(ini, "menu_beta_flag", "bgm_enabled", settings->bgm_enabled);
    mini_set_bool(ini, "menu_beta_flag", "background_visualizer_enabled", settings->background_visualizer_enabled);
    mini_set_int(ini, "menu_beta_flag", "background_visualizer_style", settings->background_visualizer_style);
    mini_set_int(ini, "menu_beta_flag", "background_visualizer_intensity", settings->background_visualizer_intensity);
    mini_set_bool(ini, "menu_beta_flag", "selected_row_shimmer_enabled", settings->selected_row_shimmer_enabled);
    // mini_set_bool(ini, "menu_beta_flag", "rumble_enabled", settings->rumble_enabled);

    bool saved = ini_save(ini);
    save_retry_note(&retry, saved);

    mini_free(ini);
    return saved;
}

void settings_reset (settings_t *settings) {
    // The saves stay where they are, so the menu has to look in the same place and use the same emulator.
    bool use_saves_folder = settings->use_saves_folder;
    int game_boy_emulator = settings->game_boy_emulator;
    read_settings(settings, NULL);
    settings->use_saves_folder = use_saves_folder;
    settings->game_boy_emulator = game_boy_emulator;
    settings->first_run = false;
    settings_save(settings);
}
