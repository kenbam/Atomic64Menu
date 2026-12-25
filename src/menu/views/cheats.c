/**
 * @file cheats.c
 * @brief Choose the cheats of a game and start it
 * @ingroup views
 */

#include "../cheat_list.h"
#include "../sound.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "views.h"

#define ROWS            (15)
#define ROW_HEIGHT      (19)
#define TEXT_HEIGHT     (32)    /**< One line. Text is not drawn if its line is higher than this */
#define PANEL_X0        (VISIBLE_AREA_X0 + 12)
#define PANEL_X1        (VISIBLE_AREA_X1 - 12)
#define TITLE_Y         (VISIBLE_AREA_Y0 + 14)
#define LIST_Y          (VISIBLE_AREA_Y0 + 66)
#define TEXT_X          (PANEL_X0 + 38)

#define PANEL_COLOR     RGBA32(0x08, 0x08, 0x0A, 0xFF)
#define GOLD_COLOR      RGBA32(0xE0, 0xA8, 0x20, 0xFF)
#define DARK_GOLD_COLOR RGBA32(0x5A, 0x40, 0x08, 0xFF)
#define ROW_COLOR       RGBA32(0x38, 0x2A, 0x0A, 0xFF)
#define LAMP_ON_COLOR   RGBA32(0xFF, 0x30, 0x18, 0xFF)
#define LAMP_OFF_COLOR  RGBA32(0x30, 0x0C, 0x08, 0xFF)

static cheat_list_t *cheats = NULL;
static int selected = 0;
static bool changed = false;
static const char *notice = NULL;

static bool save_choice (menu_t *menu) {
    if (!cheats || !changed) {
        return true;
    }
    path_t *path = path_clone(menu->load.rom_path);
    path_ext_replace(path, "ini");
    bool saved = cheat_list_save_choice(cheats, path_get(path));
    path_free(path);
    changed = !saved;
    return saved;
}

static void leave (menu_t *menu, bool play) {
    if (!save_choice(menu)) {
        menu_show_error(menu, "Couldn't save the cheats. Is the SD card full?");
        return;
    }
    sound_play_effect(play ? SFX_ENTER : SFX_EXIT);
    menu->load_pending.rom_file = play;
    menu->next_mode = MENU_MODE_LOAD_ROM;
}

static void toggle (void) {
    cheat_t *cheat = &cheats->cheats[selected];
    if (!cheat->on && cheat_list_codes_on(cheats) + cheat->code_count > CHEAT_LIST_MAX_CODES) {
        notice = "That's all the Genie can hold. Turn something off first.";
        sound_play_effect(SFX_ERROR);
        return;
    }
    cheat->on = !cheat->on;
    changed = true;
    sound_play_effect(SFX_SETTING);
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        leave(menu, false);
        return;
    }
    if (!cheats) {
        return;
    }

    if (menu->actions.settings) {
        leave(menu, true);
        return;
    }

    int step = menu->actions.go_fast ? ROWS - 1 : 1;
    int previous = selected;
    if (menu->actions.go_down) {
        // Stops at the end while jumping, wraps around in single steps.
        selected = (selected + step < cheats->count) ? selected + step : (step == 1 ? 0 : cheats->count - 1);
    } else if (menu->actions.go_up) {
        selected = (selected >= step) ? selected - step : (step == 1 ? cheats->count - 1 : 0);
    }
    if (selected != previous) {
        notice = NULL;
        sound_play_effect(SFX_CURSOR);
    }

    if (menu->actions.enter) {
        notice = NULL;
        toggle();
    } else if (menu->actions.lz_context) {
        notice = NULL;
        for (int i = 0; i < cheats->count; i++) {
            changed = changed || cheats->cheats[i].on;
            cheats->cheats[i].on = false;
        }
        sound_play_effect(SFX_SETTING);
    }
}

static void text_draw (int x, int y, int width, rdpq_align_t align, menu_font_style_t style, const char *text) {
    rdpq_paragraph_builder_begin(
        &(rdpq_textparms_t) { .width = width, .height = TEXT_HEIGHT, .align = align, .wrap = WRAP_ELLIPSES },
        FNT_DEFAULT,
        NULL
    );
    rdpq_paragraph_builder_style(style);
    rdpq_paragraph_builder_span(text, strlen(text));
    rdpq_paragraph_t *layout = rdpq_paragraph_builder_end();
    rdpq_paragraph_render(layout, x, y);
    rdpq_paragraph_free(layout);
}

