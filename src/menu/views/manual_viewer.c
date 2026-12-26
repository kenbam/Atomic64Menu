#include <libdragon.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <math.h>

#include "views.h"
#include "utils/fs.h"
#include "utils/ini_file.h"
#include "utils/utils.h"
#include "../fonts.h"
#include "../look.h"
#include "../manual_pages.h"
#include "../native_image.h"
#include "../sound.h"
#include "../ui_components/constants.h"

#define MANUAL_PAGE_FILENAME_DIGITS     4
#define MANUAL_MAX_PAGE_WIDTH           1024
#define MANUAL_MAX_PAGE_HEIGHT          1024
#define MANUAL_DEFAULT_MAX_ZOOM         3
#define MANUAL_PAN_STEP_PIXELS          24.0f
#define MANUAL_PAN_STEP_FAST_PIXELS     64.0f
#define MANUAL_MAX_BLIT_COORD           1023
#define MANUAL_NATIVE_SIDECAR           ".nimg"
#define MANUAL_TMEM_BYTES               4096
#define MANUAL_HINTS_MS                 3000
#define MANUAL_LOADER_AFTER_MS          300     // Most pages are there sooner
#define MANUAL_FREE_MEMORY_MIN          (512 * 1024)
#define MANUAL_FREE_MEMORY_LOW          (64 * 1024)     // For the page one wants to see
#define MANUAL_HINTS_Y                  (LAYOUT_ACTIONS_SEPARATOR_Y + 6)

static int manual_align_up (int value, int alignment) {
    if (alignment <= 1) {
        return value;
    }
    return ((value + alignment - 1) / alignment) * alignment;
}

static uint64_t hints_until_ms;     // They cover a part of the page

/** The page that is being read, or was read ahead. There is one if `image` is set, and it is complete once `file` is NULL. */
static struct {
    image_bands_t *image;
    FILE *file;
    async_file_t async;
    bool reading;           // The next part is on its way
    int bands_done;
    int page;
    bool zoomed;            // For a higher zoom level, even if there is no larger picture of this page
    uint64_t started_ms;
} load;

static int unreadable_page;     // Not worth reading ahead again

static void show_hints (void) {
    hints_until_ms = get_ticks_ms() + MANUAL_HINTS_MS;
}

static void manual_reset_pan (menu_t *menu) {
    menu->manual.pan_x = 0.0f;
    menu->manual.pan_y = 0.0f;
}

static void free_image (image_bands_t **image) {
    image_bands_free(*image);
    *image = NULL;
}

static void manual_free_current_image (menu_t *menu) {
    if (menu->manual.image) {
        rspq_wait(); // The last frame may still be drawing it
        free_image(&menu->manual.image);
    }
    menu->manual.loaded_page = -1;
}

static void load_close_file (void) {
    if (load.file) {
        async_file_cancel(&load.async);
        fclose(load.file);
        load.file = NULL;
    }
}

static void load_drop (void) {
    load_close_file();
    free_image(&load.image);
}

static void manual_deinit (menu_t *menu) {
    load_drop();
    manual_free_current_image(menu);
    if (menu->manual.pages_directory) {
        path_free(menu->manual.pages_directory);
        menu->manual.pages_directory = NULL;
    }
    if (menu->manual.zoom_pages_directory) {
        path_free(menu->manual.zoom_pages_directory);
        menu->manual.zoom_pages_directory = NULL;
    }
    if (menu->manual.directory) {
        path_free(menu->manual.directory);
        menu->manual.directory = NULL;
    }
    menu->manual.page_count = 0;
    menu->manual.current_page = 0;
    menu->manual.zoom_level = 1;
    menu->manual.max_zoom_level = 1;
    menu->manual.has_zoom_pages = false;
    menu->manual.title[0] = '\0';
    manual_reset_pan(menu);
    look_made_room();
}

static bool manual_should_use_zoom_asset (menu_t *menu) {
    return menu->manual.has_zoom_pages && (menu->manual.zoom_level > 1);
}

static int next_page_to_read (menu_t *menu) {
    if (menu->manual.page_count <= 1) {
        return -1;
    }
    if (menu->manual.current_page + 1 < menu->manual.page_count) {
        return menu->manual.current_page + 1;
    }
    if (menu->manual.current_page - 1 >= 0) {
        return menu->manual.current_page - 1;
    }
    return -1;
}

