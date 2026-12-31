/**
 * @file menu.c
 * @brief Menu system implementation
 * @ingroup menu
 */

#include <stdbool.h>
#include <stdlib.h>
#include <time.h>

#include <rdk.h>

#include "actions.h"
#include "canvas.h"
#include "card_space.h"
#include "card_tasks.h"
#include "cover_pack.h"
#include "boot/boot.h"
#include "disk_pairs.h"
#include "flashcart/flashcart.h"
#include "flashcart/rom_preload.h"
#include "flashcart/sector_cache.h"
#include "fonts.h"
#include "game_viewer.h"
#include "hdmi.h"
#include "game_texts.h"
#include "library_check.h"
#include "library_index.h"
#include "list_view.h"
#include "look.h"
#include "menu_files.h"
#include "menu_paths.h"
#include "manual_pages.h"
#include "manuals.h"
#include "menu_bgm.h"
#include "menu_state.h"
#include "menu.h"
#include "crash_dump.h"
#include "heartbeat.h"
#include "pad.h"
#include "perf_trace.h"
#include "remote.h"
#include "player_start.h"
#include "players.h"
#include "playtime.h"
#include "png_decoder.h"
#include "screensaver.h"
#include "settings.h"
#include "sound.h"
#include "start_tab.h"
#include "ui_clock.h"
#include "usb_comm.h"
#include "pak_backup.h"
#include "suspend/suspend.h"
#include "flashcart/cart_memory.h"
#include "suspended_game.h"
#ifdef PANEL_AUTO
#include "suspend/auto/panel_auto.h"
#endif
#include "virtual_pak.h"
#include "utils/fs.h"
#include "views/views.h"

#define MENU_DIRECTORY              "/" MENU_DIR
#define MENU_SETTINGS_FILE          "config.ini"
#define MENU_CUSTOM_FONT_FILE       "custom.font64"
#define MENU_DISK_PAIRS_FILE        "disk_pairs.ini"
#define MENU_MANUAL_PAGES_FILE      "manual_pages.ini"
#define MENU_CACHE_DIRECTORY        "cache"
#define BACKGROUND_CACHE_FILE       "background.data"
#define BACKGROUND_IMAGES_DIRECTORY "backgrounds"

static menu_t *menu;

/** FIXME: These are used for overriding RDK's global variables for TV type to allow PAL60 compatibility
 *  with hardware mods that don't really understand the VI output.
 **/
static tv_type_t tv_type;
extern int __boot_tvtype;
/* -- */

static bool interlaced = true;
static bool look_failed = false;
static const char *font_error = NULL;
static bool told_safe_start = false;
static bool told_unreadable = false;

#ifdef TEST_LOOK_SWITCHES
/** For tests: switch the look every few frames. The page of a game keeps its text, so nothing can switch while it is open or read ahead. */
static void test_look_switches (void) {
    static int frames = 0, switches = 0;
    if (menu->mode != MENU_MODE_LOAD_ROM && switches < TEST_LOOK_SWITCHES && ++frames % 9 == 0) {
        heap_stats_t heap;
        view_load_rom_forget(menu);
        sys_get_heap_stats(&heap);
        bool done = look_use(++switches % look_count(), menu->settings.ui_theme);
        debugf("LOOK switch %d: %s, %d bytes were used\n", switches, done ? "ok" : "failed", heap.used);
    }
}
#endif

#ifdef FEATURE_PERF_TRACE
/** As the song of a playlist, so no setting changes. */
static void play_song_for_test (menu_t *menu) {
    char *song = remote_take_song();
    if (song) {
        free(menu->runtime_bgm_override_file);
        menu->runtime_bgm_override_file = song;
        menu->bgm_reload_requested = true;
    }
}

