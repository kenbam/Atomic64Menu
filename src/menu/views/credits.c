#include "views.h"
#include "../sound.h"

#ifndef MENU_VERSION
#define MENU_VERSION "Unknown"
#endif

#ifndef BUILD_TIMESTAMP
#define BUILD_TIMESTAMP "Unknown"
#endif


static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER; 
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    ui_components_layout_draw();

    ui_components_title_draw("About this menu");

    ui_components_main_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "\n"
        "Version: %s\n"
        "Built: %s\n"
        "\n"
        "Based on:\n"
        " https://github.com/Polprzewodnikowy/N64FlashcartMenu\n"
        "Authors:\n"
        " Robin Jones / NetworkFusion\n"
        " Mateusz Faderewski / Polprzewodnikowy\n"
        "Contributors:\n"
        " Thank you to ALL project contributors,\n"
        " no matter how small the commit.\n"
        "Menu in the game, after the save states by:\n"
        " John Steinmeyer, drumstix576\n"
        " Jay Oster / Parasyte\n"
        "Open source software used:\n"
        " libdragon (UNLICENSE License)\n"
        " libspng (BSD 2-Clause License)\n"
        " mini.c (BSD 2-Clause License)\n"
        " minimp3 (CC0 1.0 Universal)\n"
        " miniz (MIT License)",
        MENU_VERSION,
        BUILD_TIMESTAMP
    );

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "B: Back"
    );

    canvas_show();
}


void view_credits_init (menu_t *menu) {
    // Nothing to initialize (yet)
}

void view_credits_display (menu_t *menu, surface_t *display) {
    process(menu);

    draw(menu, display);
}
