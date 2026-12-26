/**
 * @file panel.c
 * @brief The panel that opens over a running game
 *
 * Runs inside an exception of the game, with interrupts off, in memory borrowed from it.
 * @ingroup suspend
 */

#include "cart.h"
#include "controller.h"
#include "hardware.h"
#include "menu_start.h"
#include "screen.h"

#define POLL_MS                 (16)

typedef enum {
    ROW_CONTINUE,
    ROW_EXIT,
    ROW_MESSAGE_1 = 3,
    ROW_MESSAGE_2,
    ROW_MESSAGE_3,
} row_t;

/** @brief TV type of the console, written by the menu. The game may have been started with another one. */
extern const volatile uint32_t config;


static void draw_message (const char *line_1, const char *line_2, const char *line_3) {
    screen_draw_text(ROW_MESSAGE_1, line_1, false);
    screen_draw_text(ROW_MESSAGE_2, line_2, false);
    screen_draw_text(ROW_MESSAGE_3, line_3, false);
}

static void draw_rows (row_t selected) {
    screen_draw_text(ROW_CONTINUE, "CONTINUE", selected == ROW_CONTINUE);
    screen_draw_text(ROW_EXIT, "EXIT TO MENU", selected == ROW_EXIT);
    if (selected == ROW_EXIT) {
        // Only the save on the cartridge can be asked for, not one on a Controller Pak
        draw_message("UNSAVED PROGRESS IS LOST.", "WAIT WHILE THE GAME SAVES", "TO A CONTROLLER PAK.");
    } else {
        draw_message("", "", "");
    }
}

/** Only returns if the game has to stay. */
static void try_to_exit (void) {
    if (cart_is_saving()) {
        draw_message("THE GAME IS STILL SAVING.", "CONTINUE AND WAIT A BIT.", "");
    } else if (!cart_has_sd_card()) {
        draw_message("THE SD CARD WAS REMOVED.", "NEW SAVES ARE NOT ON IT.", "KEEP POWER ON. SEE GUIDE.");
    } else if (!cart_select_menu()) {
        draw_message("THE FLASHCART DID NOT", "ANSWER. CONTINUE AND TRY", "AGAIN.");
    } else {
        menu_start(config);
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
            selected = (pressed & BUTTON_UP) ? ROW_CONTINUE : ROW_EXIT;
            draw_rows(selected);
        }
        if (pressed & BUTTON_A) {
            if (selected == ROW_CONTINUE) {
                return;
            }
            try_to_exit();
        }
        if (pressed & BUTTON_B) {
            return;
        }
    }
}

/** Called by entry.S. */
void panel_main (void) {
    uint32_t start = ticks();
    bool timer_was_due = READ_C0(C0_CAUSE) & CAUSE_TIMER;

    // It would survive a reset
    uint32_t watch = READ_C0(C0_WATCH_LO);
    WRITE_C0(C0_WATCH_LO, 0);

    // In the middle of a save, leaving would keep half of it. The stub tries again while the buttons are held.
    if (!cart_is_saving() && screen_open()) {
        run();
        screen_close();
        controller_wait_for_release();
    }

    // For the game no time went by. Writing Compare clears a timer interrupt that came up meanwhile.
    WRITE_C0(C0_COUNT, start);
    if (!timer_was_due) {
        WRITE_C0(C0_COMPARE, READ_C0(C0_COMPARE));
    }
    WRITE_C0(C0_WATCH_LO, watch);
}