/** Only from a tab, so that a message on the screen ends the script. */
static void open_page_for_test (menu_t *menu) {
    static const char *n64_rom_extensions[] = { "z64", "n64", "v64", "rom", NULL };
    char *wanted = remote_take_page();
    if (!wanted) {
        return;
    }
    path_t *path = path_init(menu->storage_prefix, wanted);
    free(wanted);
    if (!menu_is_tab(menu->mode) || menu->next_mode != menu->mode) {
        remote_fail("open: a message or a page is open");
    } else if (!file_exists(path_get(path))) {
        remote_fail("open: no such game");
    } else {
        menu->load.back_mode = menu->mode;
        if (file_has_extensions(path_get(path), n64_rom_extensions)) {
            path_free(menu->load.rom_path);
            menu->load.rom_path = path;
            menu->load.load_history_id = -1;
            menu->load.load_favorite_id = -1;
            menu->next_mode = MENU_MODE_LOAD_ROM;
        } else {
            path_free(menu->load.emulated_path);
            menu->load.emulated_path = path;
            menu->next_mode = MENU_MODE_LOAD_EMULATOR;      // It tells about files that no emulator plays
        }
        return;
    }
    path_free(path);
}
#endif

static bool use_look (menu_t *menu) {
    return look_use(menu->safe_start ? 0 : menu->settings.look, menu->safe_start ? 0 : menu->settings.ui_theme);
}

void menu_apply_settings (menu_t *menu) {
    settings_t *settings = &menu->settings;
    if (settings->ui_theme < 0 || settings->ui_theme >= ui_components_theme_count()) {
        settings->ui_theme = 0;
    }
    // Sets the theme too
    if (!use_look(menu)) {
        settings->look = 0;
        look_failed = look_can_change();
    }
    ui_components_set_text_panel(settings->text_panel_enabled, settings->text_panel_alpha);
    bool visualizer = settings->background_visualizer_enabled && !menu->safe_start;
    ui_components_background_set_visualizer(visualizer);
    ui_components_background_set_visualizer_style(settings->background_visualizer_style);
    ui_components_background_set_visualizer_intensity(settings->background_visualizer_intensity);
    sound_bgm_meter_enable(visualizer);
    ui_components_set_selected_row_shimmer(settings->selected_row_shimmer_enabled);
    sound_use_sfx(settings->soundfx_enabled);
    if (settings->browser_sort_mode < BROWSER_SORT_CUSTOM || settings->browser_sort_mode > BROWSER_SORT_ZA) {
        settings->browser_sort_mode = BROWSER_SORT_AZ;
    }
    if (settings->browser_random_mode < 0 || settings->browser_random_mode > 4) {
        settings->browser_random_mode = 0;
    }
}

/**
 * @brief Initialize the menu system.
 * 
 * @param boot_params Pointer to the boot parameters structure.
 */
