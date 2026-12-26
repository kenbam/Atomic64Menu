#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "../sound.h"
#include "../settings.h"
#include "../path.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "views.h"

static bool show_message_reset_settings = false;

#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
static void set_loading_progress_bar_enabled_type (menu_t *menu, void *arg) {
    menu->settings.loading_progress_bar_enabled = (bool)(uintptr_t)(arg);
    settings_save_soon();
}
#endif

static void set_protected_entries_type (menu_t *menu, void *arg) {
    menu->settings.show_protected_entries = (bool)(uintptr_t)(arg);
    settings_save_soon();

    menu->browser.reload = true;
}

static void set_use_saves_folder_type (menu_t *menu, void *arg) {
    menu->settings.use_saves_folder = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_show_saves_folder_type (menu_t *menu, void *arg) {
    menu->settings.show_saves_folder = (bool)(uintptr_t)(arg);
    settings_save_soon();

    menu->browser.reload = true;
}

static void set_objects_3d (menu_t *menu, void *arg) {
    menu->settings.objects_3d_enabled = (bool)(uintptr_t)(arg);
}

static void set_soundfx_enabled_type (menu_t *menu, void *arg) {
    menu->settings.soundfx_enabled = (bool)(uintptr_t)(arg);
    sound_use_sfx(menu->settings.soundfx_enabled);
    settings_save_soon();
}

static void set_bgm_enabled_type (menu_t *menu, void *arg) {
    menu->settings.bgm_enabled = (bool)(uintptr_t)(arg);
    menu->bgm_reload_requested = true;
    settings_save_soon();
}

static void set_menu_music_file_auto (menu_t *menu, void *arg) {
    (void)arg;

    if (menu->settings.bgm_file) {
        free(menu->settings.bgm_file);
    }
    menu->settings.bgm_file = strdup("");
    menu->bgm_reload_requested = true;
    settings_save_soon();
}

static void open_menu_music_picker (menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_MENU_BGM, "/menu/music");
}

static void set_screensaver_logo_file_auto (menu_t *menu, void *arg) {
    (void)arg;

    if (menu->settings.screensaver_logo_file) {
        free(menu->settings.screensaver_logo_file);
    }
    menu->settings.screensaver_logo_file = strdup("");
    menu->screensaver_logo_reload_requested = true;
    settings_save_soon();
}

static void set_screensaver_style_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_style = (int)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_smooth_mode_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_smooth_mode = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_wait_seconds_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_wait_seconds = (uint16_t)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_margin_left_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_margin_left = (uint8_t)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_margin_right_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_margin_right = (uint8_t)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_margin_top_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_margin_top = (uint8_t)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_margin_bottom_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_margin_bottom = (uint8_t)(uintptr_t)(arg);
    settings_save_soon();
}

static void open_screensaver_logo_picker (menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_SCREENSAVER_LOGO, "/menu/screensavers");
}

static void set_text_panel_enabled_type (menu_t *menu, void *arg) {
    menu->settings.text_panel_enabled = (bool)(uintptr_t)(arg);
    ui_components_set_text_panel(menu->settings.text_panel_enabled, menu->settings.text_panel_alpha);
    settings_save_soon();
}

static void set_text_panel_alpha_type (menu_t *menu, void *arg) {
    menu->settings.text_panel_alpha = (uint8_t)(uintptr_t)(arg);
    ui_components_set_text_panel(menu->settings.text_panel_enabled, menu->settings.text_panel_alpha);
    settings_save_soon();
}

static void set_ui_theme_type(menu_t *menu, void *arg) {
    int theme = (int)(uintptr_t)arg;
    int max_theme = ui_components_theme_count() - 1;
    if (theme < 0 || theme > max_theme) {
        theme = 0;
    }
    menu->settings.ui_theme = theme;
    ui_components_set_theme(menu->settings.ui_theme);
    settings_save_soon();
}

static void open_background_picker (menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_BACKGROUND, "/menu/backgrounds");
}

