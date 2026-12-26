#include <time.h>

#include "../sound.h"
#include "views.h"


static int joypad[4];
static int accessory[4];


static const char *format_controller (int port) {
    if (!joypad[port]) {
        return "Not connected";
    }
    switch (accessory[port]) {
        case JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK: return "Connected, with Rumble Pak";
        case JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK: return "Connected, with Controller Pak";
        case JOYPAD_ACCESSORY_TYPE_TRANSFER_PAK: return "Connected, with Transfer Pak";
        case JOYPAD_ACCESSORY_TYPE_BIO_SENSOR: return "Connected, with Bio Sensor";
        case JOYPAD_ACCESSORY_TYPE_SNAP_STATION: return "Connected, with Snap Station";
        case JOYPAD_ACCESSORY_TYPE_NONE: return "Connected";
        default: return "Connected, with an unknown accessory";
    }
}


static void process (menu_t *menu) {
    JOYPAD_PORT_FOREACH (port) {
        joypad[port] = (joypad_get_style(port) != JOYPAD_STYLE_NONE);
        accessory[port] = joypad_get_accessory_type(port);
    }

    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    }
}

static void draw (menu_t *menu, surface_t *d) {
    rdpq_attach(d, NULL);

    ui_components_background_draw();

    ui_components_layout_draw();

    ui_components_title_draw("This N64");

    ui_components_main_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "\n"
        "Expansion Pak:   %s\n"
        "\n"
        "Controller 1:    %s\n"
        "Controller 2:    %s\n"
        "Controller 3:    %s\n"
        "Controller 4:    %s\n",
        is_memory_expanded() ? "Inserted" : "Not inserted",
        format_controller(0),
        format_controller(1),
        format_controller(2),
        format_controller(3)
    );

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "B: Back"
    );

    rdpq_detach_show();
}


void view_system_info_init (menu_t *menu) {
    // Nothing to initialize (yet)
}

void view_system_info_display (menu_t *menu, surface_t *display) {
    process(menu);

    draw(menu, display);
}
