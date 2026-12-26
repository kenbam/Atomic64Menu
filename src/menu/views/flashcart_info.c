#include "views.h"
#include "../playtime.h"
#include "../sound.h"
#include <libcart/cart.h>


static bool counts_playtime = false;

static inline const char *format_boolean_type (bool bool_value) {
    return bool_value ? "Yes" : "No";
}

static const char *format_cart_type () {
    switch (cart_type) {
        case CART_CI:
            return "64drive";

        case CART_EDX:
            return "Series X EverDrive-64";

        case CART_ED:
            return "Series V EverDrive-64";

        case CART_SC:
            return "SummerCart64";

        default:        // Probably emulator
            return "Unknown, or an emulator";
    }
}

static const char *format_cart_version () {
    if (!flashcart_has_firmware_version()) {
        return "Not available";
    }

    flashcart_firmware_version_t version = flashcart_get_firmware_version();
    static char buffer[16];
    snprintf(buffer, sizeof(buffer), "%u.%u.%lu", version.major, version.minor, version.revision);
    return buffer;
}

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

    ui_components_title_draw("Flashcart");

    ui_components_main_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "\n"
        "Flashcart:                 %s\n"
        "Firmware:                  %s\n"
        "\n"
        "64DD disks:                %s\n"
        "Clock:                     %s\n"
        "Exact playtime:            %s\n"
        "USB:                       %s\n"
        "Finds the CIC type:        %s\n"
        "Finds the TV type:         %s\n"
        "Saves while playing:       %s\n"
        "Updates from the menu:     %s\n"
        "Reset restarts the game:   %s\n",
        format_cart_type(),
        format_cart_version(),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_64DD)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_RTC)),
        format_boolean_type(counts_playtime),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_USB)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_AUTO_CIC)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_AUTO_REGION)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_SAVE_WRITEBACK)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_BIOS_UPDATE_FROM_MENU)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_ROM_REBOOT_FAST))

        //TODO: display the battery and temperature information (if available).
        //format_diagnostic_data(flashcart_has_feature(FLASHCART_FEATURE_DIAGNOSTIC_DATA))
    );

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "B: Back"
    );

    canvas_show();
}


void view_flashcart_info_init (menu_t *menu) {
    counts_playtime = playtime_is_counted_by_flashcart();
}

void view_flashcart_info_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
