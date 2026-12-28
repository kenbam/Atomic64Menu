/**
 * @file start_menu.c
 * @brief The menu of the Start button, over any tab
 * @ingroup menu
 */

#include "list_view.h"
#include "menu_paths.h"
#include "players.h"
#include "sound.h"
#include "start_menu.h"
#include "ui_components.h"
#include "views/views.h"

static void open_screen(menu_t *menu, void *arg) {
    menu->next_mode = (menu_mode_t)(uintptr_t)arg;
}

static component_context_menu_t about_menu = { .list = {
    { .text = "This menu", .action = open_screen, .arg = (void *)MENU_MODE_CREDITS },
    { .text = "The flashcart", .action = open_screen, .arg = (void *)MENU_MODE_FLASHCART },
    { .text = "The N64", .action = open_screen, .arg = (void *)MENU_MODE_SYSTEM_INFO },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void open_music(menu_t *menu, void *arg) {
    view_browser_pick(menu, BROWSER_PICKER_SONGS, "/" MENU_DIR "/music", NULL, menu->mode);
}

static void toggle_view(menu_t *menu, void *arg) {
    list_view_toggle(menu);
}

#define ROWS_FOR_ALL    (6)     // The others follow, so that these stay where they are without them

static component_context_menu_t start_menu = { .row_selected = -1, .list = {
    { .text = "Search...", .action = view_browser_open_search },
    { .text = "Settings", .action = open_screen, .arg = (void *)MENU_MODE_SETTINGS_EDITOR },
    { .text = "Music", .action = open_music },
    { .text = "Controller Pak", .action = open_screen, .arg = (void *)MENU_MODE_CONTROLLER_PAK },
    { .text = "Virtual paks", .action = open_screen, .arg = (void *)MENU_MODE_VIRTUAL_PAKS },
    { .text = "About ▶", .submenu = &about_menu },
    [ROWS_FOR_ALL + 2] = COMPONENT_CONTEXT_MENU_LIST_END,
}};

void start_menu_open(menu_t *menu, bool has_view) {
    static char player[PLAYER_NAME_LENGTH + 16];
    int row = ROWS_FOR_ALL;
    if (has_view) {
        start_menu.list[row].text = list_view_is_grid(menu) ? "Show as list" : "Show as grid";
        start_menu.list[row++].action = toggle_view;
    }
    if (players_shown_name()) {
        snprintf(player, sizeof(player), "Player: %s", players_shown_name());
        start_menu.list[row].text = player;
        start_menu.list[row++].action = players_open_change;
    }
    start_menu.list[row].text = NULL;
    ui_components_context_menu_init(&start_menu);
    ui_components_context_menu_show(&start_menu);
    sound_play_effect(SFX_SETTING);
}

bool start_menu_process(menu_t *menu) {
    return ui_components_context_menu_process(menu, &start_menu);
}

void start_menu_draw(void) {
    ui_components_context_menu_draw(&start_menu);
}
