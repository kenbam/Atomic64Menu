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
        "^%02XMade by kenbam^%02X\n"
        "github.com/kenbam/Atomic64Menu\n"
        "\n"
        "The looks, Discover, playtime and the firmware that\n"
        "counts it, the 3D boxes and cartridges, the manuals, a\n"
        "place for each player, and Atomic64 Genesis were all made\n"
        "for this menu.\n"
        "\n"
        "^%02XThank you^%02X\n"
        "Mateusz Faderewski (Polprzewodnikowy), for\n"
        "the SummerCart64 and N64FlashcartMenu, the base of this.\n"
        "Robin Jones (NetworkFusion) and everybody who worked on it.\n"
        "The makers of RDK and of the emulators. John Steinmeyer,\n"
        "drumstix576 and Jay Oster, for the menu in the game.\n"
        "The README has all names and sources.\n"
        "License: AGPL-3.0",
        MENU_VERSION,
        BUILD_TIMESTAMP,
        STL_YELLOW, STL_DEFAULT, STL_YELLOW, STL_DEFAULT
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
