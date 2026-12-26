#include <stdlib.h>
#include "../fonts.h"
#include "../sound.h"
#include "../ui_components/constants.h"

#include "../native_image.h"
#include "../png_decoder.h"
#include "views.h"

#define IMAGE_NATIVE_SIDECAR ".nimg"
#define HINT_MS     (4000)
#define HINT_Y      (VISIBLE_AREA_Y1 - 28)


static bool show_message;
static bool image_loading;
static bool image_set_as_background;
static surface_t *image;
static uint64_t hint_until_ms;      // 0 until the picture is shown


static char *convert_error_message (png_err_t err) {
    switch (err) {
        case PNG_ERR_OUT_OF_MEM: return "There isn't enough memory to show this picture.";
        case PNG_ERR_NO_FILE: return "This picture can't be opened.";
        default: return "This picture can't be shown.\n\nIt has to be a PNG of at most 640 by 480.";
    }
}

static void image_callback (png_err_t err, surface_t *decoded_image, void *callback_data) {
    menu_t *menu = (menu_t *) (callback_data);

    image_loading = false;
    image = decoded_image;

    if (err != PNG_OK) {
        menu_show_error(menu, convert_error_message(err));
    }
}


static void process (menu_t *menu) {
    if (menu->actions.back) {
        if (show_message) {
            show_message = false;
        } else {
            menu->next_mode = MENU_MODE_BROWSER;
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.enter && image) {
        if (show_message) {
            show_message = false;
            image_set_as_background = true;
            menu->next_mode = MENU_MODE_BROWSER;
            if (menu->browser.picker == BROWSER_PICKER_BACKGROUND) {
                view_browser_close_picker(menu);
            }
        } else {
            show_message = true;
        }
        sound_play_effect(SFX_ENTER);
    }
}

static void draw (menu_t *menu, surface_t *d) {
    if (!image) {
        rdpq_attach(d, NULL);

        ui_components_background_draw();

        ui_components_loader_draw(png_decoder_get_progress(), "Loading...");
    } else {
        if (hint_until_ms == 0) {
            hint_until_ms = get_ticks_ms() + HINT_MS;
        }
        rdpq_attach_clear(d, NULL);

        uint16_t x = (d->width / 2) - (image->width / 2);
        uint16_t y = (d->height / 2) - (image->height / 2);

        rdpq_mode_push();
            rdpq_set_mode_copy(false);
            rdpq_tex_blit(image, x, y, NULL);
        rdpq_mode_pop();

        if (show_message) {
            ui_components_messagebox_draw(
                "Use this picture as background?\n\n"
                "A: Use        B: Cancel"
            );
        } else if (image_set_as_background) {
            ui_components_messagebox_draw("Saving the background...");
        } else if (get_ticks_ms() < hint_until_ms) {
            ui_components_box_draw(VISIBLE_AREA_X0, HINT_Y, VISIBLE_AREA_X1, HINT_Y + 28, RGBA32(0x00, 0x00, 0x00, 0xFF));
            rdpq_text_print(
                &(rdpq_textparms_t) { .width = VISIBLE_AREA_WIDTH, .align = ALIGN_CENTER },
                FNT_DEFAULT, VISIBLE_AREA_X0, HINT_Y + 19, "A: Use as background        B: Back"
            );
        }
    }

    rdpq_detach_show();
}

static void deinit (menu_t *menu) {
    if (image_loading) {
        png_decoder_abort();
    }

    if (image) {
        if (image_set_as_background) {
            ui_components_background_replace_image(image);
        } else {
            rspq_wait(); // The last frame may still be drawing it
            surface_free(image);
            free(image);
        }
    }
}


void view_image_viewer_init (menu_t *menu) {
    show_message = false;
    image_loading = true;
    image_set_as_background = false;
    image = NULL;
    hint_until_ms = 0;

    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);

    image = native_image_load_sidecar_rgba16(path_get(path), IMAGE_NATIVE_SIDECAR, 640, 480);
    if (image) {
        image_loading = false;
    } else {
        png_err_t err = png_decoder_start(path_get(path), 640, 480, image_callback, menu);
        if (err != PNG_OK) {
            menu_show_error(menu, convert_error_message(err));
        }
    }

    path_free(path);
}

void view_image_viewer_display (menu_t *menu, surface_t *display) {
    process(menu);

    draw(menu, display);

    if (menu->next_mode != MENU_MODE_IMAGE_VIEWER) {
        deinit(menu);
    }
}
