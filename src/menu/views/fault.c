#include <libdragon.h>

#include "flashcart/sector_cache.h"
#include "../browser_history.h"
#include "../menu.h"
#include "views.h"

#define CHECK_MS (1000)

static uint32_t checked_at;
static bool can_go_on;      // The menu had started, so it can go on if the card works again


static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    canvas_fill(0, 0, d->width, d->height, RGBA32(0x7F, 0x00, 0x00, 0xFF));

    const char *advice = "Turn the N64 off and on again.";
    if (menu->flashcart_err == FLASHCART_ERR_OUTDATED) {
        advice =
            "Update it to at least:\n"
            "SummerCart64 2.17.0\n"
            "64drive 2.05";
    } else if (menu->flashcart_err == FLASHCART_ERR_SD_CARD) {
        advice = "Turn the N64 off, take the SD card out, put it back in, and turn the N64 on again.";
    }

    ui_components_messagebox_draw("%s\n\n%s", flashcart_convert_error_message(menu->flashcart_err), advice);

    canvas_show();
}


void view_fault_init (menu_t *menu) {
    can_go_on = menu->mode != MENU_MODE_NONE && menu->flashcart_err == FLASHCART_ERR_SD_CARD && !menu_state_is_unreadable();
    checked_at = TICKS_READ();
    if (can_go_on) {
        browser_history_clear();
        ui_components_cover_move_stop();
        flashcart_launch_failed();      // If the card stopped while a game was loaded
    }
}

void view_fault_display (menu_t *menu, surface_t *display) {
    if (can_go_on && TICKS_SINCE(checked_at) > TICKS_FROM_MS(CHECK_MS)) {
        if (sector_cache_card_answers()) {
            menu->flashcart_err = FLASHCART_OK;
            menu->next_mode = menu->tab;
            // A change of the last moments may not have reached the card.
            settings_save_soon();
            bookkeeping_save(&menu->bookkeeping);
        }
        checked_at = TICKS_READ();
    }
    draw(menu, display);
}