static bool manual_get_logical_page_dimensions (menu_t *menu, int *width, int *height) {
    if (menu->manual.image) {
        if (width) {
            *width = menu->manual.image->width;
        }
        if (height) {
            *height = menu->manual.image->height;
        }
        return true;
    }

    return false;
}

static float manual_get_base_scale_for_size (int page_width, int page_height) {
    if (page_width <= 0 || page_height <= 0) {
        return 1.0f;
    }

    float base_scale = fminf((float)display_get_width() / (float)page_width,
                             (float)display_get_height() / (float)page_height);
    if (base_scale <= 0.0f) {
        return 1.0f;
    }
    return base_scale;
}

/** Returns false if the page can't be read. native_image_get_last_error() knows why. */
static bool open_page (path_t *directory, int page, int keep_free) {
    char name[32];
    path_t *path = path_clone(directory);
    if (!path) {
        return false;
    }
    snprintf(name, sizeof(name), "%0*d.png" MANUAL_NATIVE_SIDECAR, MANUAL_PAGE_FILENAME_DIGITS, page + 1);
    path_push(path, name);
    int width, height;
    load.file = native_image_open_header(path_get(path), MANUAL_MAX_PAGE_WIDTH, MANUAL_MAX_PAGE_HEIGHT, &width, &height, &load.async);
    path_free(path);
    if (!load.file) {
        return false;
    }
    load.image = image_bands_alloc(width, height, keep_free);
    if (!load.image) {
        load_close_file();
        native_image_set_last_error(NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED);
    }
    return load.image != NULL;
}

/** Fails if less memory than `keep_free` would be left. */
static bool load_start (menu_t *menu, int page, bool zoomed, int keep_free) {
    load_drop();
    load.reading = false;
    load.bands_done = 0;
    load.page = page;
    load.zoomed = zoomed;
    load.started_ms = get_ticks_ms();
    if (zoomed) {
        if (open_page(menu->manual.zoom_pages_directory, page, keep_free)) {
            return true;
        }
        if (native_image_get_last_error() != NATIVE_IMAGE_ERR_OPEN_FAILED) {
            return false;
        }
    }
    return open_page(menu->manual.pages_directory, page, keep_free);
}

/** Returns false after a read error. */
static bool load_poll (void) {
    if (!load.file) {
        return true;
    }
    const surface_t *band = &load.image->bands[load.bands_done];
    size_t offset = NATIVE_IMAGE_HEADER_SIZE + ((size_t)load.bands_done * load.image->band_height * band->stride);

    load.reading = load.reading || async_file_read(&load.async, offset, band->buffer, band->height * band->stride);
    background_read_state_t state = load.reading ? async_file_poll(&load.async) : BACKGROUND_READ_RUNNING;
    if (state == BACKGROUND_READ_RUNNING) {
        return true;
    }
    load.reading = false;
    load.bands_done++;
    if (state != BACKGROUND_READ_DONE) {
        load_drop();
        return false;
    }
    if (load.bands_done == load.image->count) {
        load_close_file();
    }
    return true;
}

static void show_loaded_page (menu_t *menu) {
    manual_free_current_image(menu);
    menu->manual.image = load.image;
    menu->manual.loaded_page = load.page;
    menu->manual.loaded_zoomed = load.zoomed;
    menu->manual.load_count++;
    load.image = NULL;
}

static bool is_shown (menu_t *menu) {
    return menu->manual.loaded_page == menu->manual.current_page && menu->manual.loaded_zoomed == manual_should_use_zoom_asset(menu);
}

static bool has_no_memory (void) {
    return native_image_get_last_error() == NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED;
}