#ifndef FEATURE_AUTOLOAD_ROM_ENABLED
static void set_use_rom_fast_reboot_enabled_type (menu_t *menu, void *arg) {
    menu->settings.rom_fast_reboot_enabled = (bool)(uintptr_t)(arg);
    settings_save_soon();
}
#endif

static void set_background_visualizer_enabled_type (menu_t *menu, void *arg) {
    menu->settings.background_visualizer_enabled = (bool)(uintptr_t)(arg);
    ui_components_background_set_visualizer(menu->settings.background_visualizer_enabled);
    sound_bgm_meter_enable(menu->settings.background_visualizer_enabled);
    settings_save_soon();
}

static void set_background_visualizer_style_type (menu_t *menu, void *arg) {
    menu->settings.background_visualizer_style = (int)(uintptr_t)(arg);
    ui_components_background_set_visualizer_style(menu->settings.background_visualizer_style);
    settings_save_soon();
}

static void set_background_visualizer_intensity_type (menu_t *menu, void *arg) {
    menu->settings.background_visualizer_intensity = (int)(uintptr_t)(arg);
    ui_components_background_set_visualizer_intensity(menu->settings.background_visualizer_intensity);
    settings_save_soon();
}

static void set_selected_row_shimmer_enabled_type (menu_t *menu, void *arg) {
    menu->settings.selected_row_shimmer_enabled = (bool)(uintptr_t)(arg);
    ui_components_set_selected_row_shimmer(menu->settings.selected_row_shimmer_enabled);
    settings_save_soon();
}