static void draw_list (void) {
    int first = selected - (ROWS / 2);
    if (first > cheats->count - ROWS) {
        first = cheats->count - ROWS;
    }
    if (first < 0) {
        first = 0;
    }
    int rows = (cheats->count - first < ROWS) ? cheats->count - first : ROWS;

    ui_components_fill_begin();
    for (int i = 0; i < rows; i++) {
        int y = LIST_Y + (i * ROW_HEIGHT);
        if (first + i == selected) {
            ui_components_fill_rect(PANEL_X0 + 6, y, PANEL_X1 - 20, y + ROW_HEIGHT, ROW_COLOR);
            ui_components_fill_rect(PANEL_X0 + 6, y, PANEL_X0 + 9, y + ROW_HEIGHT, GOLD_COLOR);
        }
        bool on = cheats->cheats[first + i].on;
        ui_components_fill_rect(PANEL_X0 + 16, y + 4, PANEL_X0 + 28, y + 16, on ? GOLD_COLOR : DARK_GOLD_COLOR);
        ui_components_fill_rect(PANEL_X0 + 18, y + 6, PANEL_X0 + 26, y + 14, on ? LAMP_ON_COLOR : LAMP_OFF_COLOR);
    }
    ui_components_fill_end();

    for (int i = 0; i < rows; i++) {
        const cheat_t *cheat = &cheats->cheats[first + i];
        menu_font_style_t style = cheat->on ? STL_YELLOW : ((first + i == selected) ? STL_DEFAULT : STL_GRAY);
        text_draw(TEXT_X, LIST_Y + (i * ROW_HEIGHT) + 1, PANEL_X1 - 26 - TEXT_X, ALIGN_LEFT, style, cheat->name);
    }

    if (cheats->count > ROWS) {
        ui_components_scrollbar_draw(PANEL_X1 - 14, LIST_Y, 8, ROWS * ROW_HEIGHT, selected, cheats->count, ROWS);
    }
}

static void draw (menu_t *menu, surface_t *display) {
    rdpq_attach(display, NULL);

    ui_components_background_draw();
    ui_components_layout_draw();

    ui_components_fill_begin();
    ui_components_fill_rect(PANEL_X0, VISIBLE_AREA_Y0 + 8, PANEL_X1, LAYOUT_ACTIONS_SEPARATOR_Y - 6, PANEL_COLOR);
    for (int i = 0; i < 3; i++) {
        ui_components_fill_rect(PANEL_X0 + 6, TITLE_Y + 2 + (i * 6), PANEL_X0 + 170, TITLE_Y + 5 + (i * 6), GOLD_COLOR);
        ui_components_fill_rect(PANEL_X1 - 170, TITLE_Y + 2 + (i * 6), PANEL_X1 - 6, TITLE_Y + 5 + (i * 6), GOLD_COLOR);
    }
    ui_components_fill_end();

    text_draw(PANEL_X0, TITLE_Y, PANEL_X1 - PANEL_X0, ALIGN_CENTER, STL_YELLOW, "G A M E   G E N I E");

    const char *name = menu->load.rom_info.metadata.name[0] ? menu->load.rom_info.metadata.name : path_last_get(menu->load.rom_path);
    text_draw(PANEL_X0 + 12, TITLE_Y + 25, PANEL_X1 - PANEL_X0 - 24, ALIGN_CENTER, STL_DEFAULT, name);

    if (!cheats) {
        text_draw(PANEL_X0 + 12, LIST_Y + 110, PANEL_X1 - PANEL_X0 - 24, ALIGN_CENTER, STL_DEFAULT, notice);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Back");
        rdpq_detach_show();
        return;
    }

    draw_list();

    int on = 0;
    for (int i = 0; i < cheats->count; i++) {
        on += cheats->cheats[i].on;
    }
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        "A: %s\n"
        "B: Back",
        cheats->cheats[selected].on ? "Turn off" : "Turn on"
    );
    if (on == 0) {
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "Start: Play without cheats\n");
    } else {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
            "Start: Play with %d cheat%s\n"
            "L: All off", on, on == 1 ? "" : "s"
        );
    }

    if (notice) {
        ui_components_messagebox_draw("%s", notice);
    }

    rdpq_detach_show();
}

static void deinit (void) {
    cheat_list_free(cheats);
    cheats = NULL;
}

void view_cheats_init (menu_t *menu) {
    selected = 0;
    changed = false;
    notice = NULL;

    if (!is_memory_expanded()) {
        notice = "Cheats need the Expansion Pak.";
        return;
    }

    path_t *path = path_clone(menu->load.rom_path);
    path_ext_replace(path, "datel.txt");
    cheats = cheat_list_load(path_get(path));
    if (cheats && cheats->count == 0) {
        deinit();
    }
    if (cheats) {
        path_free(path);
        path = path_clone(menu->load.rom_path);
        path_ext_replace(path, "ini");
        cheat_list_load_choice(cheats, path_get(path));
    } else {
        notice = "There are no cheats for this game on the card.";
    }
    path_free(path);
}

void view_cheats_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
    if (menu->next_mode != MENU_MODE_CHEATS) {
        deinit();
    }
}
