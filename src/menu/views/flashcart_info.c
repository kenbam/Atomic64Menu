#include "views.h"
#include "../card_space.h"
#include "../playtime.h"
#include "../sound.h"
#include <libcart/cart.h>


static bool counts_playtime = false;
static uint32_t millivolts = 0;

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

static const char *format_power () {
    static char buffer[32];
    if (millivolts == 0) {
        return "Not available";
    }
    snprintf(buffer, sizeof(buffer), "%lu.%02lu V%s", (unsigned long)(millivolts / 1000), (unsigned long)(millivolts % 1000 / 10),
        millivolts < FLASHCART_LOW_VOLTAGE ? ", too low" : "");
    return buffer;
}

static const char *format_card_space () {
    static char buffer[48];
    uint64_t free_size, total_size;
    switch (card_space_get(&free_size, &total_size)) {
        case CARD_SPACE_COUNTING: return "Counting…";
        case CARD_SPACE_FAILED: return "Not available";
        case CARD_SPACE_KNOWN: break;
    }
    float gigabytes = free_size / (float)(1 << 30);
    if (gigabytes < 1) {
        snprintf(buffer, sizeof(buffer), "%lu MB free%s", (unsigned long)(free_size >> 20),
            free_size < CARD_SPACE_FULL ? ", full" : free_size < CARD_SPACE_LOW ? ", nearly full" : "");
    } else {
        snprintf(buffer, sizeof(buffer), "%.*f of %.0f GB free", gigabytes < 10 ? 1 : 0, gigabytes, total_size / (float)(1 << 30));
    }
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
        "Power:                     %s\n"
        "SD card:                   %s\n"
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
        format_power(),
        format_card_space(),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_64DD)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_RTC)),
        format_boolean_type(counts_playtime),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_USB)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_AUTO_CIC)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_AUTO_REGION)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_SAVE_WRITEBACK)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_BIOS_UPDATE_FROM_MENU)),
        format_boolean_type(flashcart_has_feature(FLASHCART_FEATURE_ROM_REBOOT_FAST))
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
    millivolts = flashcart_get_voltage();
}

void view_flashcart_info_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
