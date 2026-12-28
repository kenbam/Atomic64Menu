#include "../sound.h"
#include "../suspended_game.h"
#include "flashcart/cart_memory.h"
#include "flashcart/flashcart.h"
#include "views.h"
#ifdef PANEL_AUTO
#include "suspend/auto/panel_auto.h"
#endif

/* Opens before anything else after a game was suspended. Its state is only in the memory of the cartridge, which nothing else may use until it is on the SD card.
   Also says what the panel could not say in the game. */

static enum { KEEP, KEPT, FAILED, ASK, GAME_WENT_ON, NOT_WENT_ON } step;
static state_file_err_t err;
static bool apart;


static void draw_progress (float progress) {
    static uint32_t last_draw = 0;
    if (progress < 1.0f && (uint32_t) TICKS_SINCE(last_draw) < (uint32_t) TICKS_FROM_MS(50)) {
        return;
    }
    surface_t *d = display_try_get();
    if (d) {
        last_draw = TICKS_READ();
        canvas_begin(d);
        ui_components_background_draw();
        ui_components_loader_draw(progress, "Suspending. Keep the N64 on.");
        canvas_show();
    }
}

static void draw (surface_t *d) {
    canvas_begin(d);
    ui_components_background_draw();
    switch (step) {
        case KEEP:
            ui_components_loader_draw(0.0f, "Suspending. Keep the N64 on.");
            break;
        case KEPT:
            if (apart) {
                ui_components_messagebox_draw("The game is suspended, but the folder of the player is gone.\n\n"
                    "Your place is on the SD card, in\n" SUSPENDED_APART ".\n\n"
                    "You can switch the N64 off.\n\nA: Go to the menu");
                break;
            }
            ui_components_messagebox_draw("The game is suspended.\n\nYou can switch the N64 off.\n\nTo go on, open the game and choose Continue. Do that before you update the menu.\n\nA: Go to the menu");
            break;
        case FAILED:
            if (err == STATE_FILE_ERR_DAMAGED) {
                ui_components_messagebox_draw("The game couldn't be suspended.\n\nYour place is lost. What the game had saved is still there.\n\nA: OK");
            } else {
                ui_components_messagebox_draw("Your place in the game can't be saved.\n\n"
                    "The SD card may be full. It needs 9 MB.\n\nLeave the N64 on.\n\nA: Try again\nB: Give up");
            }
            break;
        case GAME_WENT_ON:
            ui_components_messagebox_draw("Suspending didn't work\nin the last game.\n\nThe game went on. What it had saved\nis still there.\n\nA: OK");
            break;
        case NOT_WENT_ON:
            ui_components_messagebox_draw("The last game couldn't go on\nfrom your place.\n\nIt is still in the options of the game.\n\nA: OK");
            break;
        case ASK:
            ui_components_messagebox_draw("Give up your place in the game?\n\nWhat the game had saved is still there.\n\nA: Give up\nB: Back");
            break;
    }
    canvas_show();
}

#ifdef PANEL_AUTO
void view_suspended_get_result (uint32_t *out_step, uint32_t *out_err) {
    *out_step = step;
    *out_err = err;
}
#endif

static void leave (menu_t *menu) {
    state_file_forget_waiting();
    cart_memory_release();
    menu->suspend_failure = SUSPEND_NO_FAILURE;
    menu->next_mode = MENU_MODE_STARTUP;
}

void view_suspended_init (menu_t *menu) {
    apart = false;
    if (cart_memory_is_kept()) {
        step = KEEP;
    } else if (menu->suspend_failure == SUSPEND_FAILED_GOING_ON) {
        step = NOT_WENT_ON;
    } else if (menu->suspend_failure == SUSPEND_FAILED_GAME_WENT_ON) {
        step = GAME_WENT_ON;
    } else {
        step = FAILED;
        err = STATE_FILE_ERR_DAMAGED;
    }
}

void view_suspended_display (menu_t *menu, surface_t *display) {
    if (step == KEEP) {
        draw(display);
        err = suspended_game_keep(menu->current_time, draw_progress, &apart);
        step = (err == STATE_FILE_OK) ? KEPT : FAILED;
        if (err == STATE_FILE_OK) {
            cart_memory_release();
        }
        sound_play_effect(err == STATE_FILE_OK ? SFX_ENTER : SFX_ERROR);
        return;
    }
    if (menu->actions.enter) {
        if (step == FAILED && err != STATE_FILE_ERR_DAMAGED) {
            step = KEEP;
        } else {
            leave(menu);
        }
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.back && (step == ASK || (step == FAILED && err != STATE_FILE_ERR_DAMAGED))) {
        step = (step == ASK) ? FAILED : ASK;
        sound_play_effect(SFX_EXIT);
    }
    draw(display);
}
