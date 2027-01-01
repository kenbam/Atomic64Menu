#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../cart_load.h"
#include "../menu_paths.h"
#include "../library_index.h"
#include "../menu.h"
#include "../menu_bgm.h"
#include "../players.h"
#include "../screensaver.h"
#include "../sound.h"
#include "../look.h"
#include "../menu_files.h"
#include "../settings.h"
#include "../path.h"
#include "../time_text.h"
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
    settings_save_soon();
}

static void set_soundfx_enabled_type (menu_t *menu, void *arg) {
    menu->settings.soundfx_enabled = (bool)(uintptr_t)(arg);
    sound_use_sfx(menu->settings.soundfx_enabled);
    settings_save_soon();
}

void view_settings_tell_music_waits (menu_t *menu) {
    if (menu->safe_start && menu->settings.bgm_enabled) {
        menu_show_message(menu, "Turn the N64 off and on to hear the music.");
    }
}

static void set_bgm_enabled_type (menu_t *menu, void *arg) {
    menu->settings.bgm_enabled = (bool)(uintptr_t)(arg);
    menu->bgm_reload_requested = true;
    settings_save_soon();
    view_settings_tell_music_waits(menu);
}

static void set_menu_music_file_auto (menu_t *menu, void *arg) {
    (void)arg;

    settings_set_string(&menu->settings.bgm_file, "");
    menu->bgm_reload_requested = true;
    settings_save_soon();
    view_settings_tell_music_waits(menu);
}

static void open_menu_music_picker (menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_MENU_BGM, "/" MENU_DIR "/music", menu->settings.bgm_file, MENU_MODE_SETTINGS_EDITOR);
}

static void set_screensaver_logo_file_auto (menu_t *menu, void *arg) {
    (void)arg;

    settings_set_string(&menu->settings.screensaver_logo_file, "");
    menu->screensaver_logo_reload_requested = true;
    settings_save_soon();
}

static void set_screensaver_style_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_style = (int)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_wait_seconds_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_wait_seconds = (uint16_t)(uintptr_t)(arg);
    settings_save_soon();
}