static void menu_init (boot_params_t *boot_params) {    
    menu = calloc(1, sizeof(menu_t));
    assert(menu != NULL);

    menu->boot_params = boot_params;

    menu->mode = MENU_MODE_NONE;
    menu->next_mode = MENU_MODE_STARTUP;
    menu->tab = MENU_MODE_BROWSER;

    menu->flashcart_err = flashcart_init(&menu->storage_prefix);
    crash_dump_init();
    menu->fault = menu->flashcart_err;
    if (menu->fault != FLASHCART_OK) {
        menu->next_mode = MENU_MODE_FAULT;
    }

    joypad_init();
    // Before anything that the player put on the card is read
    menu->safe_start = pad_get_first_controller().z;
    timer_init();
    rtc_init();
    rspq_init();
    rdpq_init();
#ifdef RDP_CHECK
    rdpq_debug_start();
#endif
    dfs_init(DFS_DEFAULT_LOCATION);
    menu_files_init();

    actions_init();
    sound_init();

    hdmi_clear_game_id();

    path_t *path = path_init(menu->storage_prefix, MENU_DIRECTORY);

    directory_create(path_get(path));

    path_push(path, MENU_SETTINGS_FILE);
    settings_init(path_get(path));
    settings_load(&menu->settings);
#ifdef TEST_DEFAULT_SETTINGS
    settings_set_defaults(&menu->settings);     // For tests: the same start whatever config.ini says
#endif
#if defined(PANEL_AUTO) || defined(TEST_DEFAULT_SETTINGS)
    menu->settings.first_run = false;
#endif
    path_pop(path);

    path_push(path, MENU_DISK_PAIRS_FILE);
    disk_pairs_init(path_get(path));
    path_pop(path);

    path_push(path, MENU_MANUAL_PAGES_FILE);
    manual_pages_init(path_get(path));
    path_pop(path);

    time(&menu->current_time);
    virtual_pak_init(menu->storage_prefix);
    menu->has_left_game = suspend_has_left_game();
    player_start_init(menu);

    if (!menu->safe_start) {
        library_index_load(menu->storage_prefix);
        library_check_init(menu->storage_prefix);
        game_texts_init(menu->storage_prefix);
    }
    manuals_init(menu->storage_prefix);
    pak_backup_init(menu->storage_prefix);
  
    bool pal60 = menu->settings.pal60_enabled && !menu->safe_start;     // Not every TV shows it
    if (menu->settings.pal60_compatibility_mode) { // hardware VI mods that dont really understand the output
        tv_type = get_tv_type();
        if (tv_type == TV_PAL && pal60) {
            // HACK: Set TV type to NTSC, so PAL console would output 60 Hz signal instead.
            __boot_tvtype = (int)TV_NTSC;
        }
    }

    // Force interlacing off in VI settings for TVs and other devices that struggle with interlaced video input.
    interlaced = !menu->settings.force_progressive_scan;

    resolution_t resolution = {
        .width = 640,
        .height = 480,
        .interlaced = interlaced ? INTERLACE_HALF : INTERLACE_OFF,
    };

    // With a third buffer, a late frame does not cost a second one.
    display_init(resolution, DEPTH_16_BPP, is_memory_expanded() ? 3 : 2, GAMMA_NONE, interlaced ? FILTERS_DISABLED : FILTERS_RESAMPLE);
    // The PAL60 compatibility mode above reports NTSC, so this only applies without it.
    if (pal60 && get_tv_type() == TV_PAL) {
        vi_set_timing_preset(&VI_TIMING_PAL60);
    }

    canvas_init();
    path_push(path, MENU_CUSTOM_FONT_FILE);
    font_error = fonts_init(menu->safe_start ? NULL : path_get(path));
    if (directory_has_damaged()) {
        font_error = NULL;      // Nobody knows if there is a font, and the menu tells about the folder
    }
#ifdef TEST_LOOK
    menu->settings.look = TEST_LOOK;    // For tests: start with this look, on the first tab, in the grid
    menu->settings.start_on = START_ON_FILES;
    menu->settings.list_view = LIST_VIEW_GRID;
#endif
    if (!use_look(menu)) {
        menu->settings.look = 0;
        look_failed = look_can_change();
    }
    path_pop(path);

    path_push(path, MENU_CACHE_DIRECTORY);
    directory_create(path_get(path));
    path_push(path, BACKGROUND_CACHE_FILE);
    path_t *pictures = path_init(menu->storage_prefix, MENU_DIR_BACKGROUNDS);
    ui_components_background_init(path_get(path), path_get(pictures), !menu->safe_start);
    path_free(pictures);
    path_pop(path);

    // After fonts_init, which gives the text its first colors.
    menu_apply_settings(menu);

    screensaver_logo_try_load(menu);
    path_pop(path);

    path_push(path, BACKGROUND_IMAGES_DIRECTORY);
    directory_create(path_get(path));

    path_free(path);

    menu->browser.directory = path_init(menu->storage_prefix, menu->safe_start ? "/" : menu->settings.default_directory);
    if (!directory_exists(path_get(menu->browser.directory))) {
        path_free(menu->browser.directory);
        menu->browser.directory = path_init(menu->storage_prefix, "/");
    }
    menu->browser.sort_mode = (browser_sort_t)menu->settings.browser_sort_mode;

    state_header_t state;
    if (!flashcart_has_feature(FLASHCART_FEATURE_IN_GAME_PANEL) || !state_file_is_waiting(&state)) {
        cart_memory_release();
    }
    menu->suspend_failure = suspend_get_failure();
    if ((cart_memory_is_kept() || menu->suspend_failure) && menu->next_mode == MENU_MODE_STARTUP) {
        menu->next_mode = MENU_MODE_SUSPENDED;
    }

#ifdef PANEL_AUTO
    panel_auto_init(menu);
#endif

    debugf("%s starts\n", MENU_NAME);
}

