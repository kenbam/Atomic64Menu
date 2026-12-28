#include <libdragon.h>

#include "flashcart/cart_memory.h"
#include "flashcart/sector_cache.h"
#include "../browser_history.h"
#include "../card_space.h"
#include "../player_start.h"
#include "../virtual_pak.h"
#include "views.h"

#define CHECK_MS (1000)

static uint32_t checked_at;


static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    canvas_fill(0, 0, d->width, d->height, RGBA32(0x7F, 0x00, 0x00, 0xFF));

    const char *advice = "Turn the N64 off and on again.";
    if (menu->fault == FLASHCART_ERR_OUTDATED) {
        advice =
            "Update it to at least:\n"
            "SummerCart64 2.17.0\n"
            "64drive 2.05";
    } else if (menu->fault == FLASHCART_ERR_SD_CARD && cart_memory_is_kept()) {
        advice = "Leave the N64 on, your suspended game isn't on the card yet. Take the SD card out, put it back in, and press Reset.";
    } else if (menu->fault == FLASHCART_ERR_SD_CARD) {
        advice = "Turn the N64 off, take the SD card out, put it back in, and turn the N64 on again.";
    }

    ui_components_messagebox_draw("%s\n\n%s", flashcart_convert_error_message(menu->fault), advice);

    canvas_show();
}


void view_fault_init (menu_t *menu) {
    checked_at = TICKS_READ();
    if (menu->fault_can_end) {
        browser_history_clear();
        ui_components_cover_move_stop();
        flashcart_launch_failed();      // If the card stopped while a game was loaded
    }
}

void view_fault_display (menu_t *menu, surface_t *display) {
    if (menu->fault_can_end && TICKS_SINCE(checked_at) > TICKS_FROM_MS(CHECK_MS)) {
        if (sector_cache_card_answers()) {
            menu->fault = FLASHCART_OK;
            card_space_start_again();
            menu->next_mode = (cart_memory_is_kept() || menu->suspend_failure) ? MENU_MODE_SUSPENDED : !player_is_chosen() ? MENU_MODE_STARTUP : virtual_pak_is_pending(NULL) ? MENU_MODE_VIRTUAL_PAKS
                : menu->browser.picker != BROWSER_PICKER_NONE ? MENU_MODE_BROWSER : menu->tab;
            // A change of the last moments may not have reached the card.
            settings_save_soon();
            bookkeeping_save(&menu->bookkeeping);
            playtime_save_if_dirty(&menu->playtime);
        }
        checked_at = TICKS_READ();
    }
    draw(menu, display);
}