static bool start_current_page (menu_t *menu) {
    int page = menu->manual.current_page;
    bool zoomed = manual_should_use_zoom_asset(menu);
    if (load.image && load.page == page && load.zoomed == zoomed) {
        return true;
    }

    bool started = load_start(menu, page, zoomed, MANUAL_FREE_MEMORY_MIN);
    if (!started && has_no_memory()) {
        manual_free_current_image(menu);
        do {
            started = load_start(menu, page, zoomed, MANUAL_FREE_MEMORY_LOW);
        } while (!started && has_no_memory() && look_make_room());
    }
    if (!started) {
        switch (native_image_get_last_error()) {
            case NATIVE_IMAGE_ERR_OPEN_FAILED:
                menu_show_error(menu, "This page of the manual is missing.\n\nCopy the manual to the SD card again.");
                break;
            case NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED:
                menu_show_error(menu, is_memory_expanded() ? "This page of the manual is too large.\n\nMake the manual again with smaller pages." : "This manual needs an Expansion Pak.");
                break;
            default:
                menu_show_error(menu, "This page of the manual can't be read.\n\nCopy the manual to the SD card again.");
                break;
        }
    }
    return started;
}

static void read_ahead (menu_t *menu) {
    int page = next_page_to_read(menu);
    if (load.image || !is_memory_expanded() || menu->manual.zoom_level > 1 || page < 0 || page == unreadable_page) {
        return;
    }
    if (!load_start(menu, page, false, MANUAL_FREE_MEMORY_MIN)) {
        load_drop();
        unreadable_page = page;
    }
}

/** The old page stays until the new one is complete. */
static void update_page (menu_t *menu) {
    bool shown = is_shown(menu);
    if (shown) {
        read_ahead(menu);
    } else if (!start_current_page(menu)) {
        return;
    }

    int page = load.page;
    if (!load_poll()) {
        unreadable_page = page;
        if (!shown) {
            menu_show_error(menu, "This page of the manual can't be read.\n\nCopy the manual to the SD card again.");
        }
        return;
    }
    if (!shown && !load.file) {
        show_loaded_page(menu);
    }
}

static void manual_clamp_pan (menu_t *menu) {
    int page_width = 0;
    int page_height = 0;
    if (!manual_get_logical_page_dimensions(menu, &page_width, &page_height)) {
        manual_reset_pan(menu);
        return;
    }

    float total_scale = manual_get_base_scale_for_size(page_width, page_height) * (float)menu->manual.zoom_level;
    if (total_scale <= 0.0f) {
        manual_reset_pan(menu);
        return;
    }

    float src_w = (float)display_get_width() / total_scale;
    float src_h = (float)display_get_height() / total_scale;

    if (src_w >= page_width) {
        menu->manual.pan_x = 0.0f;
    } else {
        float max_x = (float)page_width - src_w;
        if (menu->manual.pan_x < 0.0f) {
            menu->manual.pan_x = 0.0f;
        } else if (menu->manual.pan_x > max_x) {
            menu->manual.pan_x = max_x;
        }
    }

    if (src_h >= page_height) {
        menu->manual.pan_y = 0.0f;
    } else {
        float max_y = (float)page_height - src_h;
        if (menu->manual.pan_y < 0.0f) {
            menu->manual.pan_y = 0.0f;
        } else if (menu->manual.pan_y > max_y) {
            menu->manual.pan_y = max_y;
        }
    }
}

static void manual_change_page (menu_t *menu, int delta) {
    if (menu->manual.page_count <= 0) {
        return;
    }

    int next_page = menu->manual.current_page + delta;
    if (next_page < 0) {
        next_page = 0;
    } else if (next_page >= menu->manual.page_count) {
        next_page = menu->manual.page_count - 1;
    }

    if (next_page == menu->manual.current_page) {
        return;
    }

    hints_until_ms = 0;     // Start shows them again
    menu->manual.current_page = next_page;
    manual_reset_pan(menu);
    if (menu->manual.zoom_level > 1) {
        menu->manual.zoom_level = 1;
    }
    sound_play_effect(SFX_CURSOR);
}

static void manual_set_zoom_level (menu_t *menu, int zoom_level) {
    if (zoom_level < 1) {
        zoom_level = 1;
    }
    if (zoom_level > menu->manual.max_zoom_level) {
        zoom_level = menu->manual.max_zoom_level;
    }
    if (zoom_level == menu->manual.zoom_level) {
        return;
    }

    show_hints();
    menu->manual.zoom_level = zoom_level;
    manual_clamp_pan(menu);

    sound_play_effect(SFX_SETTING);
}