typedef const struct {
    menu_mode_t id;
    const char *name;
    void (*init) (menu_t *menu);
    void (*show) (menu_t *menu, surface_t *display);
    void (*deinit) (menu_t *menu);
} view_t;

static view_t *menu_get_view (menu_mode_t id);

/**
 * @brief Deinitialize the menu system.
 * 
 * @param menu Pointer to the menu structure.
 */
static void menu_deinit (menu_t *menu) {
    hdmi_send_game_id(menu->boot_params);

    library_check_stop();
    ui_components_background_free();

    menu_bgm_deinit();

    // The last tries before the game starts. A card that hangs would hold it up for each of them.
    if (!sector_cache_card_is_dead()) {
        settings_save_again(&menu->settings);
        bookkeeping_save_again(&menu->bookkeeping);
        playtime_save_if_dirty(&menu->playtime);
    }
    playtime_free(&menu->playtime);

    screensaver_deinit();

    path_free(menu->load.disk_path);
    path_free(menu->load.rom_path);
    free(menu->runtime_bgm_override_file);
    free(menu->runtime_screensaver_logo_file);
    view_t *current = menu_get_view(menu->mode);
    if (current && current->deinit) {
        current->deinit(menu);
    }
    view_browser_deinit(menu);
    path_free(menu->browser.picker_root);
    path_free(menu->browser.picker_return_file);
    path_free(menu->browser.directory);
    free(menu);

    // With interrupts on, RDK sometimes sees the vblank before its handler has run, and stops at an assert
    disable_interrupts();
    display_close();
    enable_interrupts();

    sound_deinit();

    rdpq_close();
    rspq_close();
    rtc_close();
    pad_close();
    timer_close();
    joypad_close();

    flashcart_deinit();
}

#define VIEW(mode)      .id = MENU_MODE_##mode, .name = #mode

