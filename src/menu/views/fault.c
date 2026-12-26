#include "views.h"


static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    canvas_fill(0, 0, d->width, d->height, RGBA32(0x7F, 0x00, 0x00, 0xFF));

    const char *advice = "Turn the N64 off and on again.";
    if (menu->flashcart_err == FLASHCART_ERR_OUTDATED) {
        advice =
            "Update it to at least:\n"
            "SummerCart64 2.17.0\n"
            "64drive 2.05";
    } else if (menu->flashcart_err == FLASHCART_ERR_SD_CARD) {
        advice = "Turn the N64 off, take the SD card out, put it back in, and turn the N64 on again.";
    }

    ui_components_messagebox_draw("%s\n\n%s", flashcart_convert_error_message(menu->flashcart_err), advice);

    canvas_show();
}


void view_fault_init (menu_t *menu) {
    // Nothing to initialize (yet)
}

void view_fault_display (menu_t *menu, surface_t *display) {
    draw(menu, display);
}
