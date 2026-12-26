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
        "Version: %s, built %s\n"
        "\n"
        "Thank you, Mateusz Faderewski (Polprzewodnikowy), for\n"
        "N64FlashcartMenu, on which this menu is based, and for\n"
        "the SummerCart64. Thank you, Robin Jones (NetworkFusion)\n"
        "and everybody who worked on it with you:\n"
        " github.com/n64brew/N64FlashcartMenu\n"
        "Suprapote, Christopher Bonhage, IlDucci, Ross Gouldthorpe,\n"
        "VicesOfTheMind, thekovic, dpranker, LuEnCam, XLuma, Fazana,\n"
        "Giovanni Bajo, Guillermo Horacio Romero Villa, kaylagator,\n"
        "floppyD, Andrew C. Dvorak, Jose Diaz-Gonzalez, john-steinmeyer\n"
        "\n"
        "With libdragon, libspng, mini.c, minimp3, miniz, a list from\n"
        "ares, box art from n64-tools and libretro, and facts and\n"
        "cheats from many others. The README names them.\n"
        "\n"
        "Menu in the game: after the save states by John\n"
        "Steinmeyer and drumstix576, and work by Jay Oster.\n"
        "\n"
        "A separate project with its own direction. License: AGPL-3.0",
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
