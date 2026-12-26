/**
 * @file cheats.c
 * @brief Choose the mod and the cheats of a game and start it
 * @ingroup views
 */

#include "../cheat_list.h"
#include "../rom_mod.h"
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

/** The mods come first in the list, then the cheats. */
static rom_mod_name_t *mods = NULL;
static int mod_count = 0;
static int chosen_mod = -1;
static bool mod_changed = false;
static cheat_list_t *cheats = NULL;
static int selected = 0;
static bool changed = false;
static const char *notice = NULL;

static int row_count (void) {
    return mod_count + (cheats ? cheats->count : 0);
}

static bool row_is_on (int row) {
    return row < mod_count ? row == chosen_mod : cheats->cheats[row - mod_count].on;
}

static bool save_choice (menu_t *menu) {
    if (mod_changed) {
        const char *mod = chosen_mod < 0 ? "" : mods[chosen_mod];
        if (rom_config_setting_set_mod(menu->load.rom_path, &menu->load.rom_info, mod) != ROM_OK) {
            return false;
        }
        mod_changed = false;
    }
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
    // Cheats can be on in the cheat file, before there is a choice.
    if (play && cheats && cheat_list_codes_on(cheats) > 0 && !menu->load.rom_info.settings.cheats_enabled) {
        changed = true;
    }
    if (!save_choice(menu)) {
        menu_show_error(menu, "Couldn't save the choice. Is the SD card full?");
        return;
    }
    sound_play_effect(play ? SFX_ENTER : SFX_EXIT);
    menu->load_pending.rom_file = play;
    menu->next_mode = MENU_MODE_LOAD_ROM;
}

static void toggle (void) {
    if (selected < mod_count) {
        chosen_mod = selected == chosen_mod ? -1 : selected;
        mod_changed = true;
        sound_play_effect(SFX_SETTING);
        return;
    }
    cheat_t *cheat = &cheats->cheats[selected - mod_count];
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
    if (row_count() == 0) {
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
        selected = (selected + step < row_count()) ? selected + step : (step == 1 ? 0 : row_count() - 1);
    } else if (menu->actions.go_up) {
        selected = (selected >= step) ? selected - step : (step == 1 ? row_count() - 1 : 0);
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
        mod_changed = mod_changed || chosen_mod >= 0;
        chosen_mod = -1;
        for (int i = 0; cheats && i < cheats->count; i++) {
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
    if (first > row_count() - ROWS) {
        first = row_count() - ROWS;
    }
    if (first < 0) {
        first = 0;
    }
    int rows = (row_count() - first < ROWS) ? row_count() - first : ROWS;

    ui_components_fill_begin();
    for (int i = 0; i < rows; i++) {
        int y = LIST_Y + (i * ROW_HEIGHT);
        if (first + i == selected) {
            ui_components_fill_rect(PANEL_X0 + 6, y, PANEL_X1 - 20, y + ROW_HEIGHT, ROW_COLOR);
            ui_components_fill_rect(PANEL_X0 + 6, y, PANEL_X0 + 9, y + ROW_HEIGHT, GOLD_COLOR);
        }
        bool on = row_is_on(first + i);
        ui_components_fill_rect(PANEL_X0 + 16, y + 4, PANEL_X0 + 28, y + 16, on ? GOLD_COLOR : DARK_GOLD_COLOR);
        ui_components_fill_rect(PANEL_X0 + 18, y + 6, PANEL_X0 + 26, y + 14, on ? LAMP_ON_COLOR : LAMP_OFF_COLOR);
    }
    ui_components_fill_end();

    for (int i = 0; i < rows; i++) {
        int row = first + i;
        bool is_mod = row < mod_count;
        menu_font_style_t style = row_is_on(row) ? STL_YELLOW : ((row == selected) ? STL_DEFAULT : (is_mod ? STL_BLUE : STL_GRAY));
        const char *name = is_mod ? mods[row] : cheats->cheats[row - mod_count].name;
        text_draw(TEXT_X, LIST_Y + (i * ROW_HEIGHT) + 1, PANEL_X1 - (is_mod ? 70 : 26) - TEXT_X, ALIGN_LEFT, style, name);
        if (is_mod) {
            text_draw(PANEL_X1 - 66, LIST_Y + (i * ROW_HEIGHT) + 1, 40, ALIGN_RIGHT, STL_BLUE, "MOD");
        }
    }

    if (row_count() > ROWS) {
        ui_components_scrollbar_draw(PANEL_X1 - 14, LIST_Y, 8, ROWS * ROW_HEIGHT, selected, row_count(), ROWS);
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

    if (row_count() == 0) {
        text_draw(PANEL_X0 + 12, LIST_Y + 110, PANEL_X1 - PANEL_X0 - 24, ALIGN_CENTER, STL_DEFAULT, notice);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Back");
        rdpq_detach_show();
        return;
    }

    draw_list();

    int on = 0;
    for (int i = 0; cheats && i < cheats->count; i++) {
        on += cheats->cheats[i].on;
    }
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        "A: %s\n"
        "B: Back",
        row_is_on(selected) ? "Turn off" : "Turn on"
    );
    if (on == 0) {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
            chosen_mod < 0 ? "Start: Play as it is\n" : "Start: Play the mod\nL: All off"
        );
    } else {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
            "Start: Play %swith %d cheat%s\n"
            "L: All off", chosen_mod < 0 ? "" : "the mod ", on, on == 1 ? "" : "s"
        );
    }

    if (notice && row_count() > 0) {
        ui_components_messagebox_draw("%s", notice);
    }

    rdpq_detach_show();
}

static void deinit (void) {
    free(mods);
    mods = NULL;
    mod_count = 0;
    cheat_list_free(cheats);
    cheats = NULL;
}

void view_cheats_init (menu_t *menu) {
    selected = 0;
    changed = false;
    notice = NULL;

    mod_count = rom_mod_list(menu->storage_prefix, menu->load.rom_info.check_code, &mods);
    chosen_mod = -1;
    for (int i = 0; i < mod_count; i++) {
        if (strcmp(mods[i], menu->load.rom_info.settings.mod) == 0) {
            chosen_mod = i;
        }
    }
    // Forget a mod that is no longer on the card. Its folder can also be unreadable just now.
    mod_changed = mod_count > 0 && chosen_mod < 0 && menu->load.rom_info.settings.mod[0];

    if (!is_memory_expanded()) {
        notice = "Cheats need the Expansion Pak.";
        return;
    }

    path_t *path = path_clone(menu->load.rom_path);
    path_ext_replace(path, "datel.txt");
    cheats = cheat_list_load(path_get(path));
    if (cheats && cheats->count == 0) {
        cheat_list_free(cheats);
        cheats = NULL;
    }
    if (cheats) {
        path_free(path);
        path = path_clone(menu->load.rom_path);
        path_ext_replace(path, "ini");
        cheat_list_load_choice(cheats, path_get(path));
    } else if (mod_count == 0) {
        notice = "There are no cheats or mods for this game on the card.";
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
