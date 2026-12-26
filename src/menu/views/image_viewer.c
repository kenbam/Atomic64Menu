#include <stdlib.h>
#include "../fonts.h"
#include "../look.h"
#include "../sound.h"
#include "../ui_components/constants.h"

#include "../look.h"
#include "../native_image.h"
#include "../png_decoder.h"
#include "utils/fs.h"
#include "views.h"

#define IMAGE_NATIVE_SIDECAR ".nimg"
#define HINT_MS     (4000)
#define HINT_Y      (VISIBLE_AREA_Y1 - 28)


static bool show_message;
static bool image_waiting;          // Until the decoder is done with a cover, or there is more memory
static bool image_loading;
static bool image_set_as_background;
static surface_t *image;
static surface_t spare;             // The kept background, for a picture that finds no other memory
static uint64_t hint_until_ms;      // 0 until the picture is shown


static char *convert_error_message (png_err_t err) {
    switch (err) {
        case PNG_ERR_OUT_OF_MEM: return "There is not enough memory to show this picture.\n\nMake it smaller.";
        case PNG_ERR_NO_FILE: return "This picture can't be opened.\n\nCopy it to the SD card again.";
        case PNG_ERR_READ: return "The SD card couldn't be read.\n\nOpen the picture again.";
        default: return "This picture can't be shown.\n\nUse a PNG of 640 x 480 or smaller.";
    }
}

/** Try again with the memory of the covers and the look. */
static void decoder_failed (menu_t *menu, png_err_t err) {
    if (err == PNG_ERR_OUT_OF_MEM && !look_has_made_room() && canvas_has_background()) {
        spare = canvas_borrow_background();
    }
    if (err == PNG_ERR_OUT_OF_MEM && look_make_room()) {
        image_waiting = true;
        return;
    }
    look_made_room();
    menu_show_error(menu, convert_error_message(err));
}

static void image_callback (png_err_t err, surface_t *decoded_image, void *callback_data) {
    menu_t *menu = (menu_t *) (callback_data);

    image_loading = false;
    image = decoded_image;

    if (err != PNG_OK) {
        decoder_failed(menu, err);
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
        } else {
            show_message = true;
        }
        sound_play_effect(SFX_ENTER);
    }
}

static void draw (menu_t *menu, surface_t *d) {
    if (!image) {
        canvas_begin(d);

        ui_components_background_draw();

        ui_components_loader_draw(image_loading ? png_decoder_get_progress() : 0.0f, "Loading...");
    } else {
        if (hint_until_ms == 0) {
            hint_until_ms = get_ticks_ms() + HINT_MS;
        }
        canvas_begin(d);
        canvas_fill(0, 0, d->width, d->height, RGBA32(0x00, 0x00, 0x00, 0xFF));

        uint16_t x = (d->width / 2) - (image->width / 2);
        uint16_t y = (d->height / 2) - (image->height / 2);

        canvas_image(image, x, y, NULL);

        if (show_message) {
            ui_components_messagebox_draw(
                "Use this picture as background?\n\n"
                "A: Use        B: Cancel"
            );
        } else if (get_ticks_ms() < hint_until_ms) {
            ui_components_box_draw(VISIBLE_AREA_X0, HINT_Y, VISIBLE_AREA_X1, HINT_Y + 28, RGBA32(0x00, 0x00, 0x00, 0xFF));
            if (look_is_active()) {
                look_draw_keys("A: Use as background  B: Back", VISIBLE_AREA_X0, HINT_Y + 4, VISIBLE_AREA_WIDTH, false);
            } else {
                canvas_line(STL_DEFAULT, ALIGN_CENTER, VISIBLE_AREA_X0, HINT_Y + 5, VISIBLE_AREA_WIDTH, "A: Use as background        B: Back", NULL);
            }
        }
    }

    canvas_show();
}

static void start_decoder (menu_t *menu) {
    if (png_decoder_is_busy()) {
        return;
    }
    image_waiting = false;
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
    png_err_t err = png_decoder_start_with(path_get(path), 640, 480, spare, image_callback, menu);
    spare = (surface_t) { 0 };
    path_free(path);
    if (err == PNG_OK) {
        image_loading = true;
    } else {
        decoder_failed(menu, err);
    }
}

static void deinit (menu_t *menu) {
    if (image_loading) {
        png_decoder_abort();
    }
    rspq_wait();
    surface_free(&spare);   // Only if the viewer closes before it tries again
    spare = (surface_t) { 0 };

    if (image) {
        if (image_set_as_background && view_background_picker_keep_own(menu, true)) {
            path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
            settings_set_string(&menu->settings.background_file, strip_fs_prefix(path_get(path)));
            settings_save(&menu->settings);     // First, so that they never name an older picture
            path_free(path);
            ui_components_background_replace_image(image);
        } else {
            rspq_wait(); // The last frame may still be drawing it
            if (look_has_made_room() && !canvas_has_background() && image->width == 640 && image->height == 480) {
                // Freed memory can only be allocated again for something smaller, because of the alignment.
                canvas_return_background(*image);
            } else {
                surface_free(image);
            }
            free(image);
        }
    }
    look_made_room();
}


void view_image_viewer_init (menu_t *menu) {
    show_message = false;
    image_loading = false;
    image_set_as_background = false;
    image = NULL;
    hint_until_ms = 0;

    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);

    image = native_image_load_sidecar_rgba16(path_get(path), IMAGE_NATIVE_SIDECAR, 640, 480);
    path_free(path);

    image_waiting = !image;
    if (image_waiting) {
        start_decoder(menu);
    }
}

void view_image_viewer_display (menu_t *menu, surface_t *display) {
    process(menu);
    if (image_waiting && menu->next_mode == MENU_MODE_IMAGE_VIEWER) {
        start_decoder(menu);
    }

    draw(menu, display);

    if (menu->next_mode != MENU_MODE_IMAGE_VIEWER) {
        deinit(menu);
    }
}