static void manual_pan (menu_t *menu, float dx, float dy) {
    if (menu->manual.zoom_level <= 1) {
        return;
    }
    if (!menu->manual.image) {
        return;
    }

    menu->manual.pan_x += dx;
    menu->manual.pan_y += dy;
    manual_clamp_pan(menu);
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        manual_pages_set(path_get(menu->manual.directory), menu->manual.current_page);
        menu->next_mode = menu->manual.return_mode;
        return;
    }

    if (menu->actions.settings) {
        if (get_ticks_ms() < hints_until_ms) {
            hints_until_ms = 0;
        } else {
            show_hints();
        }
        sound_play_effect(SFX_SETTING);
        return;
    }

    if (menu->actions.options) {
        manual_set_zoom_level(menu, menu->manual.zoom_level + 1);
        return;
    }

    if (menu->actions.lz_context) {
        manual_set_zoom_level(menu, menu->manual.zoom_level - 1);
        return;
    }

    if (menu->actions.enter) {
        manual_change_page(menu, 1);
        return;
    }

    if (menu->actions.go_fast) {
        if (menu->actions.go_right) {
            manual_change_page(menu, 1);
            return;
        }
        if (menu->actions.go_left) {
            manual_change_page(menu, -1);
            return;
        }
        if (menu->actions.go_down) {
            manual_change_page(menu, 5);
            return;
        }
        if (menu->actions.go_up) {
            manual_change_page(menu, -5);
            return;
        }
    }

    if (menu->manual.zoom_level > 1) {
        float step = menu->actions.go_fast ? MANUAL_PAN_STEP_FAST_PIXELS : MANUAL_PAN_STEP_PIXELS;
        if (menu->actions.go_left) {
            manual_pan(menu, -step, 0.0f);
        } else if (menu->actions.go_right) {
            manual_pan(menu, step, 0.0f);
        } else if (menu->actions.go_up) {
            manual_pan(menu, 0.0f, -step);
        } else if (menu->actions.go_down) {
            manual_pan(menu, 0.0f, step);
        }
    } else {
        if (menu->actions.go_right) {
            manual_change_page(menu, 1);
        } else if (menu->actions.go_left) {
            manual_change_page(menu, -1);
        }
    }
}

static void draw_region (const image_bands_t *image, float draw_x, float draw_y, int src_x, int src_y, int src_width, int src_height, float total_scale) {
    if (!image || src_width <= 0 || src_height <= 0) {
        return;
    }

    if (src_x >= MANUAL_MAX_BLIT_COORD) {
        src_x = MANUAL_MAX_BLIT_COORD - 1;
    }
    if (src_y >= MANUAL_MAX_BLIT_COORD) {
        src_y = MANUAL_MAX_BLIT_COORD - 1;
    }
    if (src_x >= image->width) {
        src_x = image->width - 1;
    }
    if (src_y >= image->height) {
        src_y = image->height - 1;
    }
    if (src_width > (MANUAL_MAX_BLIT_COORD - src_x)) {
        src_width = MANUAL_MAX_BLIT_COORD - src_x;
    }
    if (src_height > (MANUAL_MAX_BLIT_COORD - src_y)) {
        src_height = MANUAL_MAX_BLIT_COORD - src_y;
    }
    if (src_width > (image->width - src_x)) {
        src_width = image->width - src_x;
    }
    if (src_height > (image->height - src_y)) {
        src_height = image->height - src_y;
    }
    if (src_width < 1) {
        src_width = 1;
    }
    if (src_height < 1) {
        src_height = 1;
    }

    int bytes_per_pixel = 2;
    int line_bytes = manual_align_up(src_width * bytes_per_pixel, 8);
    int max_strip_rows = MANUAL_TMEM_BYTES / line_bytes;
    if (max_strip_rows < 1) {
        max_strip_rows = 1;
    }

    int strip_y = src_y;
    int remaining_height = src_height;
    while (remaining_height > 0) {
        int strip_height = remaining_height;
        if (strip_height > max_strip_rows) {
            strip_height = max_strip_rows;
        }
        const surface_t *band = &image->bands[strip_y / image->band_height];
        int line = strip_y % image->band_height;
        strip_height = MIN(strip_height, image->band_height - line);

        rdpq_tex_upload_sub(
            TILE0,
            band,
            NULL,
            src_x,
            line,
            src_x + src_width,
            line + strip_height
        );
        rdpq_texture_rectangle_scaled(
            TILE0,
            draw_x,
            draw_y + ((float)(strip_y - src_y) * total_scale),
            draw_x + ((float)src_width * total_scale),
            draw_y + ((float)((strip_y - src_y) + strip_height) * total_scale),
            src_x,
            line,
            src_x + src_width,
            line + strip_height
        );

        strip_y += strip_height;
        remaining_height -= strip_height;
    }
}

