/**
 * @file players.c
 * @brief Who plays: the question when the console is turned on, changing it later, and the list in the settings
 * @ingroup view
 */

#include <stdio.h>
#include <string.h>

#include <libdragon.h>

#include "../look.h"
#include "../name_keyboard.h"
#include "../player_start.h"
#include "../player_tile.h"
#include "../players.h"
#include "../screensaver.h"
#include "../sound.h"
#include "../ui_components/constants.h"
#include "utils/utils.h"
#include "views.h"

#define COLUMNS         (4)
#define TILE_STEP_X     (140)
#define TILE_STEP_Y     (132)
#define TILES_Y         (136)
#define SMALL_TILES_Y   (68)        // With two rows
#define TEXT_Y          (318)
#define SMALL_TEXT_Y    (344)
#define REMOVED_MAX     (8)

static enum { PAGE_QUESTION, PAGE_CHANGE, PAGE_LIST } page;
static int selected;
static enum { TYPES_NOTHING, TYPES_FIRST_NAME, TYPES_NEW_NAME, TYPES_OTHER_NAME } typing;
static char first_name[PLAYER_NAME_LENGTH];     // For the first player, if it comes with the first new one
static bool asks_remove;
static char message[512];

static void open_page (menu_t *menu, int which) {
    page = which;
    selected = players_current();
    menu->next_mode = MENU_MODE_PLAYERS;
}

void players_open_question (menu_t *menu) {
    open_page(menu, PAGE_QUESTION);
}

void players_open_change (menu_t *menu, void *arg) {
    open_page(menu, PAGE_CHANGE);
}

void players_open_list (menu_t *menu, void *arg) {
    if (players_get_state() == PLAYERS_UNREADABLE) {
        menu_show_error(menu, (char *)player_get_problem());
        return;
    }
    open_page(menu, PAGE_LIST);
}

static void say (const char *text) {
    snprintf(message, sizeof(message), "%s", text);
}

static void say_failure (void) {
    say("Nothing was changed.\n\nThe SD card may be full or write-protected.");
    sound_play_effect(SFX_ERROR);
}

static bool has_new (void) {
    return page == PAGE_LIST && players_count() < PLAYERS_MAX;
}

static bool is_new (void) {
    return selected == players_count();
}


static void type_new_name (menu_t *menu, void *arg) {
    first_name[0] = '\0';
    // From now on, "Player 1" would tell nobody whose the old saves are.
    typing = players_count() == 1 && players_first_is_unnamed() ? TYPES_FIRST_NAME : TYPES_NEW_NAME;
    name_keyboard_open("", PLAYER_NAME_TYPED);
}

static void rename_player (menu_t *menu, void *arg) {
    typing = TYPES_OTHER_NAME;
    name_keyboard_open(players_get(selected)->name, PLAYER_NAME_TYPED);
}

static void ask_remove (menu_t *menu, void *arg) {
    if (selected == players_current()) {
        char text[256];
        snprintf(text, sizeof(text), "%s is playing now.\n\nLet somebody else play first, with Start on any tab.", players_get(selected)->name);
        say(text);
        sound_play_effect(SFX_ERROR);
    } else {
        asks_remove = true;
    }
}

static void set_color (menu_t *menu, void *arg) {
    if (!players_set_color(selected, (int)(uintptr_t)arg)) {
        say_failure();
    }
}

static int get_color (menu_t *menu) {
    return players_get(selected)->color;
}

