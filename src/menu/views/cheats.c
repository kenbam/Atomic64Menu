/**
 * @file cheats.c
 * @brief Choose the cheats and the mod of a game and start it
 * @ingroup views
 */

#include "../cheat_list.h"
#include "../game_name.h"
#include "../look.h"
#include "../rom_mod.h"
#include "../sound.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "views.h"

#define ROW_HEIGHT      (19)
#define PANEL_X0        (VISIBLE_AREA_X0 + 12)
#define PANEL_X1        (VISIBLE_AREA_X1 - 12)
#define PANEL_WIDTH     (PANEL_X1 - PANEL_X0)
#define TITLE_Y         (VISIBLE_AREA_Y0 + 14)
#define TABS_Y          (VISIBLE_AREA_Y0 + 64)
#define ROWS_MAX        (14)        // The tabs take the place of one
#define LIST_END        (VISIBLE_AREA_Y0 + 340)
#define NOTE_Y          (LIST_END + 6)
#define TEXT_X          (PANEL_X0 + 38)
#define TEXT_WIDTH      (PANEL_X1 - 26 - TEXT_X)
#define TEXT_SPARE      (14)    // Lines come out a bit wider than fonts_get_width() says

#define LINE_SIZE       (256)   // Longer than any name
#define SAVE_MARK       "changes your save"     // In the names in our cheat files

#define PANEL_COLOR     RGBA32(0x08, 0x08, 0x0A, 0xFF)
#define GOLD_COLOR      RGBA32(0xE0, 0xA8, 0x20, 0xFF)
#define DARK_GOLD_COLOR RGBA32(0x5A, 0x40, 0x08, 0xFF)
#define ROW_COLOR       RGBA32(0x38, 0x2A, 0x0A, 0xFF)
#define LAMP_ON_COLOR   RGBA32(0xFF, 0x30, 0x18, 0xFF)
#define LAMP_OFF_COLOR  RGBA32(0x30, 0x0C, 0x08, 0xFF)

typedef enum {
    PAGE_CHEATS,
    PAGE_MODS,
    PAGE_COUNT,
} page_t;

static rom_mod_name_t *mods = NULL;
static int mod_count = 0;
static int chosen_mod = -1;
static bool mod_changed = false;
static cheat_list_t *cheats = NULL;
static bool cheats_changed = false;
static bool has_save_line = false;  // The same while the page is open, so that the rows stay in their places
static page_t page;
static int selected[PAGE_COUNT];
static const char *notice = NULL;
static const char *hint = NULL;     // Until the cursor moves

static int row_count (page_t of) {
    return of == PAGE_MODS ? mod_count : cheats ? cheats->count : 0;
}

static bool row_is_on (int row) {
    return page == PAGE_MODS ? row == chosen_mod : cheats->cheats[row].on;
}

static const char *row_name (int row) {
    return page == PAGE_MODS ? mods[row] : cheats->cheats[row].name;
}

static bool cant_run (int row) {
    return page == PAGE_CHEATS && cheats->cheats[row].size < 0;
}

/** What stands behind the name in the list. */
static const char *row_note (int row) {
    static char number[16];
    if (cant_run(row)) {
        return "Can't run";
    }
    if (page == PAGE_MODS || cheats->cheats[row].same_name < 2) {
        return "";
    }
    snprintf(number, sizeof(number), "Code %d", cheats->cheats[row].same_name_number);
    return number;
}

/** How many bytes of a text fit in the width with "…" behind them, or all of them. */
static int get_cut (const char *text, float width) {
    char part[LINE_SIZE];
    int length = strlen(text);
    float full = fonts_get_width(text);
    if (full <= width) {
        return length;
    }
    int cut = length * width / full;
    cut = cut > (int)sizeof(part) - 4 ? (int)sizeof(part) - 4 : cut;
    for (; cut > 0; cut--) {
        // Letters such as "é" have more than one byte, and no space before the "…"
        if ((text[cut] & 0xC0) == 0x80 || text[cut - 1] == ' ') {
            continue;
        }
        snprintf(part, sizeof(part), "%.*s…", cut, text);
        if (fonts_get_width(part) <= width) {
            break;
        }
    }
    return cut;
}