typedef struct {
    const image_bands_t *image;
    int load_count;         // Another page can use the same memory
    float x, y, scale;
    int src_x, src_y, src_width, src_height;
} page_t;

static void draw_page (const void *arg, const area_t *part) {
    page_t it = *(const page_t *)arg;
    // Copy mode can't scale, and it hangs the RDP when the scissor cuts off the left side.
    if (it.scale == 1.0f && part->x0 <= (int)it.x) {
        rdpq_set_mode_copy(false);
    } else {
        rdpq_set_mode_standard();
        if (it.scale != 1.0f) {
            rdpq_mode_filter(FILTER_BILINEAR);
        }
    }
    draw_region(it.image, it.x, it.y, it.src_x, it.src_y, it.src_width, it.src_height, it.scale);
}

static void draw_full_page (menu_t *menu, surface_t *display) {
    if (!menu->manual.image) {
        return;
    }

    float base_scale = manual_get_base_scale_for_size(menu->manual.image->width, menu->manual.image->height);
    float total_scale = base_scale * (float)menu->manual.zoom_level;
    float src_w = fminf((float)menu->manual.image->width, (float)display->width / total_scale);
    float src_h = fminf((float)menu->manual.image->height, (float)display->height / total_scale);

    manual_clamp_pan(menu);

    int src_x = (int)menu->manual.pan_x;
    int src_y = (int)menu->manual.pan_y;
    int src_width = (int)src_w;
    int src_height = (int)src_h;
    if (src_width <= 0) {
        src_width = menu->manual.image->width;
    }
    if (src_height <= 0) {
        src_height = menu->manual.image->height;
    }

    float draw_w = (float)src_width * total_scale;
    float draw_h = (float)src_height * total_scale;
    float draw_x = ((float)display->width - draw_w) * 0.5f;
    float draw_y = ((float)display->height - draw_h) * 0.5f;

    page_t page = {
        .image = menu->manual.image,
        .load_count = menu->manual.load_count,
        .x = draw_x, .y = draw_y, .scale = total_scale,
        .src_x = src_x, .src_y = src_y, .src_width = src_width, .src_height = src_height,
    };
    canvas_custom((area_t) { 0, 0, display->width, display->height }, draw_page, &page, sizeof(page));
}

static void draw (menu_t *menu, surface_t *display) {
    canvas_begin(display);

    ui_components_background_draw();

    if (menu->manual.image) {
        draw_full_page(menu, display);
    } else if (load.file && get_ticks_ms() - load.started_ms > MANUAL_LOADER_AFTER_MS) {
        ui_components_loader_draw((float)load.bands_done / load.image->count, "Loading...");
    }

    if (get_ticks_ms() < hints_until_ms) {
        ui_components_box_draw(VISIBLE_AREA_X0, MANUAL_HINTS_Y, VISIBLE_AREA_X1, VISIBLE_AREA_Y1, RGBA32(0x00, 0x00, 0x00, 0xFF));
        ui_components_actions_bar_text_draw(
            STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
            "Page %d of %d\n"
            "B: Back",
            (int)menu->manual.current_page + 1, (int)menu->manual.page_count
        );
        bool zoomed = menu->manual.zoom_level > 1;
        bool can_zoom = menu->manual.zoom_level < menu->manual.max_zoom_level;
        ui_components_actions_bar_text_draw(
            STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
            "%s\n%s%s",
            zoomed ? "Stick: Move   A: Next page" : "◀ ▶: Page",
            zoomed ? "L: Smaller" : "",
            can_zoom ? (zoomed ? "   R: Larger" : "R: Larger") : ""
        );
    }

    canvas_show();
}

