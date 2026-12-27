/**
 * @file background_picker.c
 * @brief Choose a background picture: the menu shows the selected one behind the list
 * @ingroup menu
 */

#include <dir.h>
#include <stdlib.h>
#include <string.h>

#include "../look.h"
#include "../menu_paths.h"
#include "../own_background.h"
#include "../png_decoder.h"
#include "../sound.h"
#include "../ui_clock.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "views.h"

#define FOLDER          "/" MENU_DIR_BACKGROUNDS "/"
#define LOAD_TICKS      (6)     // The cursor rests on a name before its picture is read
#define PANEL_WIDTH     (216)
#define PANEL_X1        (VISIBLE_AREA_X0 + PANEL_WIDTH)
#define TEXT_X          (VISIBLE_AREA_X0 + 12)
#define LIST_Y          (VISIBLE_AREA_Y0 + 40)
#define ROW_HEIGHT      (19)
#define ROWS            (17)
#define HINT_Y          (LIST_Y + (ROWS * ROW_HEIGHT) + 12)

static const char *extensions[] = { "png", &OWN_BACKGROUND_EXTENSION[1], NULL };

static char **names = NULL;
static int count;
static bool waiting;            // For the last picture to be saved. Then the one before it is in the list, too
static bool has_own;            // The picture in use is not one of the files
static int selected;            // A row
static int shown;               // The row in the background, -1 while it is the old one
static uint32_t selected_at;
static bool decoding;
static bool take_when_shown;
static bool made_room;          // The picture before it is gone already
static const char *problem;     // Of the selected picture
static char *next_file;         // The one that is being saved

/** The files come after "None" and, if it is none of them, the picture in use. */
static int first_picture (void) {
    return has_own ? 2 : 1;
}

static int last_row (void) {
    return first_picture() + count - 1;
}

static bool is_own (int row) {
    return has_own && row == 1;
}

static bool is_kept (const char *name) {
    return strcmp(strrchr(name, '.'), OWN_BACKGROUND_EXTENSION) == 0;
}

/** The kept ones first. */
static int compare_names (const void *a, const void *b) {
    const char *first = *(char **)a, *second = *(char **)b;
    int order = is_kept(second) - is_kept(first);
    return order ? order : strcasecmp(first, second);
}

static path_t *get_path (menu_t *menu, const char *name) {
    path_t *path = path_init(menu->storage_prefix, MENU_DIR_BACKGROUNDS);
    if (path && name) {
        path_push(path, name);
    }
    return path;
}

static void read_names (menu_t *menu) {
    path_t *folder = get_path(menu, NULL);
    directory_create(path_get(folder));
    directory_t directory;
    directory_result_t result = directory_first(&directory, path_get(folder));
    for (; result == DIRECTORY_MORE; result = directory_next(&directory)) {
        if (directory.is_directory || directory.name[0] == '.' || !file_has_extensions((char *)directory.name, extensions)) {
            continue;
        }
        char **more = realloc(names, (count + 1) * sizeof(*names));
        if (!more) {
            break;
        }
        names = more;
        names[count] = strdup(directory.name);
        if (!names[count]) {
            break;
        }
        count++;
    }
    directory_close(&directory);
    path_free(folder);
    if (count > 1) {
        qsort(names, count, sizeof(*names), compare_names);
    }
}

/** What was there before is better than an empty screen. */
static void show_problem (const char *text) {
    problem = text;
    take_when_shown = false;
    if (!is_own(selected)) {
        ui_components_background_reload_cache();
    }
}

/** Try again after this frame, which is when a picture is freed. */
static void try_again (void) {
    shown = -1;
    selected_at = ui_clock_ticks();
}

static void picture_decoded (png_err_t err, surface_t *image, void *data) {
    decoding = false;
    if (err == PNG_OK) {
        ui_components_background_replace_image_temporary(image);
        return;
    }
    if (err == PNG_ERR_OUT_OF_MEM && !made_room) {
        ui_components_background_hide();
        made_room = true;
        try_again();
        return;
    }
    if (err == PNG_ERR_OUT_OF_MEM && look_make_room()) {
        try_again();
        return;
    }
    show_problem(err == PNG_ERR_OUT_OF_MEM ? (is_memory_expanded() ? "Not enough memory" : "Needs Expansion Pak")
        : err == PNG_ERR_READ ? "Can't be read"
        : "Not a PNG of 640x480");
}