static void shorten (char *out, size_t size, const char *text, float width) {
    int cut = get_cut(text, width);
    snprintf(out, size, "%.*s%s", cut, text, text[cut] ? "…" : "");
}

/** The space for a name in front of its note. */
static float row_name_width (int row) {
    const char *note = row_note(row);
    return TEXT_WIDTH - (note[0] ? fonts_get_width("  ") + fonts_get_width(note) + TEXT_SPARE : 0);
}

static bool has_tabs (void) {
    return row_count(PAGE_CHEATS) > 0 && row_count(PAGE_MODS) > 0;
}

static bool has_note (void) {
    return page == PAGE_CHEATS && cheats && cheats->note;
}

/** The lines between the list and the hint. */
static int fixed_lines (void) {
    return has_note() + (page == PAGE_CHEATS && has_save_line);
}

static int visible_rows (void) {
    return ROWS_MAX - has_tabs() - fixed_lines();
}

static int count_cheats_on (void) {
    int on = 0;
    for (int i = 0; cheats && i < cheats->count; i++) {
        on += cheats->cheats[i].on;
    }
    return on;
}

/** Whether one of the cheats that are on, or with `any` of all, is marked. */
static bool changes_save (bool any) {
    for (int i = 0; cheats && i < cheats->count; i++) {
        if ((any || cheats->cheats[i].on) && strstr(cheats->cheats[i].name, SAVE_MARK)) {
            return true;
        }
    }
    return false;
}

static void turn_cheats_off (void) {
    for (int i = 0; cheats && i < cheats->count; i++) {
        cheats_changed = cheats_changed || cheats->cheats[i].on;
        cheats->cheats[i].on = false;
    }
}

static bool mod_is_rebuilt (menu_t *menu) {
    return chosen_mod >= 0 && rom_mod_is_rebuilt(menu->storage_prefix, menu->load.rom_info.check_code, mods[chosen_mod], path_get(menu->load.rom_path));
}

static bool save_choice (menu_t *menu) {
    if (mod_changed) {
        const char *mod = chosen_mod < 0 ? "" : mods[chosen_mod];
        if (rom_config_setting_set_mod(menu->load.rom_path, &menu->load.rom_info, mod) != ROM_OK) {
            return false;
        }
        mod_changed = false;
    }
    if (!cheats || !cheats_changed) {
        return true;
    }
    path_t *path = path_clone(menu->load.rom_path);
    path_ext_replace(path, "ini");
    bool saved = cheat_list_save_choice(cheats, path_get(path));
    path_free(path);
    cheats_changed = !saved;
    return saved;
}

static void leave (menu_t *menu, bool play) {
    // Cheats can be on in the cheat file, before there is a choice.
    if (play && cheats && cheat_list_codes_on(cheats) > 0 && !menu->load.rom_info.settings.cheats_enabled) {
        cheats_changed = true;
    }
    if (!save_choice(menu)) {
        menu_show_error(menu, ERROR_TEXT_CARD_FULL);
        return;
    }
    sound_play_effect(play ? SFX_ENTER : SFX_EXIT);
    menu->load_pending.rom_file = play;
    menu->next_mode = MENU_MODE_LOAD_ROM;
}

static void hint_no_panel (menu_t *menu) {
    bool changed = chosen_mod >= 0 || count_cheats_on() > 0;
    if (!hint && changed && menu->load.rom_info.settings.in_game_panel) {
        hint = "Menu in the game is off with cheats or a mod.";
    }
}

static void toggle (menu_t *menu) {
    hint = NULL;
    int row = selected[page];
    if (page == PAGE_MODS) {
        chosen_mod = row == chosen_mod ? -1 : row;
        mod_changed = true;
        if (count_cheats_on() > 0 && mod_is_rebuilt(menu)) {
            turn_cheats_off();
            hint = "Cheats don't work with this mod. They are off now.";
        }
    } else {
        cheat_t *cheat = &cheats->cheats[row];
        if (!cheat->on && !cheat_list_fits(cheats, cheat)) {
            notice = cheat->size < 0 ? "This cheat can't run on this game." : "No space for this cheat. Turn another one off first.";
            sound_play_effect(SFX_ERROR);
            return;
        }
        cheat->on = !cheat->on;
        if (cheat->on && mod_is_rebuilt(menu)) {
            chosen_mod = -1;
            mod_changed = true;
            hint = "Cheats don't work with the mod. It is off now.";
        }
        cheats_changed = true;
    }
    hint_no_panel(menu);
    sound_play_effect(SFX_SETTING);
}