static bool manual_open (menu_t *menu) {
    show_hints();
    menu->manual.image = NULL;
    menu->manual.loaded_page = -1;
    unreadable_page = -1;
    menu->manual.has_zoom_pages = false;
    menu->manual.max_zoom_level = MANUAL_DEFAULT_MAX_ZOOM;
    menu->manual.zoom_level = 1;
    manual_reset_pan(menu);

    if (!menu->manual.directory) {
        menu_show_error(menu, "The manual on the SD card is incomplete.\n\nCopy it to the SD card again.");
        return false;
    }

    path_t *manifest_path = path_clone(menu->manual.directory);
    path_push(manifest_path, "manifest.ini");
    mini_t *ini = ini_load(path_get(manifest_path));
    path_free(manifest_path);
    if (!ini) {
        menu_show_error(menu, "The manual on the SD card is incomplete.\n\nCopy it to the SD card again.");
        return false;
    }

    char pages_dir_name[64];
    char zoom_dir_name[64];

    menu->manual.page_count = mini_get_int(ini, "manual", "page_count", 0);
    menu->manual.current_page = mini_get_int(ini, "manual", "start_page", 1) - 1;
    menu->manual.current_page = manual_pages_get(path_get(menu->manual.directory), menu->manual.current_page);
    menu->manual.max_zoom_level = mini_get_int(ini, "manual", "max_zoom", MANUAL_DEFAULT_MAX_ZOOM);
    snprintf(menu->manual.title, sizeof(menu->manual.title), "%s", mini_get_string(ini, "manual", "title", "Manual"));
    snprintf(pages_dir_name, sizeof(pages_dir_name), "%s", mini_get_string(ini, "manual", "pages_dir", "pages"));
    snprintf(zoom_dir_name, sizeof(zoom_dir_name), "%s", mini_get_string(ini, "manual", "zoom_dir", "zoom"));

    mini_free(ini);

    if (menu->manual.page_count <= 0) {
        menu_show_error(menu, "The manual on the SD card is incomplete.\n\nCopy it to the SD card again.");
        return false;
    }
    if (menu->manual.current_page < 0) {
        menu->manual.current_page = 0;
    }
    if (menu->manual.current_page >= menu->manual.page_count) {
        menu->manual.current_page = menu->manual.page_count - 1;
    }
    if (menu->manual.max_zoom_level < 1) {
        menu->manual.max_zoom_level = 1;
    }

    menu->manual.pages_directory = path_clone(menu->manual.directory);
    path_push(menu->manual.pages_directory, (char *)pages_dir_name);
    if (!directory_exists(path_get(menu->manual.pages_directory))) {
        menu_show_error(menu, "The manual on the SD card is incomplete.\n\nCopy it to the SD card again.");
        return false;
    }

    menu->manual.zoom_pages_directory = path_clone(menu->manual.directory);
    path_push(menu->manual.zoom_pages_directory, (char *)zoom_dir_name);
    menu->manual.has_zoom_pages = directory_exists(path_get(menu->manual.zoom_pages_directory));

    if (!menu->manual.has_zoom_pages) {
        path_free(menu->manual.zoom_pages_directory);
        menu->manual.zoom_pages_directory = NULL;
        menu->manual.max_zoom_level = 2;
    } else if (strcmp(zoom_dir_name, pages_dir_name) == 0) {
        menu->manual.has_zoom_pages = false;    // Zoom into the page that is already loaded
    }

    return start_current_page(menu);
}

void view_manual_viewer_init (menu_t *menu) {
    // After an error the display function doesn't run, so clean up here.
    if (!manual_open(menu)) {
        manual_deinit(menu);
    }
}

void view_manual_viewer_display (menu_t *menu, surface_t *display) {
    process(menu);
    if (menu->next_mode == MENU_MODE_MANUAL_VIEWER) {
        update_page(menu);
    }
    draw(menu, display);

    if (menu->next_mode != MENU_MODE_MANUAL_VIEWER) {
        manual_deinit(menu);
    }
}