static void set_screensaver_crt_border_type (menu_t *menu, void *arg) {
    menu->settings.screensaver_crt_border = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

static void open_screensaver_logo_picker (menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_SCREENSAVER_LOGO, "/" MENU_DIR "/screensavers", menu->settings.screensaver_logo_file, MENU_MODE_SETTINGS_EDITOR);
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

static void use_look (menu_t *menu, int look) {
    if (menu->safe_start) {
        if (look != 0) {
            menu_show_message(menu, "Turn the N64 off and on to use this look.");
        }
    } else if (!look_use(look, menu->settings.ui_theme)) {
        if (menu_files_are_there()) {
            menu_show_error(menu, "There is not enough memory for this look.\n\nThe menu uses Classic.");
            look = 0;
        } else {
            menu_show_error(menu, "Turn the N64 off and on to use this look.\n\nA game that didn't start has replaced its files.");
        }
    }
    menu->settings.look = look;
}

static void set_look (menu_t *menu, void *arg) {
    use_look(menu, (int)(uintptr_t)arg);
    settings_save_soon();
}

static void preview_look (menu_t *menu, void *arg) {
    if (!menu->safe_start) {     // It could be what stops the menu
        look_use((int)(uintptr_t)arg, menu->settings.ui_theme);
    }
}

static void preview_theme (menu_t *menu, void *arg) {
    ui_components_set_theme((int)(uintptr_t)arg);
}

static void preview_text_panel_alpha (menu_t *menu, void *arg) {
    ui_components_set_text_panel(true, (uint8_t)(uintptr_t)arg);
}

static void open_background_picker (menu_t *menu, void *arg) {
    menu->next_mode = MENU_MODE_BACKGROUND_PICKER;
}

#ifndef FEATURE_AUTOLOAD_ROM_ENABLED
static void set_use_rom_fast_reboot_enabled_type (menu_t *menu, void *arg) {
    menu->settings.rom_fast_reboot_enabled = (bool)(uintptr_t)(arg);
    settings_save_soon();
}
#endif

static void set_in_game_panel (menu_t *menu, void *arg) {
    menu->settings.in_game_panel = (bool)(uintptr_t)(arg);
    settings_save_soon();
}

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

static void preview_visualizer_style (menu_t *menu, void *arg) {
    ui_components_background_set_visualizer_style((int)(uintptr_t)arg);
}

static void preview_visualizer_intensity (menu_t *menu, void *arg) {
    ui_components_background_set_visualizer_intensity((int)(uintptr_t)arg);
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

static int get_music_file_selection (menu_t *menu) {
    return menu->settings.bgm_file && menu->settings.bgm_file[0] ? 1 : 0;
}

static component_context_menu_t set_menu_music_file_context_menu = {
    .get_default_selection = get_music_file_selection,
    .list = {
        {.text = "Automatic", .action = set_menu_music_file_auto },
        {.text = "Choose a file...", .action = open_menu_music_picker },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_logo_file_selection (menu_t *menu) {
    return menu->settings.screensaver_logo_file && menu->settings.screensaver_logo_file[0] ? 1 : 0;
}

static component_context_menu_t set_screensaver_logo_file_context_menu = {
    .get_default_selection = get_logo_file_selection,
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
        case SCREENSAVER_STYLE_MYSTIFY:
            return 4;
        case SCREENSAVER_STYLE_RANDOM:
            return 5;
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
        {.text = "Mystify", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_MYSTIFY) },
        {.text = "Random", .action = set_screensaver_style_type, .arg = (void *)(uintptr_t)(SCREENSAVER_STYLE_RANDOM) },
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

static int get_screensaver_crt_border_current_selection (menu_t *menu) {
    return menu->settings.screensaver_crt_border ? 1 : 0;
}

static component_context_menu_t set_screensaver_crt_border_context_menu = {
    .get_default_selection = get_screensaver_crt_border_current_selection,
    .list = {
        {.text = "Edge of the picture", .action = set_screensaver_crt_border_type, .arg = (void *)(uintptr_t)(false) },
        {.text = "Edge of a tube TV", .action = set_screensaver_crt_border_type, .arg = (void *)(uintptr_t)(true) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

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
    .preview = preview_text_panel_alpha,
    .list = {
        {.text = "Very low", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(48) },
        {.text = "Low", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(80) },
        {.text = "Medium", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(112) },
        {.text = "High", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(144) },
        {.text = "Very high", .action = set_text_panel_alpha_type, .arg = (void *)(uintptr_t)(176) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_ui_theme_current_selection(menu_t *menu) {
    int max_theme = ui_components_theme_count() - 1;
    if (menu->settings.ui_theme < 0 || menu->settings.ui_theme > max_theme) {
        return 0;
    }
    return menu->settings.ui_theme;
}

static int get_look_current_selection (menu_t *menu) {
    int look = menu->settings.look;
    return look >= 0 && look < look_count() ? look : 0;
}

#define LOOKS_MAX   (8)
static component_context_menu_t set_look_context_menu = {
    .get_default_selection = get_look_current_selection,
    .preview = preview_look,
    .list = { [LOOKS_MAX] = COMPONENT_CONTEXT_MENU_LIST_END },
};

static component_context_menu_t set_ui_theme_context_menu = {
    .get_default_selection = get_ui_theme_current_selection,
    .preview = preview_theme,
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

static bool can_choose_game_boy;        // Known when the page opens, since it reads the card

static bool needs_game_boy (menu_t *menu) {
    return can_choose_game_boy;
}

static void set_game_boy_emulator (menu_t *menu, void *arg) {
    menu->settings.game_boy_emulator = (int)(uintptr_t)(arg);
    settings_save_soon();
}

static int get_game_boy_emulator (menu_t *menu) {
    return menu->settings.game_boy_emulator;
}

static component_context_menu_t set_game_boy_emulator_context_menu = {
    .get_default_selection = get_game_boy_emulator,
    .list = {
        {.text = "gb64", .action = set_game_boy_emulator, .arg = (void *)(uintptr_t)(GAME_BOY_GB64) },
        {.text = "Atomic64 Game Boy", .action = set_game_boy_emulator, .arg = (void *)(uintptr_t)(GAME_BOY_ATOMIC) },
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

static int get_in_game_panel_choice (menu_t *menu) {
    return menu->settings.in_game_panel ? 0 : 1;
}

static component_context_menu_t set_in_game_panel_menu = {
    .get_default_selection = get_in_game_panel_choice,
    .list = {
        {.text = "On: hold R + Z + Start", .action = set_in_game_panel, .arg = (void *)(uintptr_t)(true) },
        {.text = "Off", .action = set_in_game_panel, .arg = (void *)(uintptr_t)(false) },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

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
    .preview = preview_visualizer_style,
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
    .preview = preview_visualizer_intensity,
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

static void set_start_on (menu_t *menu, void *arg) {
    menu->settings.start_on = (int)(uintptr_t)arg;
    settings_save_soon();
}

static int get_start_on_selection (menu_t *menu) {
    int start_on = menu->settings.start_on;
    return start_on == START_ON_LAST_TAB ? 0 : start_on == START_ON_DISCOVER && library_index_count() > 0 ? 2 : 1;
}

static component_context_menu_t set_start_on_context_menu = {
    .get_default_selection = get_start_on_selection,
    .list = {
        {.text = "Last tab", .action = set_start_on, .arg = (void *)START_ON_LAST_TAB },
        {.text = "Files", .action = set_start_on, .arg = (void *)START_ON_FILES },
        {.text = "Discover", .action = set_start_on, .arg = (void *)START_ON_DISCOVER },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void set_default_directory_top (menu_t *menu, void *arg) {
    settings_set_string(&menu->settings.default_directory, "/");
    settings_save_soon();
}

static void open_start_folder_picker (menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_START_FOLDER, "/", menu->settings.default_directory, MENU_MODE_SETTINGS_EDITOR);
}

static int get_default_directory_selection (menu_t *menu) {
    const char *path = menu->settings.default_directory;
    return path && strcmp(path, "/") != 0 ? 1 : 0;
}

static component_context_menu_t set_default_directory_context_menu = { .get_default_selection = get_default_directory_selection, .list = {
    {.text = "Top folder", .action = set_default_directory_top },
    {.text = "Choose a folder...", .action = open_start_folder_picker },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static const char *get_default_directory (menu_t *menu) {
    const char *path = menu->settings.default_directory;
    return path && strcmp(path, "/") != 0 ? path : "Top folder";
}

static const char *get_players (menu_t *menu) {
    static char text[16];
    snprintf(text, sizeof(text), "%d players", players_count());
    return players_get_state() == PLAYERS_UNREADABLE ? "Can't be read" : players_count() > 1 ? text : "Only you";
}

static void set_asks_player (menu_t *menu, void *arg) {
    if (!players_set_asks((bool)(uintptr_t)arg)) {
        menu_show_error(menu, "Nothing was changed.\n\nThe SD card may be full or write-protected.");
    }
}

static int get_asks_player (menu_t *menu) {
    return players_asks() ? 0 : 1;
}

static component_context_menu_t set_asks_player_context_menu = { .get_default_selection = get_asks_player, .list = {
    {.text = "On", .action = set_asks_player, .arg = (void *)(uintptr_t)(true) },
    {.text = "Off", .action = set_asks_player, .arg = (void *)(uintptr_t)(false) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void open_clock (menu_t *menu, void *arg) {
    menu->next_mode = MENU_MODE_RTC;
}

static const char *get_clock (menu_t *menu) {
    static char text[32];
    struct tm *now = menu->current_time >= 0 ? localtime(&menu->current_time) : NULL;
    if (!now) {
        return "No clock";
    }
    time_text_date(now, false, text, sizeof(text));
    return text;
}

static const char *get_background (menu_t *menu) {
    static char name[40];
    const char *file = view_background_picker_get_file(menu);
    if (!ui_components_background_exists()) {
        return "None";
    }
    if (!file || !file[0]) {
        return "Your own";
    }
    file = file_basename((char *)file);
    const char *extension = strrchr(file, '.');
    snprintf(name, sizeof(name), "%.*s", extension ? (int)(extension - file) : (int)strlen(file), file);
    return name;
}

static const char *get_music_file (menu_t *menu) {
    const char *old_song = menu_bgm_get_old_song();
    if (old_song) {
        return old_song;
    }
    const char *file = menu->settings.bgm_file;
    return file && file[0] ? file_basename((char *)file) : "Automatic";
}

static const char *get_screensaver_logo (menu_t *menu) {
    const char *file = menu->settings.screensaver_logo_file;
    return file && file[0] ? file_basename((char *)file) : "DVD logo";
}

static bool needs_classic (menu_t *menu) {
    return !look_is_active();
}

static bool needs_look (menu_t *menu) {
    return look_can_change();
}

static bool needs_objects_3d (menu_t *menu) {
    return is_memory_expanded();
}

static bool needs_text_panel (menu_t *menu) {
    return needs_classic(menu) && menu->settings.text_panel_enabled;
}

static bool needs_visualizer (menu_t *menu) {
    return needs_classic(menu) && menu->settings.background_visualizer_enabled;
}

static bool needs_music (menu_t *menu) {
    return menu->settings.bgm_enabled;
}

static bool needs_players (menu_t *menu) {
    return players_count() > 1;
}

/** The logo also moves in place of a screensaver that can't start. */
static bool needs_logo (menu_t *menu) {
    int style = menu->settings.screensaver_style;
    return style == SCREENSAVER_STYLE_DVD || style == SCREENSAVER_STYLE_RANDOM || !screensaver_is_available(style);
}

static void mark_unavailable_screensavers (void) {
    static const struct { screensaver_style_t style; const char *text; } marks[] = {
        { SCREENSAVER_STYLE_PIPES, "3D Pipes (needs an Expansion Pak)" },
        { SCREENSAVER_STYLE_ATTRACT, "Attract Mode (needs an Expansion Pak)" },
    };
    for (int i = 0; set_screensaver_style_context_menu.list[i].text; i++) {
        for (size_t j = 0; j < sizeof(marks) / sizeof(marks[0]); j++) {
            if (set_screensaver_style_context_menu.list[i].arg == (void *)(uintptr_t)marks[j].style && !screensaver_is_available(marks[j].style)) {
                set_screensaver_style_context_menu.list[i].text = marks[j].text;
                set_screensaver_style_context_menu.list[i].action = NULL;
            }
        }
    }
}

/** A setting, or the heading of a group if it has only a name. */
typedef struct {
    const char *name;
    component_context_menu_t *options;              // Choices. Their default selection is the current value.
    const char *(*get_value) (menu_t *menu);        // If the value is not one of the choices
    void (*action) (menu_t *menu, void *arg);       // Instead of choices
    bool (*is_needed) (menu_t *menu);               // Left out while another setting makes it useless
} setting_t;

static const setting_t settings[] = {
    { .name = "Appearance" },
    { "Look", .options = &set_look_context_menu, .is_needed = needs_look },
    { "Theme", .options = &set_ui_theme_context_menu, .is_needed = needs_classic },
    { "Background picture", .action = open_background_picker, .get_value = get_background, .is_needed = needs_classic },
    { "Darken behind text", .options = &set_text_panel_enabled_type_context_menu, .is_needed = needs_classic },
    { "Darken strength", .options = &set_text_panel_alpha_context_menu, .is_needed = needs_text_panel },
    { "Shimmer on selected row", .options = &set_selected_row_shimmer_enabled_context_menu, .is_needed = needs_classic },
    { "Visualizer", .options = &set_background_visualizer_enabled_type_context_menu, .is_needed = needs_classic },
    { "Visualizer style", .options = &set_background_visualizer_style_context_menu, .is_needed = needs_visualizer },
    { "Visualizer strength", .options = &set_background_visualizer_intensity_context_menu, .is_needed = needs_visualizer },
    { "3D boxes and cartridges", .options = &set_objects_3d_context_menu, .is_needed = needs_objects_3d },
    { .name = "Sound" },
    { "Sound effects", .options = &set_soundfx_enabled_type_context_menu },
    { "Music", .options = &set_bgm_enabled_type_context_menu },
    { "Music file", .options = &set_menu_music_file_context_menu, .get_value = get_music_file, .is_needed = needs_music },
    { .name = "Screensaver" },
    { "Style", .options = &set_screensaver_style_context_menu },
    { "Starts after", .options = &set_screensaver_wait_context_menu },
    { "Logo", .options = &set_screensaver_logo_file_context_menu, .get_value = get_screensaver_logo, .is_needed = needs_logo },
    { "Logo turns around at", .options = &set_screensaver_crt_border_context_menu, .is_needed = needs_logo },
    { .name = "Games and files" },
    { "Players", .action = players_open_list, .get_value = get_players },
    { "Ask who's playing", .options = &set_asks_player_context_menu, .is_needed = needs_players },
    { "Start on", .options = &set_start_on_context_menu },
    { "Start in folder", .options = &set_default_directory_context_menu, .get_value = get_default_directory },
    { "Show hidden files", .options = &set_protected_entries_type_context_menu },
    { "Game Boy emulator", .options = &set_game_boy_emulator_context_menu, .is_needed = needs_game_boy },
    { "Menu in the game", .options = &set_in_game_panel_menu },
    { "Separate saves folder", .options = &set_use_saves_folder_type_context_menu },
    { "Show saves folder", .options = &set_show_saves_folder_type_context_menu },
#ifdef BETA_SETTINGS
    { "Hide file extensions", .options = &set_show_browser_file_extensions_context_menu },
    { "Hide tags in names", .options = &set_show_browser_rom_tags_context_menu },
#endif
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    { "Loading bar", .options = &set_loading_progress_bar_enabled_context_menu },
#else
    { "Reset restarts the game", .options = &set_use_rom_fast_reboot_context_menu },
#endif
    { .name = "Console" },
    { "Date and time", .action = open_clock, .get_value = get_clock },
#ifdef BETA_SETTINGS
    { "PAL60 (after a restart)", .options = &set_pal60_type_context_menu },
    { "PAL60 mod compatibility", .options = &set_pal60_mod_compatibility_type_context_menu },
    { "Rumble", .options = &set_rumble_enabled_type_context_menu },
#endif
};

#define SETTING_COUNT   ((int)(sizeof(settings) / sizeof(settings[0])))
#define ROW_HEIGHT      (19)
#define ROWS            (17)
#define LIST_Y          (VISIBLE_AREA_Y0 + 40)
#define HEADING_X       (VISIBLE_AREA_X0 + 16)
#define NAME_X          (HEADING_X + 14)
#define VALUE_X         (VISIBLE_AREA_X0 + 270)
#define SCROLLBAR_X     (VISIBLE_AREA_X1 - 18)

static int selected = 1;                    // In the rows that are shown, never a heading
static const setting_t *shown[SETTING_COUNT];
static int shown_count;

static bool is_heading (const setting_t *row) {
    return !row->options && !row->action;
}

static void update_shown (menu_t *menu) {
    shown_count = 0;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (settings[i].is_needed && !settings[i].is_needed(menu)) {
            continue;
        }
        if (is_heading(&settings[i]) && shown_count > 0 && is_heading(shown[shown_count - 1])) {
            shown_count--;      // A group without settings
        }
        shown[shown_count++] = &settings[i];
    }
    if (selected >= shown_count) {
        selected = shown_count - 1;
    }
}

/** From the top to the bottom only with a new press, so that holding the button stops at the end. */
static int find_next (int step, bool can_wrap) {
    int row = selected;
    do {
        row += step;
        if (row < 0 || row >= shown_count) {
            if (!can_wrap) {
                return selected;
            }
            row = row < 0 ? shown_count - 1 : 0;
        }
    } while (is_heading(shown[row]));
    return row;
}

/** The first setting of the next group. Up goes to the first one of this group before that. */
static int find_group (int step) {
    int row = step > 0 ? selected : selected - 2;
    while (row >= 0 && row < shown_count && !is_heading(shown[row])) {
        row += step;
    }
    return row < 0 ? 1 : row >= shown_count ? shown_count - 1 : row + 1;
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
    return setting->options->list[setting->options->get_default_selection(menu)].text;
}

static void reset_settings (menu_t *menu) {
    if (!view_background_picker_keep_own(menu)) {
        return;
    }
    settings_reset(&menu->settings);
    ui_components_background_remove();
    menu_apply_settings(menu);
    if (!menu->browser.playlist) {
        menu->browser.sort_mode = (browser_sort_t)menu->settings.browser_sort_mode;
    }
    menu->browser.reload = true;
    menu->bgm_reload_requested = true;
    menu->screensaver_logo_reload_requested = true;
    selected = 1;
}

static void process (menu_t *menu) {
    const setting_t *setting = shown[selected];
    if (setting->options && ui_components_context_menu_process(menu, setting->options)) {
        return;
    }

    if (show_message_reset_settings) {
        if (menu->actions.enter) {
            show_message_reset_settings = false;
            reset_settings(menu);
            sound_play_effect(SFX_ENTER);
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
        menu->next_mode = menu->tab;
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.options) {
        show_message_reset_settings = true;
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.go_up || menu->actions.go_down) {
        int step = menu->actions.go_down ? 1 : -1;
        int next = menu->actions.go_fast ? find_group(step) : find_next(step, !menu->actions.repeated);
        if (next != selected) {
            selected = next;
            sound_play_effect(SFX_CURSOR);
        }
    }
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
    ui_components_selected_row_draw(VISIBLE_AREA_X0 + BORDER_THICKNESS, highlight_y, SCROLLBAR_X - 4, highlight_y + ROW_HEIGHT);

    for (int i = first; i < first + rows; i++) {
        int y = LIST_Y + ((i - first) * ROW_HEIGHT);
        if (is_heading(shown[i])) {
            canvas_line(STL_YELLOW, ALIGN_LEFT, HEADING_X, y, VALUE_X - HEADING_X, shown[i]->name, NULL);
        } else {
            bool on = i == selected;
            canvas_line(on ? ui_components_selected_row_style(STL_DEFAULT) : STL_DEFAULT, ALIGN_LEFT, NAME_X, y, VALUE_X - NAME_X - 10, shown[i]->name, NULL);
            canvas_line(on ? ui_components_selected_row_style(STL_BLUE) : STL_BLUE, ALIGN_LEFT, VALUE_X, y, SCROLLBAR_X - 8 - VALUE_X, get_value(menu, shown[i]), NULL);
        }
    }

    if (shown_count > ROWS) {
        ui_components_scrollbar_draw(SCROLLBAR_X, LIST_Y, 8, ROWS * ROW_HEIGHT, selected, shown_count, ROWS);
    }

    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Change\nB: Back");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "R: Reset settings");

    if (shown[selected]->options) {
        ui_components_context_menu_draw(shown[selected]->options);
    }

    if (show_message_reset_settings) {
        ui_components_messagebox_draw(
            "Put all settings back to how they were at first?\n\n"
            "Games, saves and favorites stay.\n\n"
            "A: Reset        B: Cancel"
        );
    }

    canvas_show();
}

void view_settings_init (menu_t *menu) {
    show_message_reset_settings = false;
    for (int i = 0; i < look_count() && i < LOOKS_MAX; i++) {
        set_look_context_menu.list[i].text = look_name(i);
        set_look_context_menu.list[i].action = set_look;
        set_look_context_menu.list[i].arg = (void *)(uintptr_t)i;
    }
    mark_unavailable_screensavers();
    can_choose_game_boy = cart_load_can_choose_game_boy(menu);
    static const char *discover = NULL;
    discover = discover ? discover : set_start_on_context_menu.list[2].text;
    set_start_on_context_menu.list[2].text = library_index_count() > 0 ? discover : NULL;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (settings[i].options) {
            ui_components_context_menu_init(settings[i].options);
        }
    }
}

void view_settings_display (menu_t *menu, surface_t *display) {
    if (ui_components_background_save_failed()) {
        menu_show_error(menu, "The change of the background couldn't be saved.\n\nThe SD card may be full. If it is not, let a PC check it for errors.");
    }
    update_shown(menu);
    process(menu);
    update_shown(menu);
    draw(menu, display);
}