static void turn_all_off (void) {
    mod_changed = mod_changed || chosen_mod >= 0;
    chosen_mod = -1;
    turn_cheats_off();
    hint = NULL;
    sound_play_effect(SFX_SETTING);
}

static void move (int step) {
    int count = row_count(page);
    int row = selected[page] + step;
    if (abs(step) == 1) {
        row = (row + count) % count;
    } else {
        // Stops at the end while jumping
        row = row < 0 ? 0 : row >= count ? count - 1 : row;
    }
    if (row != selected[page]) {
        selected[page] = row;
        hint = NULL;
        sound_play_effect(SFX_CURSOR);
    }
}

static void process (menu_t *menu) {
    bool pressed = menu->actions.enter || menu->actions.back;
    if (notice && row_count(page) > 0 && pressed) {
        notice = NULL;
        sound_play_effect(SFX_EXIT);
        return;
    }
    if (menu->actions.back) {
        leave(menu, false);
        return;
    }
    if (row_count(page) == 0 || notice) {
        return;
    }

    int step = menu->actions.go_fast ? visible_rows() - 1 : 1;
    if (menu->actions.settings) {
        leave(menu, true);
    } else if (menu->actions.go_down) {
        move(step);
    } else if (menu->actions.go_up) {
        move(-step);
    } else if ((menu->actions.go_left || menu->actions.go_right) && has_tabs()) {
        page = !page;
        hint = NULL;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.enter) {
        toggle(menu);
    } else if (menu->actions.lz_context) {
        turn_all_off();
    }
}

static void draw_tab (page_t tab, const char *name, int on) {
    int x0 = PANEL_X0 + 6 + (tab * (PANEL_WIDTH / 2));
    int x1 = x0 + (PANEL_WIDTH / 2) - 12;
    char text[32];
    snprintf(text, sizeof(text), on > 0 ? "%s, %d on" : "%s", name, on);
    canvas_line(tab == page ? STL_YELLOW : STL_GRAY, ALIGN_CENTER, x0, TABS_Y, x1 - x0, text, NULL);
    canvas_fill(x0, TABS_Y + 21, x1, TABS_Y + 24, tab == page ? GOLD_COLOR : DARK_GOLD_COLOR);
}

/** The end of a name that is too long for its row, or a hint. The note of the file and the warning about saves are above it. */
static void draw_note (void) {
    const char *name = row_name(selected[page]);
    int cut = get_cut(name, row_name_width(selected[page]));
    char note[LINE_SIZE] = "";
    if (hint) {
        snprintf(note, sizeof(note), "%s", hint);
    } else if (name[cut]) {
        const char *rest = name + cut;
        while (rest > name && *rest != ' ') {
            rest--;
        }
        snprintf(note, sizeof(note), "…%s", rest);
    } else if (page == PAGE_CHEATS && cheats->cheats[selected[page]].same_name > 1) {
        snprintf(note, sizeof(note), cheats->cheats[selected[page]].same_name > 2 ? "If this code does nothing, try another one." : "If this code does nothing, try the other one.");
    } else if (page == PAGE_CHEATS && !has_save_line) {
        snprintf(note, sizeof(note), "What a cheat changes can stay in your save.");
    }
    canvas_line(hint ? STL_YELLOW : STL_GRAY, ALIGN_LEFT, TEXT_X, NOTE_Y, TEXT_WIDTH, note, NULL);
    int y = NOTE_Y - (fixed_lines() * ROW_HEIGHT);
    if (has_note()) {
        shorten(note, sizeof(note), cheats->note, TEXT_WIDTH - TEXT_SPARE);
        canvas_line(STL_DEFAULT, ALIGN_LEFT, TEXT_X, y, TEXT_WIDTH, note, NULL);
        y += ROW_HEIGHT;
    }
    if (page == PAGE_CHEATS && has_save_line) {
        bool is_on = changes_save(false);
        canvas_line(is_on ? STL_YELLOW : STL_GRAY, ALIGN_LEFT, TEXT_X, y, TEXT_WIDTH, is_on ? "A cheat that is on changes your save." : "What a cheat changes can stay in your save.", NULL);
    }
}