static view_t menu_views[] = {
    { VIEW(STARTUP), .init = view_startup_init, .show = view_startup_display },
    { VIEW(SUSPENDED), .init = view_suspended_init, .show = view_suspended_display },
    { VIEW(BROWSER), .init = view_browser_init, .show = view_browser_display },
    { VIEW(FILE_INFO), .init = view_file_info_init, .show = view_file_info_display },
    { VIEW(SYSTEM_INFO), .init = view_system_info_init, .show = view_system_info_display },
    { VIEW(IMAGE_VIEWER), .init = view_image_viewer_init, .show = view_image_viewer_display },
    { VIEW(TEXT_VIEWER), .init = view_text_viewer_init, .show = view_text_viewer_display },
    { VIEW(MANUAL_VIEWER), .init = view_manual_viewer_init, .show = view_manual_viewer_display },
    { VIEW(MUSIC_PLAYER), .init = view_music_player_init, .show = view_music_player_display },
    { VIEW(CREDITS), .init = view_credits_init, .show = view_credits_display },
    { VIEW(SETTINGS_EDITOR), .init = view_settings_init, .show = view_settings_display },
    { VIEW(BACKGROUND_PICKER), .init = view_background_picker_init, .show = view_background_picker_display, .deinit = view_background_picker_deinit },
    { VIEW(RTC), .init = view_rtc_init, .show = view_rtc_display },
    { VIEW(CONTROLLER_PAK), .init = view_controller_pak_init, .show = view_controller_pak_display },
    { VIEW(VIRTUAL_PAKS), .init = view_virtual_paks_init, .show = view_virtual_paks_display, .deinit = view_virtual_paks_deinit },
    { VIEW(OLDER_SAVES), .init = view_older_saves_init, .show = view_older_saves_display },
    { VIEW(PLAYERS), .init = view_players_init, .show = view_players_display },
    { VIEW(TAKE_SAVE), .init = view_take_save_init, .show = view_take_save_display },
    { VIEW(PAK_BACKUPS), .init = view_pak_backups_init, .show = view_pak_backups_display, .deinit = view_pak_backups_deinit },
    { VIEW(PAK_FILE), .init = view_pak_file_init, .show = view_pak_file_display, .deinit = view_pak_file_deinit },
    { VIEW(FLASHCART), .init = view_flashcart_info_init, .show = view_flashcart_info_display },
    { VIEW(LOAD_ROM), .init = view_load_rom_init, .show = view_load_rom_display },
    { VIEW(LOAD_DISK), .init = view_load_disk_init, .show = view_load_disk_display },
    { VIEW(LOAD_EMULATOR), .init = view_load_emulator_init, .show = view_load_emulator_display },
    { VIEW(ERROR), .init = view_error_init, .show = view_error_display },
    { VIEW(FAULT), .init = view_fault_init, .show = view_fault_display },
    { VIEW(FAVORITE), .init = view_favorite_init, .show = view_favorite_display },
    { VIEW(HISTORY), .init = view_history_init, .show = view_history_display },
    { VIEW(PLAYTIME), .init = view_playtime_init, .show = view_playtime_display },
    { VIEW(DISCOVER), .init = view_discover_init, .show = view_discover_display, .deinit = view_discover_deinit },
    { VIEW(SIMILAR), .init = view_similar_init, .show = view_discover_display, .deinit = view_discover_deinit },
    { VIEW(CHEATS), .init = view_cheats_init, .show = view_cheats_display },
    { VIEW(EXTRACT_FILE), .init = view_extract_file_init, .show = view_extract_file_display },
};

/**
 * @brief Get the view structure for the specified menu mode.
 * 
 * @param id The menu mode ID.
 * @return view_t* Pointer to the view structure.
 */
static view_t *menu_get_view (menu_mode_t id) {
    for (size_t i = 0; i < sizeof(menu_views) / sizeof(view_t); i++) {
        if (menu_views[i].id == id) {
            return &menu_views[i];
        }
    }
    return NULL;
}

bool menu_state_is_unreadable (void) {
    return settings_is_unreadable() || bookkeeping_is_unreadable() || playtime_is_unreadable();
}

bool menu_is_tab (menu_mode_t mode) {
    return mode == MENU_MODE_BROWSER || mode == MENU_MODE_HISTORY || mode == MENU_MODE_FAVORITE
        || mode == MENU_MODE_PLAYTIME || mode == MENU_MODE_DISCOVER;
}

/**
 * @brief Run the menu system.
 * 
 * @param boot_params Pointer to the boot parameters structure.
 */
static uint32_t frame_start = 0;
static int frames_without_time = 0;

#define PACKS_TIME_MS   (11)    // A step takes 3 ms, and up to 9 in a file in many pieces
#define MUCH_TIME_MS    (6)     // Then the rest of the frame is enough for 3 ms of work and a part of a song

bool menu_frame_has_time (void) {
    return TICKS_SINCE(frame_start) < TICKS_FROM_MS(8) || frames_without_time > 3;
}