/** Show the selected picture, once the cursor rests. */
static void load_picture (menu_t *menu) {
    if (selected == shown || ui_clock_ticks() - selected_at < LOAD_TICKS) {
        return;
    }
    if (selected > 0 && png_decoder_is_busy()) {
        return;     // With a cover
    }
    shown = selected;
    if (selected == 0) {
        ui_components_background_hide();
        return;
    }
    if (is_own(selected)) {
        ui_components_background_reload_cache();
        if (menu->safe_start && !ui_components_background_is_main()) {
            problem = "Off in a safe start";
        }
        return;
    }
    if (!is_memory_expanded()) {
        ui_components_background_hide();    // There is no room for two
    }
    path_t *path = get_path(menu, names[selected - first_picture()]);
    bool loads = ui_components_background_load_temporary_cached(path_get(path));
    if (!loads && is_kept(path_get(path)) && !made_room) {
        ui_components_background_hide();
        made_room = true;
        try_again();
    } else if (!loads && is_kept(path_get(path))) {
        show_problem(is_memory_expanded() ? "Can't be read" : "Needs Expansion Pak");
    } else if (!loads) {
        png_err_t err = png_decoder_start(path_get(path), DISPLAY_WIDTH, DISPLAY_HEIGHT, picture_decoded, NULL);
        decoding = err == PNG_OK;
        if (!decoding) {
            picture_decoded(err, NULL, NULL);
        }
    }
    path_free(path);
}

static void stop_loading (void) {
    if (decoding) {
        png_decoder_abort();
        decoding = false;
    }
}

/** Whether the one in use is a copy of a picture that is still there. */
static bool is_copy (menu_t *menu, bool in_any_folder) {
    // Older menus saved only the name, without the folder.
    const char *file = menu->settings.background_file;
    if (file[0] == '/' && (in_any_folder || strncmp(file, FOLDER, strlen(FOLDER)) == 0)) {
        path_t *path = path_init(menu->storage_prefix, (char *)file);
        bool exists = file_exists(path_get(path));
        path_free(path);
        return exists;
    }
    return false;
}

static bool save_name (void *arg, bool is_new) {
    menu_t *menu = arg;
    settings_set_string(&menu->settings.background_file, is_new && next_file ? next_file : "");
    return settings_save(&menu->settings);
}

void view_background_picker_use (menu_t *menu, const char *file, bool in_any_folder) {
    ui_components_background_finish_save();
    free(next_file);
    next_file = strdup(file);
    ui_components_background_keep(!is_copy(menu, in_any_folder), save_name, menu);
}

const char *view_background_picker_get_file (menu_t *menu) {
    return ui_components_background_is_saving() && next_file ? next_file : menu->settings.background_file;
}

bool view_background_picker_keep_own (menu_t *menu) {
    ui_components_background_finish_save();
    bool kept = is_copy(menu, false) || ui_components_background_move_to_pictures();
    if (!kept) {
        menu_show_error(menu, "Your background picture couldn't be kept, so it is still in use.\n\nCheck the SD card and try again.");
    }
    return kept;
}

static void take (menu_t *menu) {
    menu->next_mode = MENU_MODE_SETTINGS_EDITOR;
    if (is_own(selected)) {
        return;     // It was never replaced
    }
    if (selected > 0) {
        char file[sizeof(FOLDER) + 256];
        snprintf(file, sizeof(file), FOLDER "%s", names[selected - first_picture()]);
        view_background_picker_use(menu, file, false);
        return;
    }
    if (!view_background_picker_keep_own(menu)) {
        ui_components_background_reload_cache();
        return;
    }
    settings_set_string(&menu->settings.background_file, "");
    settings_save(&menu->settings);     // First, so that they never name an older picture
    ui_components_background_remove();
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        stop_loading();
        if (!waiting) {
            ui_components_background_reload_cache();
        }
        menu->next_mode = MENU_MODE_SETTINGS_EDITOR;
        sound_play_effect(SFX_EXIT);
    } else if (waiting) {
        return;
    } else if (menu->actions.enter && !problem) {
        take_when_shown = true;
        selected_at = ui_clock_ticks() - LOAD_TICKS;
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.go_up || menu->actions.go_down) {
        int step = menu->actions.go_fast ? 5 : 1;
        int next = selected + (menu->actions.go_down ? step : -step);
        // Only a new press goes from one end to the other.
        if (next < 0 || next > last_row()) {
            bool wraps = !menu->actions.go_fast && !menu->actions.repeated;
            next = (next < 0) == wraps ? last_row() : 0;
        }
        if (next != selected) {
            stop_loading();
            selected = next;
            selected_at = ui_clock_ticks();
            shown = -1;
            problem = NULL;
            made_room = false;
            take_when_shown = false;
            sound_play_effect(SFX_CURSOR);
        }
    }
}