static void draw_list (void) {
    int count = row_count(page);
    int rows = visible_rows();
    int top = LIST_END - ((rows + fixed_lines()) * ROW_HEIGHT);
    if (count > rows) {
        ui_components_scrollbar_draw(PANEL_X1 - 14, top, 8, rows * ROW_HEIGHT, selected[page], count, rows);
    }
    int first = selected[page] - (rows / 2);
    first = first > count - rows ? count - rows : first;
    first = first < 0 ? 0 : first;
    rows = count - first < rows ? count - first : rows;

    for (int i = 0; i < rows; i++) {
        int row = first + i;
        int y = top + (i * ROW_HEIGHT);
        bool on = row_is_on(row);
        if (row == selected[page]) {
            canvas_fill(PANEL_X0 + 6, y, PANEL_X1 - 20, y + ROW_HEIGHT, ROW_COLOR);
            canvas_fill(PANEL_X0 + 6, y, PANEL_X0 + 9, y + ROW_HEIGHT, GOLD_COLOR);
        }
        canvas_fill(PANEL_X0 + 16, y + 4, PANEL_X0 + 28, y + 16, on ? GOLD_COLOR : DARK_GOLD_COLOR);
        canvas_fill(PANEL_X0 + 18, y + 6, PANEL_X0 + 26, y + 14, on ? LAMP_ON_COLOR : LAMP_OFF_COLOR);

        char name[LINE_SIZE];
        const char *note = row_note(row);
        if (note[0]) {
            shorten(name, sizeof(name), row_name(row), row_name_width(row));
        }
        canvas_line(on ? STL_YELLOW : cant_run(row) ? STL_GRAY : STL_DEFAULT, ALIGN_LEFT, TEXT_X, y + 1, TEXT_WIDTH, note[0] ? name : row_name(row), note);
    }
}

static void draw (menu_t *menu, surface_t *display) {
    canvas_begin(display);

    ui_components_background_draw();
    ui_components_layout_draw();

    canvas_fill(PANEL_X0, VISIBLE_AREA_Y0 + 8, PANEL_X1, LAYOUT_ACTIONS_SEPARATOR_Y - 6, PANEL_COLOR);
    fonts_set_page_styles(NULL);    // This panel is always dark.
    for (int i = 0; i < 3; i++) {
        canvas_fill(PANEL_X0 + 6, TITLE_Y + 2 + (i * 6), PANEL_X0 + 170, TITLE_Y + 5 + (i * 6), GOLD_COLOR);
        canvas_fill(PANEL_X1 - 170, TITLE_Y + 2 + (i * 6), PANEL_X1 - 6, TITLE_Y + 5 + (i * 6), GOLD_COLOR);
    }

    canvas_line(STL_YELLOW, ALIGN_CENTER, PANEL_X0, TITLE_Y, PANEL_WIDTH, page == PAGE_MODS ? "M O D S" : "G A M E   G E N I E", NULL);

    const char *name = menu->load.rom_info.metadata.name;
    char file_name[GAME_NAME_LENGTH];
    game_name_from_file(path_last_get(menu->load.rom_path), file_name, sizeof(file_name));
    canvas_line(STL_DEFAULT, ALIGN_CENTER, PANEL_X0 + 12, TITLE_Y + 25, PANEL_WIDTH - 24, name[0] ? name : file_name, NULL);

    if (row_count(page) == 0) {
        canvas_line(STL_DEFAULT, ALIGN_CENTER, PANEL_X0 + 12, VISIBLE_AREA_Y0 + 180, PANEL_WIDTH - 24, notice, NULL);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Back");
        canvas_show();
        return;
    }

    int on = count_cheats_on();
    if (has_tabs()) {
        draw_tab(PAGE_CHEATS, "Cheats", on);
        draw_tab(PAGE_MODS, "Mods", chosen_mod >= 0);
    }
    draw_list();
    draw_note();

    char start[48];
    view_load_rom_describe_start(start, sizeof(start), chosen_mod >= 0, on);
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        "%s\n"
        "B: Back%s",
        cant_run(selected[page]) ? "" : row_is_on(selected[page]) ? "A: Turn off" : "A: Turn on",
        !has_tabs() ? "" : page == PAGE_CHEATS ? " | ◀ ▶: Mods" : " | ◀ ▶: Cheats"
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
        "Start: %s\n"
        "%s", start, on > 0 || chosen_mod >= 0 ? "L: All off" : ""
    );

    if (notice) {
        ui_components_messagebox_draw("%s\n\nA: OK", notice);
    }

    canvas_show();
}

