/**
 * @file panel.c
 * @brief The panel that opens over a running game
 *
 * Runs inside an exception of the game, with interrupts off, in memory borrowed from it.
 * @ingroup suspend
 */

#include "arm.h"
#include "cart.h"
#include "config.h"
#include "controller.h"
#include "hardware.h"
#include "menu_start.h"
#include "screen.h"
#include "sound_queue.h"
#include "suspend/auto/auto_game.h"

#define POLL_MS                 (16)
#define SUSPEND_TRIES           (180)       // Frames, 3 seconds, with PAK_QUIET_FRAMES

typedef enum {
    ROW_CONTINUE,
    ROW_SUSPEND,
    ROW_EXIT,
    ROW_MESSAGE_1 = 4,
    ROW_MESSAGE_2,
    ROW_MESSAGE_3,
} row_t;


static void draw_message (const char *line_1, const char *line_2, const char *line_3) {
    screen_draw_text(ROW_MESSAGE_1, line_1, false);
    screen_draw_text(ROW_MESSAGE_2, line_2, false);
    screen_draw_text(ROW_MESSAGE_3, line_3, false);
}

/** Without Suspend, there is no gap in its place. */
static row_t get_exit_row (void) {
    return config.can_suspend ? ROW_EXIT : ROW_SUSPEND;
}

static void draw_rows (row_t selected) {
    screen_draw_text(ROW_CONTINUE, "CONTINUE", selected == ROW_CONTINUE);
    if (config.can_suspend) {
        screen_draw_text(ROW_SUSPEND, (config.can_suspend == SUSPEND_EXPERIMENTAL) ? "SUSPEND   EXPERIMENTAL" : "SUSPEND", selected == ROW_SUSPEND);
    }
    screen_draw_text(get_exit_row(), "EXIT TO MENU", selected == ROW_EXIT);
    if (selected == ROW_SUSPEND) {
        draw_message(config.has_place ? "REPLACES YOUR OLD PLACE." : "KEEPS YOUR PLACE.", "NOT WHILE THE GAME SAVES", "TO A CONTROLLER PAK.");
    } else if ((selected == ROW_EXIT) && config.is_emulator) {
        draw_message("AFTER A SAVE IN THE GAME", "WAIT TEN SECONDS FIRST.", "");
    } else if (selected == ROW_EXIT) {
        // Only the save on the cartridge can be asked for, not one on a Controller Pak
        draw_message("UNSAVED PROGRESS IS LOST.", "NOT WHILE THE GAME SAVES", "TO A CONTROLLER PAK.");
    } else {
        draw_message("", "", "");
    }
}

/** Says why, if not. */
static bool can_leave (void) {
    if (cart_is_saving()) {
        draw_message("THE GAME IS STILL SAVING.", "CONTINUE AND WAIT A BIT.", "");
        return false;
    }
    if (!cart_has_sd_card()) {
        draw_message("THE SD CARD WAS REMOVED.", "NEW SAVES ARE NOT ON IT.", "KEEP POWER ON. SEE GUIDE.");
        return false;
    }
    return true;
}

/** Only returns if the game has to stay. */
static void try_to_exit (void) {
    if (!can_leave()) {
        AUTO_NOTE(AUTO_CANNOT_LEAVE, ROW_EXIT, 0, false);
        return;
    }
    if (!cart_select_menu()) {
        draw_message("THE FLASHCART DID NOT", "ANSWER. CONTINUE AND TRY", "AGAIN.");
    } else {
        menu_start(config.tv_type);
    }
}

static void run (void) {
    row_t selected = ROW_CONTINUE;
    uint32_t held = BUTTON_ANY;
    draw_rows(selected);

    while (true) {
        wait_ms(POLL_MS);
        uint32_t buttons = controller_read();
        uint32_t pressed = buttons & ~held;
        held = buttons;

        if (pressed & (BUTTON_UP | BUTTON_DOWN)) {
            int step = config.can_suspend ? 1 : (ROW_EXIT - ROW_CONTINUE);
            int next = (int) (selected) + ((pressed & BUTTON_UP) ? -step : step);
            if ((next >= ROW_CONTINUE) && (next <= ROW_EXIT)) {
                selected = next;
                draw_rows(selected);
            }
        }
        if (pressed & BUTTON_A) {
            if (selected == ROW_CONTINUE) {
                return;
            }
            if (selected == ROW_EXIT) {
                try_to_exit();
            } else if (can_leave()) {
                // The game goes on until there is a moment for it. Then state.c takes over.
                arm(MODE_SUSPEND, SUSPEND_TRIES);
                return;
            }
        }
        if (pressed & BUTTON_B) {
            return;
        }
    }
}

/** Called by entry.S. */
void panel_main (void) {
    clock_state_t clock = clock_stop();
    sound_queue_t sound = sound_queue_get();

    // In the middle of a save, leaving would keep half of it. The stub tries again while the buttons are held.
    if (!cart_is_saving()) {
        bool opened = cart_set_writable(true);
#ifdef PANEL_AUTO
        if (opened) {
            AUTO(opened());
        }
#endif
        opened = opened && screen_open(false);
        // Also after a failure, the answer may have come too late
        if (cart_set_writable(false) && opened) {
            run();
        }
        if (opened) {
            screen_close();
            controller_wait_for_release();
        }
        AUTO_NOTE(AUTO_CLOSED, opened, controller_real_buttons, false);
    } else {
        AUTO_NOTE(AUTO_REFUSED, 0, 0, false);
    }

    sound_queue_put_back(&sound, PHYSICAL_ADDRESS(PANEL_ADDRESS));
    clock_go_on(&clock);
}