#ifdef BETA_SETTINGS
static void set_pal60_type (menu_t *menu, void *arg) {
    menu->settings.pal60_enabled = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_mod_pal60_compatibility_type (menu_t *menu, void *arg) {
    menu->settings.pal60_compatibility_mode = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_show_browser_file_extensions_type(menu_t *menu, void *arg) {
    menu->settings.show_browser_file_extensions = (bool)(uintptr_t)(arg);
    settings_save_soon();
    menu->browser.reload = true;
}

static void set_show_browser_rom_tags_type (menu_t *menu, void *arg) {
    menu->settings.show_browser_rom_tags = (bool)(uintptr_t)(arg);
    settings_save_soon();
}
static void set_rumble_enabled_type (menu_t *menu, void *arg) {
    menu->settings.rumble_enabled = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

// static void set_use_default_settings (menu_t *menu, void *arg) {
//     // FIXME: add implementation
//     menu->browser.reload = true;
// }
#endif

#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
static int get_loading_progress_bar_enabled_current_selection (menu_t *menu) {
    return menu->settings.loading_progress_bar_enabled ? 0 : 1;
}

static component_context_menu_t set_loading_progress_bar_enabled_context_menu = {
    .get_default_selection = get_loading_progress_bar_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_loading_progress_bar_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_loading_progress_bar_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};
#endif

static int get_protected_entries_current_selection (menu_t *menu) {
    return menu->settings.show_protected_entries ? 0 : 1;
}

static component_context_menu_t set_protected_entries_type_context_menu = {
    .get_default_selection = get_protected_entries_current_selection,
    .list = {
        {.text = "On", .action = set_protected_entries_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_protected_entries_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_objects_3d_selection (menu_t *menu) {
    return menu->settings.objects_3d_enabled ? 0 : 1;
}

static component_context_menu_t set_objects_3d_context_menu = {
    .get_default_selection = get_objects_3d_selection,
    .list = {
        {.text = "On", .action = set_objects_3d, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_objects_3d, .arg = (void *)(uintptr_t)(false) },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static int get_soundfx_enabled_current_selection (menu_t *menu) {
    return menu->settings.soundfx_enabled ? 0 : 1;
}

static component_context_menu_t set_soundfx_enabled_type_context_menu = {
    .get_default_selection = get_soundfx_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_soundfx_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_soundfx_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_bgm_enabled_current_selection (menu_t *menu) {
    return menu->settings.bgm_enabled ? 0 : 1;
}

static component_context_menu_t set_bgm_enabled_type_context_menu = {
    .get_default_selection = get_bgm_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_bgm_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_bgm_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static component_context_menu_t set_menu_music_file_context_menu = {
    .list = {
        {.text = "Automatic", .action = set_menu_music_file_auto },
        {.text = "Choose a file...", .action = open_menu_music_picker },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static component_context_menu_t set_screensaver_logo_file_context_menu = {
    .list = {
        {.text = "DVD logo", .action = set_screensaver_logo_file_auto },
        {.text = "Choose a picture...", .action = open_screensaver_logo_picker },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};


static int get_screensaver_style_current_selection (menu_t *menu) {
    switch (menu->settings.screensaver_style) {
        case SCREENSAVER_STYLE_PIPES:
            return 1;
        case SCREENSAVER_STYLE_GRADIENT:
            return 2;
        case SCREENSAVER_STYLE_ATTRACT:
            return 3;
        case SCREENSAVER_STYLE_PIPES_GL:
            return 4;
        case SCREENSAVER_STYLE_MYSTIFY_GL:
            return 5;
        case SCREENSAVER_STYLE_RANDOM:
            return 6;
        case SCREENSAVER_STYLE_DVD:
        default:
            return 0;
    }
}

static component_context_menu_t set_screensaver_style_context_menu = {
    .get_default_selection = get_screensaver_style_current_selection,
    .list = {
        {.text = "DVD Logo", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_DVD) },
        {.text = "3D Pipes", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_PIPES) },
        {.text = "Living Gradient", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_GRADIENT) },
        {.text = "Attract Mode", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_ATTRACT) },
        {.text = "GL Pipes (Experimental)", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_PIPES_GL) },
        {.text = "GL Mystify (Experimental)", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_MYSTIFY_GL) },
        {.text = "Random", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_RANDOM) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_screensaver_smooth_mode_current_selection (menu_t *menu) {
    return menu->settings.screensaver_smooth_mode ? 0 : 1;
}

static component_context_menu_t set_screensaver_smooth_mode_context_menu = {
    .get_default_selection = get_screensaver_smooth_mode_current_selection,
    .list = {
        {.text = "On (60 FPS)", .action = set_screensaver_smooth_mode_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off (30 FPS)", .action = set_screensaver_smooth_mode_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_screensaver_wait_current_selection(menu_t *menu) {
    int seconds = menu->settings.screensaver_wait_seconds;
    if (seconds <= 5) return 0;
    if (seconds <= 10) return 1;
    if (seconds <= 15) return 2;
    if (seconds <= 30) return 3;
    if (seconds <= 45) return 4;
    if (seconds <= 60) return 5;
    if (seconds <= 120) return 6;
    return 7;
}

static component_context_menu_t set_screensaver_wait_context_menu = {
    .get_default_selection = get_screensaver_wait_current_selection,
    .list = {
        {.text = "5 sec", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(5) },
        {.text = "10 sec", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(10) },
        {.text = "15 sec", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(15) },
        {.text = "30 sec", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(30) },
        {.text = "45 sec", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(45) },
        {.text = "60 sec", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(60) },
        {.text = "2 min", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(120) },
        {.text = "5 min", .action = set_screensaver_wait_seconds_type, .arg = (void *)(uintptr_t)(300) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_screensaver_margin_selection(int v) {
    if (v <= 0) return 0;
    if (v <= 2) return 1;
    if (v <= 4) return 2;
    if (v <= 8) return 3;
    if (v <= 12) return 4;
    if (v <= 16) return 5;
    if (v <= 24) return 6;
    return 7;
}
static int get_screensaver_margin_left_current_selection (menu_t *menu) {
    return get_screensaver_margin_selection(menu->settings.screensaver_margin_left);
}
static int get_screensaver_margin_right_current_selection (menu_t *menu) {
    return get_screensaver_margin_selection(menu->settings.screensaver_margin_right);
}
static int get_screensaver_margin_top_current_selection (menu_t *menu) {
    return get_screensaver_margin_selection(menu->settings.screensaver_margin_top);
}
static int get_screensaver_margin_bottom_current_selection (menu_t *menu) {
    return get_screensaver_margin_selection(menu->settings.screensaver_margin_bottom);
}

#define SCREEN_MARGIN_MENU(name, getter, setter) \
static component_context_menu_t name = { \
    .get_default_selection = getter, \
    .list = { \
        {.text = "0 px", .action = setter, .arg = (void *)(uintptr_t)(0) }, \
        {.text = "2 px", .action = setter, .arg = (void *)(uintptr_t)(2) }, \
        {.text = "4 px", .action = setter, .arg = (void *)(uintptr_t)(4) }, \
        {.text = "8 px", .action = setter, .arg = (void *)(uintptr_t)(8) }, \
        {.text = "12 px", .action = setter, .arg = (void *)(uintptr_t)(12) }, \
        {.text = "16 px", .action = setter, .arg = (void *)(uintptr_t)(16) }, \
        {.text = "24 px", .action = setter, .arg = (void *)(uintptr_t)(24) }, \
        {.text = "32 px", .action = setter, .arg = (void *)(uintptr_t)(32) }, \
    COMPONENT_CONTEXT_MENU_LIST_END, \
}};

SCREEN_MARGIN_MENU(set_screensaver_margin_left_context_menu, get_screensaver_margin_left_current_selection, set_screensaver_margin_left_type)
SCREEN_MARGIN_MENU(set_screensaver_margin_right_context_menu, get_screensaver_margin_right_current_selection, set_screensaver_margin_right_type)
SCREEN_MARGIN_MENU(set_screensaver_margin_top_context_menu, get_screensaver_margin_top_current_selection, set_screensaver_margin_top_type)
SCREEN_MARGIN_MENU(set_screensaver_margin_bottom_context_menu, get_screensaver_margin_bottom_current_selection, set_screensaver_margin_bottom_type)

#undef SCREEN_MARGIN_MENU

static int get_text_panel_enabled_current_selection (menu_t *menu) {
    return menu->settings.text_panel_enabled ? 0 : 1;
}

static component_context_menu_t set_text_panel_enabled_type_context_menu = {
    .get_default_selection = get_text_panel_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_text_panel_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_text_panel_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_text_panel_alpha_current_selection (menu_t *menu) {
    if (menu->settings.text_panel_alpha <= 48) return 0;
    if (menu->settings.text_panel_alpha <= 80) return 1;
    if (menu->settings.text_panel_alpha <= 112) return 2;
    if (menu->settings.text_panel_alpha <= 144) return 3;
    return 4;
}

static component_context_menu_t set_text_panel_alpha_context_menu = {
    .get_default_selection = get_text_panel_alpha_current_selection,
    .list = {
        {.text = "Very Low", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(48) },
        {.text = "Low", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(80) },
        {.text = "Medium", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(112) },
        {.text = "High", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(144) },
        {.text = "Very High", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(176) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_ui_theme_current_selection(menu_t *menu) {
    int max_theme = ui_components_theme_count() - 1;
    if (menu->settings.ui_theme < 0 || menu->settings.ui_theme > max_theme) {
        return 0;
    }
    return menu->settings.ui_theme;
}

static component_context_menu_t set_ui_theme_context_menu = {
    .get_default_selection = get_ui_theme_current_selection,
    .list = {
        {.text = "Classic", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(0) },
        {.text = "Solarized", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(1) },
        {.text = "Gruvbox", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(2) },
        {.text = "CRT Green", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(3) },
        {.text = "Retrowave", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(4) },
        {.text = "Nord", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(5) },
        {.text = "Dracula", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(6) },
        {.text = "Amber Terminal", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(7) },
        {.text = "Ocean Teal", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(8) },
        {.text = "Monokai", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(9) },
        {.text = "One Dark", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(10) },
        {.text = "Tokyo Night", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(11) },
        {.text = "Catppuccin", .action = set_ui_theme_type, .arg = (void *)(uintptr_t)(12) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_use_saves_folder_current_selection (menu_t *menu) {
    return menu->settings.use_saves_folder ? 0 : 1;
}

static component_context_menu_t set_use_saves_folder_type_context_menu = {
    .get_default_selection = get_use_saves_folder_current_selection,
    .list = {
        {.text = "On", .action = set_use_saves_folder_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_use_saves_folder_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_show_saves_folder_current_selection (menu_t *menu) {
    return menu->settings.show_saves_folder ? 0 : 1;
}

static component_context_menu_t set_show_saves_folder_type_context_menu = {
    .get_default_selection = get_show_saves_folder_current_selection,
    .list = {
        {.text = "On", .action = set_show_saves_folder_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_show_saves_folder_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

#ifndef FEATURE_AUTOLOAD_ROM_ENABLED
static int get_use_rom_fast_reboot_current_selection (menu_t *menu) {
    return menu->settings.rom_fast_reboot_enabled ? 0 : 1;
}

static component_context_menu_t set_use_rom_fast_reboot_context_menu = {
    .get_default_selection = get_use_rom_fast_reboot_current_selection,
    .list = {
        {.text = "On", .action = set_use_rom_fast_reboot_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_use_rom_fast_reboot_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};
#endif

#ifdef BETA_SETTINGS
static int get_pal60_current_selection (menu_t *menu) {
    return menu->settings.pal60_enabled ? 0 : 1;
}

static component_context_menu_t set_pal60_type_context_menu = {
    .get_default_selection = get_pal60_current_selection,
    .list = {
        {.text = "On", .action = set_pal60_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_pal60_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_pal60_mod_compatibility_current_selection (menu_t *menu) {
    return menu->settings.pal60_compatibility_mode ? 0 : 1;
}

static component_context_menu_t set_pal60_mod_compatibility_type_context_menu = {
    .get_default_selection = get_pal60_mod_compatibility_current_selection,
    .list = {
        {.text = "On", .action = set_mod_pal60_compatibility_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_mod_pal60_compatibility_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_show_browser_file_extensions_current_selection (menu_t *menu) {
    return menu->settings.show_browser_file_extensions ? 0 : 1;
}

static component_context_menu_t set_show_browser_file_extensions_context_menu = {
    .get_default_selection = get_show_browser_file_extensions_current_selection,
    .list = {
        { .text = "On", .action = set_show_browser_file_extensions_type, .arg = (void *)(uintptr_t)(true) },
        { .text = "Off", .action = set_show_browser_file_extensions_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_show_browser_rom_tags_current_selection (menu_t *menu) {
    return menu->settings.show_browser_rom_tags ? 0 : 1;
}

static component_context_menu_t set_show_browser_rom_tags_context_menu = {
    .get_default_selection = get_show_browser_rom_tags_current_selection,
    .list = {
        {.text = "On", .action = set_show_browser_rom_tags_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_show_browser_rom_tags_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};
#endif

static int get_background_visualizer_enabled_current_selection (menu_t *menu) {
    return menu->settings.background_visualizer_enabled ? 0 : 1;
}

static component_context_menu_t set_background_visualizer_enabled_type_context_menu = {
    .get_default_selection = get_background_visualizer_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_background_visualizer_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_background_visualizer_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_background_visualizer_style_current_selection (menu_t *menu) {
    int style = menu->settings.background_visualizer_style;
    if (style < 0 || style > 3) {
        return 0;
    }
    return style;
}

static component_context_menu_t set_background_visualizer_style_context_menu = {
    .get_default_selection = get_background_visualizer_style_current_selection,
    .list = {
        {.text = "Bars", .action = set_background_visualizer_style_type, .arg = (void *)(uintptr_t)(0) },
        {.text = "Pulse Wash", .action = set_background_visualizer_style_type, .arg = (void *)(uintptr_t)(1) },
        {.text = "Sunburst", .action = set_background_visualizer_style_type, .arg = (void *)(uintptr_t)(2) },
        {.text = "Oscilloscope", .action = set_background_visualizer_style_type, .arg = (void *)(uintptr_t)(3) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_background_visualizer_intensity_current_selection (menu_t *menu) {
    int v = menu->settings.background_visualizer_intensity;
    if (v < 0 || v > 2) return 1;
    return v;
}

static component_context_menu_t set_background_visualizer_intensity_context_menu = {
    .get_default_selection = get_background_visualizer_intensity_current_selection,
    .list = {
        {.text = "Subtle", .action = set_background_visualizer_intensity_type, .arg = (void *)(uintptr_t)(0) },
        {.text = "Normal", .action = set_background_visualizer_intensity_type, .arg = (void *)(uintptr_t)(1) },
        {.text = "Full", .action = set_background_visualizer_intensity_type, .arg = (void *)(uintptr_t)(2) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_selected_row_shimmer_enabled_current_selection (menu_t *menu) {
    return menu->settings.selected_row_shimmer_enabled ? 0 : 1;
}

static component_context_menu_t set_selected_row_shimmer_enabled_context_menu = {
    .get_default_selection = get_selected_row_shimmer_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_selected_row_shimmer_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_selected_row_shimmer_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

#ifdef BETA_SETTINGS
static int get_rumble_enabled_current_selection (menu_t *menu) {
    return menu->settings.rumble_enabled ? 0 : 1;
}

static component_context_menu_t set_rumble_enabled_type_context_menu = {
    .get_default_selection = get_rumble_enabled_current_selection,
    .list = {
        {.text = "On", .action = set_rumble_enabled_type, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_rumble_enabled_type, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};
#endif

static void set_default_directory_top (menu_t *menu, void *arg) {
    free(menu->settings.default_directory);
    menu->settings.default_directory = strdup("/");
    settings_save_soon();
}

static component_context_menu_t set_default_directory_context_menu = { .list = {
    {.text = "Use the top folder", .action = set_default_directory_top },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static const char *get_default_directory (menu_t *menu) {
    return menu->settings.default_directory;
}

static const char *get_music_file (menu_t *menu) {
    const char *file = menu->settings.bgm_file;
    return file && file[0] ? file_basename((char *)file) : "Automatic";
}

static const char *get_screensaver_logo (menu_t *menu) {
    const char *file = menu->settings.screensaver_logo_file;
    return file && file[0] ? file_basename((char *)file) : "DVD logo";
}

static bool needs_objects_3d (menu_t *menu) {
    return is_memory_expanded();
}

static bool needs_text_panel (menu_t *menu) {
    return menu->settings.text_panel_enabled;
}

static bool needs_visualizer (menu_t *menu) {
    return menu->settings.background_visualizer_enabled;
}

static bool needs_music (menu_t *menu) {
    return menu->settings.bgm_enabled;
}

static bool needs_logo (menu_t *menu) {
    return menu->settings.screensaver_style == SCREENSAVER_STYLE_DVD || menu->settings.screensaver_style == SCREENSAVER_STYLE_RANDOM;
}

typedef struct {
    const char *name;
    component_context_menu_t *options;              // Choices. Their default selection is the current value.
    const char *(*get_value) (menu_t *menu);        // If the value is not one of the choices
    void (*action) (menu_t *menu, void *arg);       // Instead of choices
    bool (*is_needed) (menu_t *menu);               // Left out while another setting makes it useless
} setting_t;

static const setting_t settings[] = {
    { "Theme", .options = &set_ui_theme_context_menu },
    { "Background picture", .action = open_background_picker },
    { "Darken behind text", .options = &set_text_panel_enabled_type_context_menu },
    { "Darken strength", .options = &set_text_panel_alpha_context_menu, .is_needed = needs_text_panel },
    { "Shimmer on selected row", .options = &set_selected_row_shimmer_enabled_context_menu },
    { "Visualizer", .options = &set_background_visualizer_enabled_type_context_menu },
    { "Visualizer style", .options = &set_background_visualizer_style_context_menu, .is_needed = needs_visualizer },
    { "Visualizer strength", .options = &set_background_visualizer_intensity_context_menu, .is_needed = needs_visualizer },
    { "3D boxes and cartridges", .options = &set_objects_3d_context_menu, .is_needed = needs_objects_3d },
    { "Sound effects", .options = &set_soundfx_enabled_type_context_menu },
    { "Music", .options = &set_bgm_enabled_type_context_menu },
    { "Music file", .options = &set_menu_music_file_context_menu, .get_value = get_music_file, .is_needed = needs_music },
    { "Screensaver", .options = &set_screensaver_style_context_menu },
    { "Screensaver starts after", .options = &set_screensaver_wait_context_menu },
    { "Screensaver logo", .options = &set_screensaver_logo_file_context_menu, .get_value = get_screensaver_logo, .is_needed = needs_logo },
    { "Smooth screensaver", .options = &set_screensaver_smooth_mode_context_menu },
    { "Logo margin, left", .options = &set_screensaver_margin_left_context_menu, .is_needed = needs_logo },
    { "Logo margin, right", .options = &set_screensaver_margin_right_context_menu, .is_needed = needs_logo },
    { "Logo margin, top", .options = &set_screensaver_margin_top_context_menu, .is_needed = needs_logo },
    { "Logo margin, bottom", .options = &set_screensaver_margin_bottom_context_menu, .is_needed = needs_logo },
    { "Start in folder", .options = &set_default_directory_context_menu, .get_value = get_default_directory },
    { "Show hidden files", .options = &set_protected_entries_type_context_menu },
    { "Separate saves folder", .options = &set_use_saves_folder_type_context_menu },
    { "Show saves folder", .options = &set_show_saves_folder_type_context_menu },
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    { "Loading bar", .options = &set_loading_progress_bar_enabled_context_menu },
#else
    { "Reset restarts the game", .options = &set_use_rom_fast_reboot_context_menu },
#endif
#ifdef BETA_SETTINGS
    { "PAL60 (after a restart)", .options = &set_pal60_type_context_menu },
    { "PAL60 mod compatibility", .options = &set_pal60_mod_compatibility_type_context_menu },
    { "Hide file extensions", .options = &set_show_browser_file_extensions_context_menu },
    { "Hide tags in names", .options = &set_show_browser_rom_tags_context_menu },
    { "Rumble", .options = &set_rumble_enabled_type_context_menu },
#endif
};

#define SETTING_COUNT   ((int)(sizeof(settings) / sizeof(settings[0])))
#define ROW_HEIGHT      (19)
#define ROWS            (17)
#define LIST_Y          (VISIBLE_AREA_Y0 + 40)
#define NAME_X          (VISIBLE_AREA_X0 + 20)
#define VALUE_X         (VISIBLE_AREA_X0 + 270)
#define SCROLLBAR_X     (VISIBLE_AREA_X1 - 18)

static int selected = 0;                    // In the rows that are shown
static const setting_t *shown[SETTING_COUNT];
static int shown_count;

static void update_shown (menu_t *menu) {
    shown_count = 0;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (!settings[i].is_needed || settings[i].is_needed(menu)) {
            shown[shown_count++] = &settings[i];
        }
    }
    if (selected >= shown_count) {
        selected = shown_count - 1;
    }
}

/** On and off are switched without opening the choices. */
static bool is_switch (const setting_t *setting) {
    const component_context_menu_t *options = setting->options;
    return options && strncmp(options->list[0].text, "On", 2) == 0 && options->list[1].text && !options->list[2].text;
}

static const char *get_value (menu_t *menu, const setting_t *setting) {
    if (setting->get_value) {
        const char *value = setting->get_value(menu);
        return value ? value : "";
    }
    if (!setting->options) {
        return "Choose...";
    }
    return setting->options->list[setting->options->get_default_selection(menu)].text;
}

static void process (menu_t *menu) {
    const setting_t *setting = shown[selected];
    if (setting->options && ui_components_context_menu_process(menu, setting->options)) {
        return;
    }

    if (show_message_reset_settings) {
        if (menu->actions.enter) {
            show_message_reset_settings = false;
            settings_reset_to_defaults();
            menu_show_error(menu, "The settings are reset.\n\nRestart the N64 to use them.");
        } else if (menu->actions.back) {
            show_message_reset_settings = false;
            sound_play_effect(SFX_EXIT);
        }
        return;
    }

    if (menu->actions.enter) {
        if (is_switch(setting)) {
            component_context_menu_t *options = setting->options;
            int other = options->get_default_selection(menu) == 0 ? 1 : 0;
            options->list[other].action(menu, options->list[other].arg);
        } else if (setting->options) {
            setting->options->title = setting->name;
            ui_components_context_menu_show(setting->options);
            if (setting->options->get_default_selection) {
                setting->options->row_selected = setting->options->get_default_selection(menu);
            }
        } else {
            setting->action(menu, NULL);
        }
        sound_play_effect(is_switch(setting) ? SFX_SETTING : SFX_ENTER);
    } else if (menu->actions.back) {
        menu->next_mode = MENU_MODE_BROWSER;
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.options) {
        show_message_reset_settings = true;
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.go_up || menu->actions.go_down) {
        int step = menu->actions.go_fast ? 5 : 1;
        int next = selected + (menu->actions.go_down ? step : -step);
        next = next < 0 ? 0 : (next >= shown_count ? shown_count - 1 : next);
        if (next != selected) {
            selected = next;
            sound_play_effect(SFX_CURSOR);
        }
    }
}

static void draw_column (menu_font_style_t style, int x, int width, const char *text) {
    char *escaped = ui_components_text_escape(text);    // NULL if nothing has to be escaped
    if (escaped) {
        text = escaped;
    }
    canvas_text(
        &(rdpq_textparms_t) {
            .style_id = style,
            .width = width,
            .height = (ROWS + 1) * ROW_HEIGHT,
            .wrap = WRAP_ELLIPSES,
            .line_spacing = TEXT_OFFSET_VERTICAL,
        },
        x, LIST_Y, text, strlen(text)
    );
    free(escaped);
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();
    ui_components_layout_draw();

    ui_components_title_draw("Settings");

    int first = selected - (ROWS / 2);
    first = first > shown_count - ROWS ? shown_count - ROWS : first;
    first = first < 0 ? 0 : first;
    int rows = shown_count - first < ROWS ? shown_count - first : ROWS;

    int highlight_y = LIST_Y + ((selected - first) * ROW_HEIGHT);
    ui_components_box_draw(
        VISIBLE_AREA_X0 + BORDER_THICKNESS, highlight_y,
        SCROLLBAR_X - 4, highlight_y + ROW_HEIGHT,
        ui_components_file_list_highlight_color()
    );

    char names[ROWS * 32] = "";
    char values[ROWS * 40] = "";
    size_t names_length = 0, values_length = 0;
    for (int i = first; i < first + rows; i++) {
        names_length += snprintf(names + names_length, sizeof(names) - names_length, "%.30s\n", shown[i]->name);
        values_length += snprintf(values + values_length, sizeof(values) - values_length, "%.38s\n", get_value(menu, shown[i]));
    }
    draw_column(STL_DEFAULT, NAME_X, VALUE_X - NAME_X - 10, names);
    draw_column(STL_BLUE, VALUE_X, SCROLLBAR_X - 8 - VALUE_X, values);

    if (shown_count > ROWS) {
        ui_components_scrollbar_draw(SCROLLBAR_X, LIST_Y, 8, ROWS * ROW_HEIGHT, selected, shown_count, ROWS);
    }

    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Change\nB: Back");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "R: Reset settings\n");

    if (shown[selected]->options) {
        ui_components_context_menu_draw(shown[selected]->options);
    }

    if (show_message_reset_settings) {
        ui_components_messagebox_draw("Reset all settings?\n\nA: Reset   B: Cancel");
    }

    canvas_show();
}

void view_settings_init (menu_t *menu) {
    show_message_reset_settings = false;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (settings[i].options) {
            ui_components_context_menu_init(settings[i].options);
        }
    }
}

void view_settings_display (menu_t *menu, surface_t *display) {
    update_shown(menu);
    process(menu);
    update_shown(menu);
    draw(menu, display);
}