void menu_run (boot_params_t *boot_params) {
    menu_init(boot_params);

    static uint32_t menu_frame_counter = 0;
    while (true) {
        menu_frame_counter++;
        card_tasks_watch(menu);
        perf_trace_poll();
        heartbeat_poll(menu->mode);
        surface_t *display = canvas_try_get_display();
        remote_end_step("wait");

        if (display != NULL) {
            frame_start = TICKS_READ();
            frames_without_time++;
            ui_clock_update();
            actions_update(menu);
#ifdef PANEL_AUTO
            panel_auto_poll(menu);
#endif
            bool was_asleep = screensaver_is_active();
            screensaver_update_state(menu);
            if (was_asleep && !screensaver_is_active()) {
                // The press only ends the screensaver.
                actions_ignore_until_released(menu);
            }

            if (screensaver_is_active()) {
                remote_in_view("SCREENSAVER");
                screensaver_draw(menu, display);
                canvas_check_frame(display);
                if ((menu_frame_counter & 31) == 0) time(&menu->current_time);
                if (menu->mode == MENU_MODE_MUSIC_PLAYER) {
                    view_music_player_poll(menu);
                }
                menu_bgm_poll(menu);
                sound_poll();
                png_decoder_poll();
                screensaver_logo_try_load(menu);    // The decoder was busy before
                ui_components_background_poll();
                ui_components_boxart_poll();
                usb_comm_poll(menu);
                bool is_loading = rom_preload_poll() || (!menu->safe_start && cover_pack_poll());
                // Some of them need all the time there is.
                card_tasks_look_for_games(menu, !is_loading && TICKS_SINCE(frame_start) < TICKS_FROM_MS(8), TICKS_SINCE(frame_start) < TICKS_FROM_MS(MUCH_TIME_MS));
                remote_end_frame();
                continue;
            }

            view_t *view = menu_get_view(menu->mode);
            if (view && view->show) {
                remote_in_view(view->name);
                view->show(menu, display);
            } else {
                rdpq_attach_clear(display, NULL);
                rdpq_detach_wait();
                display_show(display);
            }
            canvas_check_frame(display);
            remote_end_step("view");
            look_poll(menu);
            remote_end_step("look");
            start_tab_remember(menu);

#ifdef FEATURE_PERF_TRACE
            play_song_for_test(menu);
            open_page_for_test(menu);
#endif

            if (menu->mode == MENU_MODE_BOOT) {
                remote_stop_before_game();
                break;
            }

#ifdef TEST_NO_START
            // For long tests: a game loads, and then the menu goes on as after a start that failed.
            if (menu->next_mode == MENU_MODE_BOOT) {
                flashcart_launch_failed();
                menu->next_mode = MENU_MODE_BROWSER;
            }
#endif
            bool was_tab = menu_is_tab(menu->mode);
            bool is_new = menu->mode != menu->next_mode;
            while (menu->mode != menu->next_mode) {
                view_t *prev_view = menu_get_view(menu->mode);
                if (prev_view && prev_view->deinit) {
                    prev_view->deinit(menu);
                }
                remote_end_step("deinit");
                menu->mode = menu->next_mode;
                if (menu_is_tab(menu->mode) && menu->browser.picker == BROWSER_PICKER_NONE) {
                    menu->tab = menu->mode;
                }

                view_t *next_view = menu_get_view(menu->next_mode);
                if (next_view && next_view->init) {
                    next_view->init(menu);
                }
                remote_end_step("init");
            }
            if (is_new && !(was_tab && menu_is_tab(menu->mode))) {
                pad_forget();       // A second press must not start the game on a page that nobody has seen
            }

            if ((menu_frame_counter & 31) == 0) time(&menu->current_time);
        }

        if (!told_unreadable && menu_is_tab(menu->mode) && menu->next_mode == menu->mode && players_get_state() == PLAYERS_UNREADABLE) {
            told_unreadable = true;
            menu_show_error(menu, (char *)player_get_problem());
        }
        if (!told_unreadable && menu_is_tab(menu->mode) && menu->next_mode == menu->mode && menu_state_is_unreadable()) {
            told_unreadable = true;
            menu_show_error(menu, "Your settings, history, favorites or playtime can't be read from the SD card.\n\nThe menu leaves these files as they are, so nothing new is saved. Turn the N64 off and on to try again.");
        }
        if (menu_is_tab(menu->mode) && menu->next_mode == menu->mode) {
            bool settings_failed = settings_take_failure();
            if (bookkeeping_take_failure() || settings_failed) {
                menu_show_error(menu, "Your last changes can't be saved.\n\nThe SD card may be full or write-protected.");
            } else {
                const char *problem = playtime_take_problem();
                if (problem) {
                    menu_show_error(menu, problem);
                }
            }
        }
        if (menu_is_tab(menu->mode) && menu->next_mode == menu->mode) {
            menu_show_damaged_folder(menu);
        }
        if (menu->safe_start && !told_safe_start && menu->mode == MENU_MODE_BROWSER && menu->next_mode == menu->mode) {
            told_safe_start = true;
            menu_show_message(menu, "Safe start: without your look, music and pictures.\n\nIf one of them stopped the menu, choose another one in the settings first. Then turn the N64 off and on.");
            ui_components_actions_bar_set_note("Safe start");
        }
        if (menu_is_tab(menu->mode) && menu->next_mode == menu->mode && menu_frame_counter > 60) {
            card_tasks_tell_about_power_and_space();
        }
        if (font_error && menu_is_tab(menu->mode) && menu->next_mode == menu->mode) {
            menu_show_error(menu, font_error);
            font_error = NULL;
        }
        if (look_failed && menu->mode == MENU_MODE_BROWSER) {
            look_failed = false;
            menu_show_error(menu, "There is not enough memory for the look.\n\nThe menu uses Classic.");
        }
#ifdef TEST_LOOK_SWITCHES
        test_look_switches();
#endif

        static bool in_settings = false;
        bool left_settings = in_settings && menu->mode != MENU_MODE_SETTINGS_EDITOR;
        in_settings = menu->mode == MENU_MODE_SETTINGS_EDITOR;
        if (menu->fault == FLASHCART_OK) {
            settings_poll(&menu->settings, actions_any(menu), left_settings || menu->mode == MENU_MODE_BOOT);
            bookkeeping_poll(&menu->bookkeeping);
            playtime_poll(&menu->playtime, actions_any(menu) || menu->mode == MENU_MODE_BOOT || menu->next_mode != menu->mode);
        }

        if (menu->screensaver_logo_reload_requested) {
            screensaver_logo_reload(menu);
            menu->screensaver_logo_reload_requested = false;
        } else {
            screensaver_logo_try_load(menu);
        }
        remote_end_step("settings");

        menu_bgm_poll(menu);
        remote_end_step("music");

        // After a frame with much to do the next one comes first, as long as there is enough music.
        static bool was_busy = false;
        if (display != NULL) {
            was_busy = TICKS_SINCE(frame_start) > TICKS_FROM_MS(8);
        }
        if (!was_busy || sound_is_almost_low()) {
            sound_poll();
        }
        remote_end_step("sound");

        png_decoder_poll();
        remote_end_step("png");
        ui_components_background_poll();
        remote_end_step("background");
        bool has_time = menu_frame_has_time();
        if (has_time) {
            ui_components_boxart_poll();
            frames_without_time = 0;
        }
        remote_end_step("boxart");

        usb_comm_poll(menu);
        remote_end_step("usb");
        if (display != NULL) {
            // Last, while the CPU has nothing to do. The game comes first.
            view_manual_viewer_poll(menu);
            game_viewer_poll();
            bool is_loading = rom_preload_poll() || (!menu->safe_start && cover_pack_poll());
            bool counts_space = false;
            static int space_waited = 0;
            if (!menu_is_tab(menu->mode) && menu->mode != MENU_MODE_FLASHCART) {
                card_space_pause();
            } else if (!is_loading && sound_allows_card_work(&space_waited)) {
                counts_space = card_space_poll();      // Its reads would hold up the others
            }
            card_tasks_look_for_games(menu, has_time && !is_loading && !counts_space, TICKS_SINCE(frame_start) < TICKS_FROM_MS(MUCH_TIME_MS));
            card_tasks_go_through_packs(menu, !is_loading && !counts_space && TICKS_SINCE(frame_start) < TICKS_FROM_MS(PACKS_TIME_MS));
            remote_end_step("library");
            remote_end_frame();
        } else {
            view_manual_viewer_continue(menu);
        }
    }

    menu_deinit(menu);

    while (exception_reset_time() > 0) {
        // Do nothing if reset button was pressed
    }
}