static void draw (surface_t *d) {
    canvas_begin(d);
    ui_components_background_draw();

    canvas_fill(VISIBLE_AREA_X0, VISIBLE_AREA_Y0, PANEL_X1, VISIBLE_AREA_Y1, RGBA32(0x00, 0x00, 0x00, 0xC0));
    canvas_line(STL_YELLOW, ALIGN_LEFT, TEXT_X, VISIBLE_AREA_Y0 + 10, PANEL_WIDTH - 24, "Background picture", NULL);

    int first = selected - (ROWS / 2);
    int rows = last_row() + 1;
    first = first > rows - ROWS ? rows - ROWS : first;
    first = first < 0 ? 0 : first;
    for (int i = first; !waiting && i < rows && i < first + ROWS; i++) {
        int y = LIST_Y + ((i - first) * ROW_HEIGHT);
        if (i == selected) {
            ui_components_selected_row_draw(VISIBLE_AREA_X0 + 4, y, PANEL_X1 - 12, y + ROW_HEIGHT);
        }
        char name[32];
        if (i < first_picture()) {
            snprintf(name, sizeof(name), i == 0 ? "None" : count > 0 && is_kept(names[0]) ? "Your own, in use" : "Your own");
        } else {
            const char *file = names[i - first_picture()];
            snprintf(name, sizeof(name), "%.*s", (int)(strrchr(file, '.') - file), file);
        }
        canvas_line(i == selected ? ui_components_selected_row_style(STL_DEFAULT) : STL_DEFAULT, ALIGN_LEFT, TEXT_X, y, PANEL_WIDTH - 28, name, NULL);
    }
    if (rows > ROWS) {
        ui_components_scrollbar_draw(PANEL_X1 - 8, LIST_Y, 4, ROWS * ROW_HEIGHT, selected, rows, ROWS);
    }

    bool loading = selected != shown || decoding || ui_components_background_is_busy();
    if (count == 0 && !waiting) {
        canvas_line(STL_GRAY, ALIGN_LEFT, TEXT_X, LIST_Y + (2 * ROW_HEIGHT), PANEL_WIDTH - 24, "Copy PNG pictures", NULL);
        canvas_line(STL_GRAY, ALIGN_LEFT, TEXT_X, LIST_Y + (3 * ROW_HEIGHT), PANEL_WIDTH - 24, "of 640x480 to", NULL);
        canvas_line(STL_GRAY, ALIGN_LEFT, TEXT_X, LIST_Y + (4 * ROW_HEIGHT), PANEL_WIDTH - 24, FOLDER, NULL);
    }
    canvas_line(problem ? STL_ORANGE : STL_GRAY, ALIGN_LEFT, TEXT_X, HINT_Y, PANEL_WIDTH - 20,
        problem ? problem : loading ? "Loading..." : "", NULL);
    canvas_line(STL_DEFAULT, ALIGN_LEFT, TEXT_X, HINT_Y + ROW_HEIGHT, PANEL_WIDTH - 24, problem || waiting ? "B: Cancel" : "A: Use | B: Cancel", NULL);

    canvas_show();
}

static void make_list (menu_t *menu) {
    read_names(menu);
    has_own = ui_components_background_exists();
    const char *file = menu->settings.background_file;
    bool in_folder = strncmp(file, FOLDER, strlen(FOLDER)) == 0;
    for (int i = 0; has_own && in_folder && i < count; i++) {
        if (strcmp(names[i], file + strlen(FOLDER)) == 0) {
            has_own = false;
            selected = i + 1;
        }
    }
    if (has_own) {
        selected = 1;
    }
    if (menu->safe_start && !ui_components_background_is_main()) {
        selected = 0;       // The picture in use could be what stops the menu
    }
    bool is_shown = selected == 0 ? !ui_components_background_has_image() : ui_components_background_is_main();
    shown = is_shown ? selected : -1;
}

void view_background_picker_init (menu_t *menu) {
    count = 0;
    selected = 0;
    shown = 0;
    has_own = false;
    canvas_lend_to_pictures(true);
    decoding = false;
    take_when_shown = false;
    made_room = false;
    problem = NULL;
    waiting = ui_components_background_is_saving();
    if (!waiting) {
        make_list(menu);
    }
}

void view_background_picker_display (menu_t *menu, surface_t *display) {
    if (waiting && !ui_components_background_is_saving()) {
        waiting = false;
        make_list(menu);
    }
    process(menu);
    if (!waiting && menu->next_mode == MENU_MODE_BACKGROUND_PICKER) {
        load_picture(menu);
        bool is_lost = is_own(selected) && !ui_components_background_is_busy() && !ui_components_background_has_image();
        if (selected > 0 && selected == shown && !problem && (is_lost || ui_components_background_load_failed())) {
            show_problem(is_memory_expanded() ? "Can't be read" : "Needs Expansion Pak");
        }
        if (take_when_shown && selected == shown && !decoding && !ui_components_background_is_busy()) {
            take(menu);
        }
    }
    draw(display);
}

void view_background_picker_deinit (menu_t *menu) {
    stop_loading();
    canvas_lend_to_pictures(false);
    for (int i = 0; i < count; i++) {
        free(names[i]);
    }
    free(names);
    names = NULL;
    look_made_room();
}