static void deinit (void) {
    free(mods);
    mods = NULL;
    mod_count = 0;
    cheat_list_free(cheats);
    cheats = NULL;
    look_made_room();
}

static void load_mods (menu_t *menu) {
    const char *chosen = menu->load.rom_info.settings.mod;
    bool complete;
    mod_count = rom_mod_list(menu->storage_prefix, menu->load.rom_info.check_code, &mods, &complete);
    chosen_mod = -1;
    for (int i = 0; i < mod_count; i++) {
        if (strcmp(mods[i], chosen) == 0) {
            chosen_mod = i;
        }
    }
    // Forget a mod that is no longer on the card.
    mod_changed = complete && mod_count > 0 && chosen_mod < 0 && chosen[0];
}

static void load_cheats (menu_t *menu) {
    path_t *path = path_clone(menu->load.rom_path);
    path_t *ini_path = path_clone(menu->load.rom_path);
    path_ext_replace(path, "datel.txt");
    path_ext_replace(ini_path, "ini");
    bool has_failed;
    do {
        cheats = cheat_list_load(path_get(path), menu->load.rom_info.game_code, &has_failed);
        if (cheats && !cheat_list_load_choice(cheats, path_get(ini_path))) {
            cheat_list_free(cheats);
            cheats = NULL;
            has_failed = true;
        }
    } while (has_failed && look_make_room());
    if (has_failed) {
        notice = "The cheats can't be loaded.";
    }
    if (cheats) {
        cheat_list_sort(cheats);
    }
    path_free(path);
    path_free(ini_path);
    cheats_changed = false;
    has_save_line = changes_save(true);
}

void view_cheats_init (menu_t *menu) {
    notice = NULL;
    hint = NULL;
    load_mods(menu);
    if (is_memory_expanded()) {
        load_cheats(menu);
    }
    if (count_cheats_on() > 0 && mod_is_rebuilt(menu)) {
        turn_cheats_off();
        hint = "Cheats don't work with this mod. They are off now.";
    } else if (cheats && cheats->left_out) {
        static char text[128];
        const char *start = "Turned off, no space: ";
        char name[128], more[24] = "";
        if (cheats->left_out_count > 1) {
            snprintf(more, sizeof(more), " and %d more", cheats->left_out_count - 1);
        }
        shorten(name, sizeof(name), cheats->left_out, TEXT_WIDTH - fonts_get_width(start) - fonts_get_width(more) - TEXT_SPARE);
        snprintf(text, sizeof(text), "%s%s%s", start, name, more);
        hint = text;
    }
    hint_no_panel(menu);

    bool mods_first = !cheats || (chosen_mod >= 0 && count_cheats_on() == 0);
    page = mod_count > 0 && mods_first ? PAGE_MODS : PAGE_CHEATS;
    selected[PAGE_CHEATS] = 0;
    selected[PAGE_MODS] = chosen_mod >= 0 ? chosen_mod : 0;
    if (row_count(page) == 0 && !notice) {
        notice = is_memory_expanded() ? "There are no cheats or mods for this game on the SD card." : "Cheats need an Expansion Pak.";
    }
}

void view_cheats_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
    if (menu->next_mode != MENU_MODE_CHEATS) {
        deinit();
    }
}
