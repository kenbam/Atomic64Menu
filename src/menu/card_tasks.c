/**
 * @file card_tasks.c
 * @brief What the main loop does with the SD card beside the open view
 * @ingroup menu
 */

#include <libdragon.h>

#include "actions.h"
#include "browser_search.h"
#include "card_space.h"
#include "card_tasks.h"
#include "flashcart/background_read.h"
#include "flashcart/flashcart.h"
#include "flashcart/sector_cache.h"
#include "library_check.h"
#include "library_index.h"
#include "menu.h"
#include "pack_ahead.h"
#include "screensaver.h"
#include "sound.h"
#include "ui_clock.h"
#include "views/views.h"

#define LIBRARY_STARTS_AFTER    (4 * UI_CLOCK_RATE)     // The first screen, its pictures and the music come first
#define PACKS_WAIT_FOR          (2 * UI_CLOCK_RATE)     // After a button. Nobody misses them before the first box.
#define LIBRARY_WAITS_FOR       (UI_CLOCK_RATE / 2)     // After a button, for the pictures and the page of the selected game

static bool library_is_done = false;

void card_tasks_watch (menu_t *menu) {
    // A game that is loaded still starts.
    if (menu->mode == MENU_MODE_FAULT || menu->mode == MENU_MODE_BOOT || menu->next_mode == MENU_MODE_BOOT) {
        return;
    }
    static bool is_told = true;
    if (menu->fault == FLASHCART_OK && sector_cache_card_is_dead()) {
        menu->fault = FLASHCART_ERR_SD_CARD;
        menu->fault_can_end = !menu_state_is_unreadable();
        library_check_stop();
        is_told = false;
    }
    if (menu->fault == FLASHCART_OK || screensaver_is_active()) {
        return;
    }
    if (!is_told) {
        is_told = true;
        sound_play_effect(SFX_ERROR);
    }
    // Views only know that their own file failed. The open one runs once more and cleans up. It may pick another view, so
    // this is set until the page is shown.
    menu->next_mode = MENU_MODE_FAULT;
}

void card_tasks_tell_about_power_and_space (void) {
    static bool looked_at_power = false;
    char progress[32];
    if (ui_components_actions_bar_has_warning() || (ui_components_actions_bar_has_note() && !library_check_get_progress(progress, sizeof(progress)))) {
        return;
    }
    uint64_t free_size, total_size;
    if (!looked_at_power) {
        looked_at_power = true;
        uint32_t millivolts = flashcart_get_voltage();
        if (millivolts > 0 && millivolts < FLASHCART_LOW_VOLTAGE) {
            ui_components_actions_bar_set_warning("Weak power supply");
        }
    } else if (card_space_take_low() && card_space_get(&free_size, &total_size) == CARD_SPACE_KNOWN) {
        ui_components_actions_bar_set_warning(free_size < CARD_SPACE_FULL ? "SD card full" : "Card nearly full");
    }
}

static void tell_about_games (void) {
    static bool is_told = false;
    char text[32];
    if (ui_components_actions_bar_has_warning()) {
        return;
    }
    if (!is_told && library_check_has_left_out()) {
        is_told = true;
        ui_components_actions_bar_set_warning("Not all games fit");
    } else if ((library_check_get_progress(text, sizeof(text)) && text[0] != '0') || library_check_take_result(text, sizeof(text))) {
        ui_components_actions_bar_set_note(text);
    }
}

void card_tasks_look_for_games (menu_t *menu, bool has_time, bool has_much_time) {
    static uint32_t idle_since = 0;
    static uint32_t started_at = 0;
    uint32_t now = ui_clock_ticks();
    if (menu->fault != FLASHCART_OK) {
        return;
    }
    if (!menu_is_tab(menu->mode)) {
        if (!is_memory_expanded()) {
            library_check_pause();      // The other pages need the memory
        }
        return;
    }
    started_at = started_at ? started_at : now;
    if (actions_any(menu) || menu->next_mode != menu->mode) {
        idle_since = now;
    }
    bool plays_music = mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL);
    if (has_time && !(plays_music && sound_is_low()) && !menu->safe_start && now - started_at >= LIBRARY_STARTS_AFTER && now - idle_since >= LIBRARY_WAITS_FOR
        && !browser_search_is_active() && !background_read_is_busy()) {
        library_is_done = library_check_poll(plays_music && !has_much_time) && !library_index_is_loading();
    }
    tell_about_games();
}

void card_tasks_go_through_packs (menu_t *menu, bool has_time) {
    static uint32_t idle_since = 0;
    uint32_t now = ui_clock_ticks();
    if (idle_since == 0 || actions_any(menu) || menu->next_mode != menu->mode) {
        idle_since = now;
    }
    // There is no 3D box without an Expansion Pak.
    if (has_time && is_memory_expanded() && menu->fault == FLASHCART_OK && !menu->safe_start && now - idle_since >= PACKS_WAIT_FOR && !background_read_is_busy()
        && (library_is_done || !menu_is_tab(menu->mode)) && !(mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL) && sound_is_low())) {
        pack_ahead_poll(menu->storage_prefix);
    }
}