static component_context_menu_t color_menu = { .get_default_selection = get_color, .list = {
    { .text = "Blue", .action = set_color, .arg = (void *)0 },
    { .text = "Red", .action = set_color, .arg = (void *)1 },
    { .text = "Green", .action = set_color, .arg = (void *)2 },
    { .text = "Yellow", .action = set_color, .arg = (void *)3 },
    { .text = "Purple", .action = set_color, .arg = (void *)4 },
    { .text = "Orange", .action = set_color, .arg = (void *)5 },
    { .text = "Turquoise", .action = set_color, .arg = (void *)6 },
    { .text = "Pink", .action = set_color, .arg = (void *)7 },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static component_context_menu_t player_menu = { .row_selected = -1, .list = {
    { .text = "Rename", .action = rename_player },
    { .text = "Color ▶", .submenu = &color_menu },
    { .text = "Remove", .action = ask_remove },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static component_context_menu_t first_player_menu = { .row_selected = -1, .list = {
    { .text = "Rename", .action = rename_player },
    { .text = "Color ▶", .submenu = &color_menu },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static player_t removed[REMOVED_MAX];
static char removed_texts[REMOVED_MAX][PLAYER_NAME_LENGTH + 24];
static component_context_menu_t new_menu = { .row_selected = -1, .list = { [REMOVED_MAX + 1] = COMPONENT_CONTEXT_MENU_LIST_END } };

static void bring_back (menu_t *menu, void *arg) {
    int index = (int)(uintptr_t)arg;
    if (!players_bring_back(&removed[index])) {
        say_failure();
    }
}

/** Two of them can have the same name. The code of the folder tells nobody anything, so they get numbers. */
static void write_removed_text (int index, int count) {
    int same = 0, before = 0;
    for (int i = 0; i < count; i++) {
        bool is_same = strcasecmp(removed[i].name, removed[index].name) == 0;
        same += is_same;
        before += is_same && i < index;
    }
    if (same > 1) {
        snprintf(removed_texts[index], sizeof(removed_texts[index]), "Bring back %s (%d)", removed[index].name, before + 1);
    } else {
        snprintf(removed_texts[index], sizeof(removed_texts[index]), "Bring back %s", removed[index].name);
    }
}

static component_context_menu_t *get_menu (void) {
    return is_new() ? &new_menu : selected == 0 ? &first_player_menu : &player_menu;
}

static void open_menu (menu_t *menu) {
    if (is_new()) {
        int count = players_find_removed(removed, REMOVED_MAX);
        if (count == 0) {
            type_new_name(menu, NULL);
            return;
        }
        new_menu.list[0].text = "New name";
        new_menu.list[0].action = type_new_name;
        for (int i = 0; i < REMOVED_MAX; i++) {
            if (i < count) {
                write_removed_text(i, count);
            }
            new_menu.list[i + 1].text = i < count ? removed_texts[i] : NULL;
            new_menu.list[i + 1].action = bring_back;
            new_menu.list[i + 1].arg = (void *)(uintptr_t)i;
        }
    }
    ui_components_context_menu_init(get_menu());
    ui_components_context_menu_show(get_menu());
}


static bool is_taken (const char *name) {
    for (int i = 0; i < players_count(); i++) {
        const char *taken = i == 0 && first_name[0] ? first_name : players_get(i)->name;
        bool is_own = (typing == TYPES_OTHER_NAME && i == selected) || (typing == TYPES_FIRST_NAME && i == 0);
        if (!is_own && strcasecmp(taken, name) == 0) {
            return true;
        }
    }
    return false;
}

static void finish_name (void) {
    char name[PLAYER_NAME_LENGTH], text[256];
    snprintf(name, sizeof(name), "%s", name_keyboard_text());
    for (size_t length = strlen(name); length > 0 && name[length - 1] == ' ';) {
        name[--length] = '\0';
    }
    if (is_taken(name)) {
        snprintf(text, sizeof(text), "There is already a player called %s.", name);
        say(text);
        sound_play_effect(SFX_ERROR);
        return;
    }
    if (typing == TYPES_FIRST_NAME) {
        snprintf(first_name, sizeof(first_name), "%s", name);
        typing = TYPES_NEW_NAME;
        name_keyboard_open("", PLAYER_NAME_TYPED);
        return;
    }
    bool is_new_player = typing == TYPES_NEW_NAME;
    typing = TYPES_NOTHING;
    if (!(is_new_player ? players_add(name, first_name[0] ? first_name : NULL) : players_rename(selected, name))) {
        say_failure();
    } else if (is_new_player && players_count() == 2) {
        snprintf(text, sizeof(text), "%s can play now.\n\nTo change who plays, press Start on any tab. The menu also asks when you turn the N64 on.", name);
        say(text);
    }
}

static void choose (menu_t *menu) {
    const char *problem = player_choose(menu, selected);
    if (problem) {
        say(problem);
        sound_play_effect(SFX_ERROR);
        return;
    }
    sound_play_effect(SFX_ENTER);
    // At the start, what comes next may be a virtual pak that has to be put back.
    menu->next_mode = page == PAGE_QUESTION ? MENU_MODE_STARTUP : menu->tab;
}

static void move (menu_t *menu) {
    int count = players_count() + has_new();
    int next = selected;
    if (menu->actions.go_left || menu->actions.go_right) {
        next += menu->actions.go_right ? 1 : -1;
    } else if (menu->actions.go_up) {
        next -= COLUMNS;
    } else if (menu->actions.go_down && selected / COLUMNS < (count - 1) / COLUMNS) {
        next = selected + COLUMNS < count ? selected + COLUMNS : count - 1;
    }
    if (next != selected && next >= 0 && next < count) {
        selected = next;
        sound_play_effect(SFX_CURSOR);
    }
}

static void process (menu_t *menu) {
    if (message[0]) {
        if (menu->actions.enter || menu->actions.back) {
            message[0] = '\0';
            sound_play_effect(SFX_ENTER);
        }
        return;
    }
    if (asks_remove) {
        screensaver_keep_awake();
        if (menu->actions.enter) {
            asks_remove = false;
            sound_play_effect(SFX_ENTER);
            if (!players_remove(selected)) {
                say_failure();
            }
        } else if (menu->actions.back) {
            asks_remove = false;
            sound_play_effect(SFX_EXIT);
        }
        return;
    }
    if (typing) {
        name_keyboard_result_t result = name_keyboard_process(menu);
        if (result == NAME_KEYBOARD_DONE) {
            finish_name();
        } else if (result == NAME_KEYBOARD_CANCELED) {
            typing = TYPES_NOTHING;
        }
        return;
    }
    if (page == PAGE_LIST && ui_components_context_menu_process(menu, get_menu())) {
        return;
    }
    // Children press Start first.
    if (menu->actions.enter || (page == PAGE_QUESTION && menu->actions.settings)) {
        if (page == PAGE_LIST) {
            open_menu(menu);
            sound_play_effect(SFX_ENTER);
        } else {
            choose(menu);
        }
    } else if (menu->actions.back && page != PAGE_QUESTION) {
        menu->next_mode = page == PAGE_LIST ? MENU_MODE_SETTINGS_EDITOR : menu->tab;
        sound_play_effect(SFX_EXIT);
    } else {
        move(menu);
    }
}


static void draw_tile (int index, int count) {
    bool small = count > COLUMNS;
    int height = small ? PLAYER_TILE_HEIGHT_SMALL : PLAYER_TILE_HEIGHT;
    int row = index / COLUMNS;
    int in_row = MIN(count - (row * COLUMNS), COLUMNS);
    int x = DISPLAY_CENTER_X - (((in_row - 1) * TILE_STEP_X) + PLAYER_TILE_WIDTH) / 2 + ((index % COLUMNS) * TILE_STEP_X);
    int y = small ? SMALL_TILES_Y + (row * TILE_STEP_Y) : TILES_Y;

    bool is_player = index < players_count();
    const char *name = is_player ? players_get(index)->name : "New player";
    player_tile_draw(x, y, height, is_player ? players_get(index)->color : PLAYER_TILE_NEW, name, true, index == selected);
}

static void draw_text (int y, const char *text) {
    canvas_text(&(rdpq_textparms_t) {
        .style_id = look_page_style(STL_GRAY), .width = VISIBLE_AREA_WIDTH - 40, .align = ALIGN_CENTER, .wrap = WRAP_WORD, .disable_aa_fix = true,
    }, VISIBLE_AREA_X0 + 20, y, text, strlen(text));
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);
    ui_components_background_draw();
    ui_components_layout_draw();

    if (typing) {
        bool is_first = typing == TYPES_FIRST_NAME;
        ui_components_title_draw(is_first ? "Who has played here so far?" : typing == TYPES_NEW_NAME ? "Name of the new player" : "Another name");
        name_keyboard_draw(is_first ? players_get(0)->color : typing == TYPES_NEW_NAME ? players_next_color() : players_get(selected)->color,
            is_first ? "All saves on this card stay with this player." : "");
    } else {
        ui_components_title_draw(page == PAGE_LIST ? "Players" : "Who's playing?");
        int count = players_count() + has_new();
        for (int i = 0; i < count; i++) {
            draw_tile(i, count);
        }
        int text_y = count > COLUMNS ? SMALL_TEXT_Y : TEXT_Y;
        if (page == PAGE_LIST) {
            draw_text(text_y, "Everybody has their own saves, favorites and playtime.\nSettings, cheats and mods are shared.");
        } else if (players_get_state() != PLAYERS_OK) {
            draw_text(text_y, "The list of players was damaged. These players are\n"
                "on the SD card, and all their saves are still there.");
        }
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: %s\n%s",
            page != PAGE_LIST ? "Choose" : is_new() ? "New player" : "Change", page != PAGE_QUESTION ? "B: Back" : "");
        if (page == PAGE_LIST) {
            ui_components_context_menu_draw(get_menu());
        }
    }

    if (asks_remove) {
        const char *name = players_get(selected)->name;
        ui_components_messagebox_draw(
            "Remove %s?\n\n"
            "%s's saves stay on the SD card. To bring them back, choose New player.\n\n"
            "A: Remove        B: Cancel",
            name, name
        );
    }
    if (message[0]) {
        ui_components_messagebox_draw("%s\n\nA: OK", message);
    }
    canvas_show();
}

void view_players_init (menu_t *menu) {
    typing = TYPES_NOTHING;
    asks_remove = false;
    message[0] = '\0';
    player_menu.row_selected = first_player_menu.row_selected = new_menu.row_selected = -1;
}

void view_players_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
