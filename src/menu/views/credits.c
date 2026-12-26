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
        menu->next_mode = menu->tab;
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    ui_components_layout_draw();

    ui_components_title_draw(MENU_NAME);

    ui_components_main_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "\n"
        "Version: %s\n"
        "Built: %s\n"
        "\n"
        "Based on N64FlashcartMenu by Mateusz Faderewski\n"
        "(Polprzewodnikowy), Robin Jones (NetworkFusion)\n"
        "and its contributors:\n"
        " https://github.com/Polprzewodnikowy/N64FlashcartMenu\n"
        "License: AGPL-3.0\n"
        "\n"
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
