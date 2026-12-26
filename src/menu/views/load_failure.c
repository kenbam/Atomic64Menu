/**
 * @file load_failure.c
 * @brief What to do when a game or disk could not be loaded: try again or go back
 * @ingroup views
 */

#include <stdio.h>
#include <string.h>

#include "flashcart/flashcart.h"
#include "../look.h"
#include "../pad.h"
#include "../sound.h"
#include "load_failure.h"
#include "views.h"

static char text[256];
static bool shown = false;
static bool retry = false;
static int tries = 0;

void load_failure_show (const char *message, bool can_retry) {
    snprintf(text, sizeof(text), "%s", message);
    char *advice = strstr(text, "\n\nCopy it");
    if (advice && can_retry && tries == 0) {
        *advice = '\0';
    }
    shown = true;
    retry = can_retry;
    tries++;
    pad_forget();
    flashcart_launch_failed();
    sound_play_effect(SFX_ERROR);
}

void load_failure_show_cart_error (cart_load_err_t err) {
    bool can_retry = true;
    switch (err) {
        case CART_LOAD_ERR_64DD_PRESENT:
        case CART_LOAD_ERR_64DD_IPL_NOT_FOUND:
        case CART_LOAD_ERR_EMU_NOT_FOUND:
        case CART_LOAD_ERR_EXP_PAK_NOT_FOUND:
        case CART_LOAD_ERR_FUNCTION_NOT_SUPPORTED:
        case CART_LOAD_ERR_MOD_MISSING:
            can_retry = false;
            break;
        default:
            break;
    }
    load_failure_show(cart_load_convert_error_message(err), can_retry);
}

bool load_failure_is_shown (void) {
    return shown;
}

load_failure_answer_t load_failure_process (menu_t *menu) {
    if (menu->actions.enter && retry) {
        shown = false;
        sound_play_effect(SFX_ENTER);
        return LOAD_FAILURE_RETRY;
    }
    if (menu->actions.enter || menu->actions.back) {
        shown = false;
        sound_play_effect(SFX_EXIT);
        return LOAD_FAILURE_BACK;
    }
    return LOAD_FAILURE_WAITING;
}

void load_failure_draw (void) {
    look_begin_error();
    ui_components_messagebox_draw("%s\n\n%s", text, retry ? "A: Try again\nB: Back" : "B: Back");
}

void load_failure_reset (void) {
    shown = false;
    tries = 0;
}
