/**
 * @file panel.c
 * @brief The panel that opens over a running game
 *
 * Runs inside an exception of the game, with interrupts off, in memory borrowed from it.
 * @ingroup suspend
 */

#include <stddef.h>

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
} row_t;

static row_t selected;
static uint32_t held;
static uint32_t pressed;    // A or B, until run() looks at it


static void set_lines (const char *line_1, const char *line_2, const char *line_3) {
    screen_text[SCREEN_LINE_1] = line_1;
    screen_text[SCREEN_LINE_2] = line_2;
    screen_text[SCREEN_LINE_3] = line_3;
}

static void draw_message (const char *line_1, const char *line_2, const char *line_3) {
    set_lines(line_1, line_2, line_3);
    screen_draw_lines();
}

/** Without Suspend, Continue is in its place. */
static row_t get_first_row (void) {
    return config.can_suspend ? ROW_CONTINUE : ROW_SUSPEND;
}

static void explain (row_t selected) {
    const char *second = "Not while the game saves", *third = "to a Controller Pak.";
    if (selected == get_first_row()) {
        set_lines("Back to the game.", NULL, NULL);
    } else if (selected == ROW_SUSPEND) {
        set_lines(config.has_place ? "Replaces your old place." : "Keeps your place.", second, third);
    } else if (config.is_emulator) {
        set_lines("After a save in the game,", "wait ten seconds first.", NULL);
    } else {
        // Only the save on the cartridge can be asked for, not one on a Controller Pak
        set_lines("Unsaved progress is lost.", second, third);
    }
}

/** Says why, if not. */
static bool can_leave (void) {
    if (cart_is_saving()) {
        draw_message("The game is still saving.", "Continue and wait a bit.", NULL);
        return false;
    }
    if (!cart_has_sd_card()) {
        draw_message("The SD card was removed.", "New saves are not on it.", "Keep power on. See guide.");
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
        draw_message("The flashcart did not", "answer. Continue and try", "again.");
    } else {
        menu_start(config.tv_type);
    }
}

/** Moves to another row at once, but only remembers the other buttons. */
void screen_is_drawing (void) {
    uint32_t buttons = controller_read();
    uint32_t now = buttons & ~held;
    held = buttons;
    if (pressed) {
        return;
    }
    if ((now & BUTTON_UP) && (selected != get_first_row())) {
        selected--;
    } else if ((now & BUTTON_DOWN) && (selected != ROW_EXIT)) {
        selected++;
    }
    pressed = now & (BUTTON_A | BUTTON_B);
}

static void run (void) {
    const row_t first = get_first_row();
    row_t explained = first;
    selected = first;
    held = BUTTON_ANY;
    screen_text[ROW_SUSPEND] = "Suspend";
    if (config.can_suspend == SUSPEND_EXPERIMENTAL) {
        screen_text[SCREEN_NOTE] = "experimental";
    }
    screen_text[first] = "Continue";
    screen_text[ROW_EXIT] = "Exit to menu";
    explain(first);
    screen_draw();

    while (true) {
        wait_ms(POLL_MS);
        screen_is_drawing();
        if (pressed & BUTTON_B) {
            return;
        }
        if (pressed) {
            pressed = 0;
            explained = selected;       // Or it would replace what try_to_exit() says
            if (selected == first) {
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
        if (screen_move_light(selected) && (explained != selected)) {
            explained = selected;
            explain(selected);
            screen_draw_lines();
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
        opened = opened && screen_open(false, get_first_row());
        // Also after a failure, the answer may have come too late
        if (cart_set_writable(false) && opened) {
            run();
        }
        if (opened) {
            screen_close();
            controller_wait_for_release();
        }
        AUTO_NOTE(AUTO_CLOSED, opened, 0, false);
    } else {
        AUTO_NOTE(AUTO_REFUSED, 0, 0, false);
    }

    sound_queue_put_back(&sound, PHYSICAL_ADDRESS(PANEL_ADDRESS));
    clock_go_on(&clock);
}
