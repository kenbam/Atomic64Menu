#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bookkeeping.h"
#include "../cart_load.h"
#include "../disk_info.h"
#include "../disk_library.h"
#include "../disk_match.h"
#include "../disk_pairs.h"
#include "../game_name.h"
#include "../game_viewer.h"
#include "../launch_record.h"
#include "../launch_scene.h"
#include "../library_index.h"
#include "../look.h"
#include "../player_start.h"
#include "../players.h"
#include "../playtime.h"
#include "../rom_info.h"
#include "../rom_metadata.h"
#include "../screensaver.h"
#include "../sound.h"
#include "../time_text.h"
#include "../ui_components/constants.h"
#include "boot/boot.h"
#include "flashcart/sector_cache.h"
#include "utils/fs.h"
#include "../virtual_pak.h"
#include "load_failure.h"
#include "pak_ui.h"
#include "views.h"

#define TITLE_HEIGHT    (54)
#define GAME_SHARE      (0.5f)      // Of the time to load a game and its disk

/** One of these per frame, some take many frames. */
typedef enum {
    STEP_FIND_DISK,     // Only when the disk is not where it was
    STEP_METADATA,
    STEP_CHECK,
    STEP_KNOWN_GAME,
    STEP_FIND_GAME,
    STEP_FIND_GAME_ANYWHERE,
    STEP_FIND_SET,
    STEP_READY,
} step_t;

static step_t step;
static bool start_requested;
static bool in_3d;
static menu_mode_t back_mode;
static bool is_favorite;
static char problem[256];               // What is missing, empty if the disk can start

static disk_info_t disk;
static char disk_title[ROM_METADATA_NAME_LENGTH];
static char disk_description[ROM_METADATA_SHORT_DESC_LENGTH];
static component_boxart_t *boxart;

static char needed_code[5];             // Game code of the cartridge game, empty if there is none
static char needed_title[64];
static path_t *game;                    // NULL until it is found
static bool has_other_game;

static path_t *set[DISK_SET_MAX - 1];   // The disks after this one
static int set_count;
static bool search_done;                // Everything on the card is known

static int button_selected;             // On the page of a look
static bool shows_text;                 // All about the disk, in place of that page
static component_rect_t art_area;       // On that page
static bool wants_box;                  // The 3D box, in the next frame

static bookkeeping_item_t *moved_item;  // History or favorite with the old path of the disk


static char *convert_disk_error_message (disk_err_t err) {
    switch (err) {
        case DISK_ERR_IO: return "This disk can't be read.\n\nCopy it to the SD card again.";
        case DISK_ERR_NO_FILE: return "This disk is no longer on the SD card.\n\nCopy it to the card to play it.";
        case DISK_ERR_INVALID: return "This disk is incomplete or damaged.\n\nCopy it to the SD card again.";
        default: return "This disk can't be read.\n\nCopy it to the SD card again.";
    }
}

/** The file name without its extension, to tell the versions of a game apart. */
static void copy_name (char *out, size_t size, const char *path) {
    snprintf(out, size, "%s", file_basename((char *)path));
    char *end = strrchr(out, '.');
    if (end && end != out) {
        *end = '\0';
    }
}

static const char *region_name (char code) {
    switch (code) {
        case 'J': return " (Japan)";
        case 'E': return " (USA)";
        default: return "";
    }
}

/** As in the list of the files. */
static void get_disk_name (const char *path, char *out, size_t size) {
    int in_library = library_index_find(path, 0);
    if (in_library >= 0) {
        snprintf(out, size, "%s", library_index_text(library_index_get(in_library)->title));
    } else {
        game_name_from_file(file_basename((char *)path), out, size);
    }
}

static void set_game (const char *path) {
    path_t *found = path ? path_create(path) : NULL;    // `path` may be the current one
    path_free(game);
    game = found;
}

/** Once the user has pressed A, smooth music is all that counts. */
static int waiting_budget (void) {
    return start_requested ? DISK_LIBRARY_HURRY_US : DISK_LIBRARY_WAITING_US;
}

static int find_favorite (menu_t *menu) {
    return bookkeeping_favorite_find(&menu->bookkeeping, menu->load.disk_path, "");
}

static void toggle_favorite (menu_t *menu) {
    int favorite = find_favorite(menu);
    if (favorite < 0) {
        bookkeeping_favorite_add(&menu->bookkeeping, menu->load.disk_path, game, BOOKKEEPING_TYPE_DISK);
    } else {
        bookkeeping_favorite_remove(&menu->bookkeeping, favorite);
    }
    is_favorite = favorite < 0;
}


static void load_metadata (menu_t *menu) {
    rom_info_t *info = disk.id[0] ? calloc(1, sizeof(rom_info_t)) : NULL;
    if (!info) {
        return;
    }
    memcpy(info->game_code, disk.id, sizeof(info->game_code));
    rom_metadata_load(menu->load.disk_path, info, false);
    if (info->metadata.name[0] && library_index_find(path_get(menu->load.disk_path), 0) < 0) {
        snprintf(disk_title, sizeof(disk_title), "%s", info->metadata.name);
    }
    snprintf(disk_description, sizeof(disk_description), "%s", info->metadata.short_desc);
    free(info);

    boxart = ui_components_boxart_init(menu->storage_prefix, 0, disk.id, NULL, IMAGE_BOXART_FRONT);
}

/** Check everything apart from the cartridge game. */
static void check_requirements (menu_t *menu) {
    switch (cart_load_64dd_check()) {
        case CART_LOAD_OK:
            break;
        case CART_LOAD_ERR_64DD_PRESENT:
            snprintf(problem, sizeof(problem), "A real 64DD is connected. Turn the N64 off and remove it to use disks from the SD card.");
            return;
        case CART_LOAD_ERR_EXP_PAK_NOT_FOUND:
            snprintf(problem, sizeof(problem), "64DD disks need an Expansion Pak. Turn the N64 off to insert one.");
            return;
        default:
            snprintf(problem, sizeof(problem), "This flashcart can't run 64DD disks.");
            return;
    }

    path_t *ipl_path = cart_load_find_64dd_ipl(menu->storage_prefix, disk.region);
    if (!ipl_path) {
        const disk_ipl_t *ipl = disk_match_ipl(disk.region);
        snprintf(problem, sizeof(problem),
            "The %s 64DD system file is missing.\nCopy it to the SD card:\n/menu/64ddipl/%s",
            ipl->name, ipl->file_name);
    }
    path_free(ipl_path);
}

static void after_game (void) {
    step = disk_match_has_set(&disk) ? STEP_FIND_SET : STEP_READY;
}

static void set_disk_path (bookkeeping_item_t *item, const char *path) {
    path_free(item->primary_path);
    item->primary_path = path_create(path);
}

static void find_disk (menu_t *menu) {
    if (!disk_library_poll(menu->storage_prefix, DISK_LIBRARY_WAITING_US)) {
        return;
    }
    const char *found = disk_library_find_moved_disk(path_get(menu->load.disk_path));
    if (!found && file_is_missing(path_get(menu->load.disk_path)) && (back_mode == MENU_MODE_HISTORY || back_mode == MENU_MODE_FAVORITE || back_mode == MENU_MODE_PLAYTIME)) {
        view_history_say_missing();
        menu->next_mode = back_mode;
        return;
    }
    if (!found) {
        char message[512];
        snprintf(message, sizeof(message), "This disk is no longer on the SD card:\n%s", strip_fs_prefix(path_get(menu->load.disk_path)));
        menu_show_error(menu, message);
        return;
    }

    int favorite = find_favorite(menu);
    if (favorite >= 0) {
        set_disk_path(&menu->bookkeeping.favorite_items[favorite], found);
    }
    if (moved_item) {
        set_disk_path(moved_item, found);
    }
    if (moved_item || favorite >= 0) {
        bookkeeping_save(&menu->bookkeeping);
    }
    path_free(menu->load.disk_path);
    menu->load.disk_path = path_create(found);
    get_disk_name(found, disk_title, sizeof(disk_title));
    disk_err_t err = disk_info_load_label(menu->load.disk_path, &disk);
    if (err != DISK_OK) {
        menu_show_error(menu, convert_disk_error_message(err));
        return;
    }
    step = STEP_METADATA;
}

/** The game may be known from the history, its own page, or the last time. */
static void find_known_game (menu_t *menu) {
    if (!disk_match_game_code(&disk, needed_code)) {
        after_game();
        return;
    }
    const char *title = disk_match_game_title(needed_code);
    snprintf(needed_title, sizeof(needed_title), "%s%s", title ? title : needed_code, region_name(needed_code[3]));

    if (!game) {
        set_game(disk_pairs_get_game(path_get(menu->load.disk_path)));
    }
    if (game && disk_library_game_fits(path_get(game), &disk)) {
        after_game();
        return;
    }
    set_game(NULL);
    step = STEP_FIND_GAME;
}

static void find_game (menu_t *menu) {
    if (disk_library_poll(menu->storage_prefix, waiting_budget()) || disk_library_has_perfect_game(&disk)) {
        set_game(disk_library_find_game(&disk));
        if (game) {
            after_game();
        } else {
            step = STEP_FIND_GAME_ANYWHERE;
        }
    }
}

static void find_game_anywhere (menu_t *menu) {
    if (!disk_library_poll_all_roms(menu->storage_prefix, &disk, waiting_budget())) {
        return;
    }
    set_game(disk_library_find_game(&disk));
    if (!game && !problem[0]) {
        snprintf(problem, sizeof(problem),
            "This disk needs the cartridge game %s. Copy that game to any folder on the SD card.",
            needed_title);
    }
    after_game();
}

static void clear_set (void) {
    for (int i = 0; i < set_count; i++) {
        path_free(set[i]);
    }
    set_count = 0;
}

static void update_set (menu_t *menu) {
    const char *paths[DISK_SET_MAX - 1];
    clear_set();
    set_count = disk_library_find_set(path_get(menu->load.disk_path), &disk, paths, DISK_SET_MAX - 1);
    for (int i = 0; i < set_count; i++) {
        set[i] = path_create(paths[i]);
    }
}

static void find_set (menu_t *menu) {
    search_done = disk_library_poll(menu->storage_prefix, waiting_budget());
    if (search_done || disk_library_likely_folders_done()) {
        update_set(menu);
        if (search_done || set_count > 0) {
            step = STEP_READY;
        }
    }
}

/** There may be another copy of the game, or a disk in an unusual folder. */
static void finish_search (menu_t *menu) {
    if (search_done || !(game || disk_match_has_set(&disk))) {
        return;
    }
    search_done = disk_library_poll(menu->storage_prefix, DISK_LIBRARY_BACKGROUND_US);
    has_other_game = game && disk_library_next_game(&disk, path_get(game)) != NULL;
    if (search_done && disk_match_has_set(&disk)) {
        update_set(menu);
    }
}

static void prepare (menu_t *menu) {
    switch (step) {
        case STEP_FIND_DISK:
            find_disk(menu);
            break;
        case STEP_METADATA:
            load_metadata(menu);
            step = STEP_CHECK;
            break;
        case STEP_CHECK:
            check_requirements(menu);
            step = STEP_KNOWN_GAME;
            break;
        case STEP_KNOWN_GAME:
            find_known_game(menu);
            break;
        case STEP_FIND_GAME:
            find_game(menu);
            break;
        case STEP_FIND_GAME_ANYWHERE:
            find_game_anywhere(menu);
            break;
        case STEP_FIND_SET:
            find_set(menu);
            break;
        case STEP_READY:
            finish_search(menu);
            break;
    }
}


/** What is missing needs more text than there is room for on the page of a look. */
static bool has_buttons (void) {
    return look_is_active() && !shows_text && !problem[0] && step != STEP_FIND_DISK;
}

static component_rect_t get_art_area (void) {
    if (has_buttons()) {
        return art_area;
    }
    if (!boxart || !boxart->image) {
        return (component_rect_t) { 0 };
    }
    int x, y, width, height;
    ui_components_boxart_get_area(boxart, &x, &y, &width, &height);
    return (component_rect_t) { x, y, width, height };
}

static game_model_t *create_model (menu_t *menu, bool with_scans) {
    return game_model_create_disk(menu, &disk, disk_title, disk_description, with_scans);
}

/** What is missing is said on the page, behind the viewer. */
static void request_start (void) {
    if (problem[0]) {
        sound_play_effect(SFX_ERROR);
        start_requested = false;
        game_viewer_close();
    } else {
        start_requested = true;
    }
}

/** Returns true if there was nothing else to do. */
static bool process_buttons (menu_t *menu) {
    if (shows_text) {
        if (menu->actions.back) {
            shows_text = false;
            sound_play_effect(SFX_EXIT);
        }
        return menu->actions.back;
    }
    if (!has_buttons()) {
        return false;
    }
    if (menu->actions.go_up || menu->actions.go_down) {
        if (button_selected != menu->actions.go_down) {
            button_selected = menu->actions.go_down;
            sound_play_effect(SFX_CURSOR);
        }
        return true;
    }
    if (menu->actions.enter && button_selected == 1) {
        shows_text = true;
        sound_play_effect(SFX_ENTER);
        return true;
    }
    return false;
}

static void process (menu_t *menu) {
    if (!load_failure_is_shown() && process_buttons(menu)) {
        return;
    }
    if (load_failure_is_shown()) {
        start_requested = load_failure_process(menu) == LOAD_FAILURE_RETRY;
        return;
    }
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = back_mode;
    } else if (step == STEP_FIND_DISK) {
        return;
    } else if (menu->actions.enter) {
        request_start();
    } else if (menu->actions.look && game_model_is_enabled(menu) && step > STEP_METADATA) {
        sound_play_effect(SFX_PICKUP);
        wants_box = true;
    } else if (menu->actions.lz_context && has_other_game) {
        const char *next = disk_library_next_game(&disk, path_get(game));
        if (next) {
            set_game(next);
            sound_play_effect(SFX_SETTING);
        }
    } else if (menu->actions.options) {
        toggle_favorite(menu);
        sound_play_effect(SFX_SETTING);
    }
}

static void append (char *text, size_t size, const char *format, ...) {
    size_t length = strlen(text);
    va_list args;
    va_start(args, format);
    vsnprintf(text + length, size - length, format, args);
    va_end(args);
}

static const char *get_waiting_text (void) {
    static char text[sizeof(needed_title) + 48];
    switch (step) {
        case STEP_FIND_GAME:
            snprintf(text, sizeof(text), "Looking for %s...", needed_title);
            return text;
        case STEP_FIND_GAME_ANYWHERE:
            snprintf(text, sizeof(text), "Looking for %s on the whole SD card...", needed_title);
            return text;
        case STEP_FIND_SET: return "Looking for the other disks...";
        default: return "Getting ready...";
    }
}

static void append_status (char *text, size_t size) {
    if (problem[0]) {
        append(text, size, "^%02X%s", STL_RED, problem);
    } else if (step == STEP_FIND_GAME || step == STEP_FIND_GAME_ANYWHERE) {
        append(text, size, "^%02X%s%s", STL_YELLOW, get_waiting_text(),
            start_requested ? "\nThe disk starts when it is found." : "");
    } else if (step == STEP_READY) {
        append(text, size, "^%02XReady to start", STL_GREEN);
    } else {
        append(text, size, "^%02X%s", STL_YELLOW, get_waiting_text());
    }
    append(text, size, "^%02X\n\n", STL_DEFAULT);
}

static const char *get_disk_kind (void) {
    return disk.region == DISK_REGION_JAPANESE ? "64DD disk for Japan" : disk.region == DISK_REGION_USA ? "64DD disk for the USA" : "64DD disk";
}

static void draw_buttons (menu_t *menu) {
    static const char *const buttons[] = { "Play", "About this disk" };
    const playtime_entry_t *played = playtime_get_if_cached(&menu->playtime, path_get(menu->load.disk_path));
    char total[40] = "", time[24];
    char player[PLAYER_NAME_LENGTH + 16] = "";
    if (players_shown_name()) {
        snprintf(player, sizeof(player), "Playing as %s", players_shown_name());
    }
    bool was_played = played && played->total_seconds > 0;
    if (was_played) {
        time_text_duration(played->total_seconds, time, sizeof(time));
        snprintf(total, sizeof(total), "Played %s", time);
    }
    art_area = look_draw_game(&(look_game_t) {
        .game = -1,
        .title = disk_title,
        .genre = "64DD",
        .played = total,
        .sessions = was_played ? NULL : "",
        .is_favorite = is_favorite,
        .chosen = step != STEP_READY ? get_waiting_text() : player[0] ? player : get_disk_kind(),
        .text = disk_description,
        .art = boxart ? boxart->image : NULL,
        .buttons = buttons,
        .button_count = 2,
        .button_selected = button_selected,
    });
    look_draw_actions("A: Choose|B: Back");
    look_draw_actions(is_favorite ? "R: Unfavorite" : "R: Favorite");
    if (game_model_is_enabled(menu)) {
        look_draw_actions("Z: Pick up");
    }
    if (has_other_game) {
        look_draw_actions("L: Other copy");
    }
}

static void draw_details (menu_t *menu) {
    char text[2048];
    char name[256];
    text[0] = '\0';

    append(text, sizeof(text), "^%02X%s", STL_GRAY,
        get_disk_kind());
    if (is_favorite) {
        append(text, sizeof(text), "%s^%02XFavorite", look_is_active() ? "\n" : "   ", STL_GREEN);
    }
    append(text, sizeof(text), "^%02X\n\n", STL_DEFAULT);

    append_status(text, sizeof(text));

    if (players_shown_name()) {
        append(text, sizeof(text), "^%02XPlaying as %s. All players share what is saved on the disk.^%02X\n\n", STL_YELLOW, players_shown_name(), STL_DEFAULT);
    }
    if (game) {
        copy_name(name, sizeof(name), path_get(game));
        append(text, sizeof(text), "Cartridge game:\n%s\n\n", name);
    }

    if (set_count > 0) {
        append(text, sizeof(text), "Disks:\n");
        for (int i = 0; i <= set_count; i++) {
            get_disk_name(path_get(i == 0 ? menu->load.disk_path : set[i - 1]), name, sizeof(name));
            append(text, sizeof(text), "%d. %s\n", i + 1, name);
        }
        append(text, sizeof(text), "^%02XTo change disks while playing, press the button on the cartridge to eject, and again to insert the next one.^%02X\n\n",
            STL_GRAY, STL_DEFAULT);
    }

    if (disk_description[0]) {
        append(text, sizeof(text), "%s\n\n", disk_description);
    }

    if (disk.disk_type != DISK_TYPE_6 && !problem[0]) {
        append(text, sizeof(text), "^%02XLet the game finish saving before you turn the N64 off.", STL_GRAY);
    }

    ui_region_t region = ui_components_content_region_get(false, TITLE_HEIGHT, 0);
    if (boxart) {
        region.width = BOXART_X - 12 - region.x;
    }
    ui_components_text_draw_in_region(&region, STL_DEFAULT, "%s", text);
}

static void draw_actions (const menu_t *menu) {
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "^%02XA: Start^%02X\n"
        "B: Back\n",
        problem[0] ? STL_GRAY : STL_DEFAULT, STL_DEFAULT
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "%s\n"
        "%sR: %s\n",
        has_other_game ? "L: Other copy of the game" : "",
        game_model_is_enabled(menu) ? "Z: Pick up | " : "",
        is_favorite ? "Remove from favorites" : "Add to favorites"
    );
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    if (has_buttons()) {
        look_begin_screen(LOOK_GAME);
        ui_components_background_draw();
        ui_components_layout_draw();
        draw_buttons(menu);
        if (load_failure_is_shown()) {
            load_failure_draw();
        }
        canvas_show();
        return;
    }
    ui_components_background_draw();
    ui_components_layout_draw();

    ui_components_title_draw(disk_title);

    if (step == STEP_FIND_DISK) {
        ui_region_t region = ui_components_content_region_get(false, TITLE_HEIGHT, 0);
        ui_components_text_draw_in_region(&region, STL_YELLOW, "The disk was moved. Looking for it...");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Back\n");
    } else {
        draw_details(menu);
        if (!load_failure_is_shown()) {
            draw_actions(menu);
        }

        if (boxart != NULL) {
            ui_components_boxart_draw(boxart);
        }
        if (load_failure_is_shown()) {
            load_failure_draw();
        }
    }

    canvas_show();
}

static float progress_done;     // By the parts before this one. The cartridge must not move back for the disk.

static void draw_pak_progress (float progress, const char *message) {
    if (in_3d) {
        launch_scene_draw_waiting(message);
    } else {
        pak_ui_progress(progress, message);
    }
}

static void draw_progress (float progress) {
    progress = progress_done + ((1.0f - progress_done) * progress);
    if (in_3d) {
        launch_scene_draw_progress(progress);
        return;
    }
    // Loading must not wait for the screen, only the last step has to be seen.
    static uint32_t last_draw = 0;
    bool done = progress >= 1.0f;
    if (!done && (uint32_t)TICKS_SINCE(last_draw) < (uint32_t)TICKS_FROM_MS(50)) {
        return;
    }
    surface_t *d = done ? canvas_get_display() : canvas_try_get_display();

    if (d) {
        last_draw = TICKS_READ();
        canvas_begin(d);
        ui_components_background_draw();
        ui_components_launch_draw(progress, disk_title, boxart ? boxart->image : NULL);
        canvas_show();
    }
}

static void draw_game_progress (float progress) {
    draw_progress(progress * GAME_SHARE);
}

static void clear_slots (menu_t *menu) {
    disk_slots_t *slots = &menu->load.disk_slots;
    for (int i = 0; i < slots->count; i++) {
        path_free(slots->slot[i].disk_path);
    }
    *slots = (disk_slots_t) {0};
}

/** Put the disk and the ones it is swapped with into the slots. */
static disk_err_t fill_slots (menu_t *menu) {
    disk_slots_t *slots = &menu->load.disk_slots;
    clear_slots(menu);
    disk_err_t err = disk_info_load(menu->load.disk_path, &slots->slot[0].disk_info);
    if (err != DISK_OK) {
        return err;
    }
    slots->slot[0].disk_path = path_clone(menu->load.disk_path);
    slots->count = 1;
    for (int i = 0; i < set_count; i++) {
        disk_slot_entry_t *slot = &slots->slot[slots->count];
        // A damaged one is only left out, this disk can start without it.
        if (disk_info_load(set[i], &slot->disk_info) == DISK_OK && slot->disk_info.region == disk.region) {
            slot->disk_path = path_clone(set[i]);
            slots->count++;
        }
    }
    return DISK_OK;
}

static void start_scene (menu_t *menu, float cartridge_share) {
    game_model_t *model = game_viewer_is_open() || !game_model_is_enabled(menu) ? NULL : create_model(menu, false);
    in_3d = launch_scene_start_disk(menu, model, get_art_area(), disk_title, cartridge_share);
}

/** Runs inside FatFs. */
static void draw_waiting (void) {
    if (in_3d) {
        launch_scene_draw_waiting(NULL);
    } else {
        draw_progress(0.0f);
    }
}

static bool read_game_info (menu_t *menu) {
    path_free(menu->load.rom_path);
    menu->load.rom_path = path_clone(game);

    rom_load_options_t options = { .include_config = true, .include_long_description = false };
    if (rom_config_load_ex(menu->load.rom_path, &menu->load.rom_info, &options) != ROM_OK) {
        load_failure_show("The cartridge game of this disk can't be read.\n\nCopy it to the SD card again.", true);
        return false;
    }
    return true;
}

static bool load_game (menu_t *menu) {
    pak_err_t pak_err = virtual_pak_prepare_launch(menu, draw_pak_progress);
    if (pak_err != PAK_OK) {
        load_failure_show(pak_error_text(pak_err), true);
        return false;
    }

    // The 64DD tables use the cartridge memory after 32 MB, where a mod may have data. The disks expect the original game anyway.
    menu->load.rom_info.settings.mod[0] = '\0';

    cart_load_err_t err = cart_load_n64_rom_and_save(menu, draw_game_progress);
    if (err != CART_LOAD_OK) {
        load_failure_show_cart_error(err);
        return false;
    }
    cart_load_draw_end();
    return true;
}

static void set_boot_params (menu_t *menu) {
    boot_params_t *params = menu->boot_params;
    params->cheat_list = NULL;

    if (!game) {
        params->device_type = BOOT_DEVICE_TYPE_64DD;
        params->tv_type = BOOT_TV_TYPE_NTSC;
        params->detect_cic_seed = true;
        return;
    }

    params->device_type = BOOT_DEVICE_TYPE_ROM;
    params->detect_cic_seed = rom_info_get_cic_seed(&menu->load.rom_info, &params->cic_seed);
    switch (rom_info_get_tv_type(&menu->load.rom_info)) {
        case ROM_TV_TYPE_PAL: params->tv_type = BOOT_TV_TYPE_PAL; break;
        case ROM_TV_TYPE_NTSC: params->tv_type = BOOT_TV_TYPE_NTSC; break;
        case ROM_TV_TYPE_MPAL: params->tv_type = BOOT_TV_TYPE_MPAL; break;
        default: params->tv_type = BOOT_TV_TYPE_PASSTHROUGH; break;
    }
}

static void load (menu_t *menu) {
    menu->flashcart_err = FLASHCART_OK;
    if (player_get_problem()) {
        load_failure_show(player_get_problem(), false);
        return;
    }
    progress_done = 0.0f;
    if (game && !read_game_info(menu)) {
        return;
    }
    start_scene(menu, game ? GAME_SHARE : 0.0f);
    // A set of four disks takes half a second to read.
    draw_waiting();
    sector_cache_on_access(draw_waiting);
    disk_err_t disk_err = fill_slots(menu);
    sector_cache_on_access(NULL);
    if (disk_err != DISK_OK) {
        load_failure_show(convert_disk_error_message(disk_err), true);
        return;
    }
    if (game) {
        if (!load_game(menu)) {
            return;
        }
        progress_done = GAME_SHARE;
    } else {
        pak_err_t pak_err = virtual_pak_finish_before_launch(menu->current_time, draw_pak_progress);
        if (pak_err != PAK_OK) {
            load_failure_show(pak_error_text(pak_err), true);
            return;
        }
    }

    cart_load_err_t err = cart_load_64dd_ipl_and_disks(menu, draw_progress);
    if (err != CART_LOAD_OK) {
        // The game alone may be set to start after a reset.
        flashcart_set_next_boot_mode(FLASHCART_REBOOT_MODE_MENU);
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
        load_failure_show_cart_error(err);
        return;
    }

    const char *disk_path = path_get(menu->load.disk_path);
    if (game) {
        disk_pairs_set(disk_path, path_get(game));
        playtime_mark_played(&menu->playtime, path_get(game), menu->current_time);
    }
    if (!launch_record(menu, menu->load.disk_path, game, BOOKKEEPING_TYPE_DISK)) {
        flashcart_set_next_boot_mode(FLASHCART_REBOOT_MODE_MENU);
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
        load_failure_show_question(LAUNCH_RECORD_PROBLEM, "A: Start anyway");
        return;
    }

    set_boot_params(menu);
    menu->next_mode = MENU_MODE_BOOT;
}

static void deinit (menu_t *menu) {
    wants_box = false;
    game_viewer_close();
    launch_scene_end(menu->next_mode == MENU_MODE_BOOT);
    in_3d = false;
    ui_components_boxart_free(boxart);
    boxart = NULL;
    set_game(NULL);
    clear_set();
    clear_slots(menu);
    // A path left here would be opened again instead of the next disk that is picked.
    path_free(menu->load.disk_path);
    menu->load.disk_path = NULL;
}

/** Take the disk, and the game if there is one, from the history or the favorites. */
static bool open_bookkeeping_item (menu_t *menu) {
    int history = menu->load.load_history_id;
    int favorite = menu->load.load_favorite_id;
    menu->load.load_history_id = -1;
    menu->load.load_favorite_id = -1;

    bookkeeping_item_t *item = NULL;
    if (history >= 0 && history < HISTORY_COUNT) {
        item = &menu->bookkeeping.history_items[history];
    } else if (favorite >= 0 && favorite < FAVORITES_COUNT) {
        item = &menu->bookkeeping.favorite_items[favorite];
    }
    if (!item || !path_has_value(item->primary_path)) {
        return false;
    }

    path_free(menu->load.disk_path);
    menu->load.disk_path = path_clone(item->primary_path);
    if (path_has_value(item->secondary_path)) {
        set_game(path_get(item->secondary_path));
    }
    moved_item = item;
    return true;
}

void view_load_disk_init (menu_t *menu) {
    load_failure_reset();
    step = STEP_METADATA;
    button_selected = 0;
    shows_text = false;
    problem[0] = '\0';
    needed_code[0] = '\0';
    disk_description[0] = '\0';
    has_other_game = false;
    search_done = false;
    moved_item = NULL;

    // The page of a game starts it with its disk.
    start_requested = menu->load_pending.disk_file;
    back_mode = start_requested ? MENU_MODE_LOAD_ROM : menu->load.back_mode ? menu->load.back_mode : MENU_MODE_BROWSER;
    menu->load_pending.disk_file = false;
    if (start_requested && menu->load.rom_path) {
        set_game(path_get(menu->load.rom_path));
    }

    if (menu->load.load_history_id != -1 || menu->load.load_favorite_id != -1) {
        open_bookkeeping_item(menu);
    } else if (!menu->load.disk_path && menu->browser.entry) {
        if (menu->browser.entry->path) {
            menu->load.disk_path = path_create(menu->browser.entry->path);
        } else {
            menu->load.disk_path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
        }
    }
    if (!menu->load.disk_path) {
        menu_show_error(menu, "This disk can't be opened.\n\nCopy it to the SD card again.");
        deinit(menu);
        return;
    }

    get_disk_name(path_get(menu->load.disk_path), disk_title, sizeof(disk_title));
    is_favorite = find_favorite(menu) >= 0;
    disk_library_retry_after_error();

    if (file_is_missing(path_get(menu->load.disk_path))) {
        step = STEP_FIND_DISK;
        return;
    }
    disk_err_t err = disk_info_load_label(menu->load.disk_path, &disk);
    if (err != DISK_OK) {
        menu_show_error(menu, convert_disk_error_message(err));
        // After an error the display function doesn't run, so clean up here.
        deinit(menu);
    }
}

void view_load_disk_display (menu_t *menu, surface_t *display) {
    if ((step != STEP_READY || start_requested) && !problem[0]) {
        screensaver_keep_awake();   // It would stop the search
    }
    prepare(menu);
    bool shown = false;
    if (menu->next_mode == MENU_MODE_LOAD_DISK) {
        if (wants_box) {
            wants_box = false;
            game_viewer_open(menu, create_model(menu, true), get_art_area());
        }
        if (game_viewer_is_open()) {
            bool start = game_viewer_display(menu, display, start_requested ? get_waiting_text() : NULL);
            shown = game_viewer_is_open();
            if (!shown) {
                start_requested = false;    // Put back while the game was still searched for
            }
            // It may only turn out later that something is missing.
            if (start || (start_requested && problem[0])) {
                request_start();
            }
        } else {
            process(menu);
        }
    }
    if (!shown) {
        draw(menu, display);
    }

    if (start_requested && step == STEP_READY && !problem[0] && menu->next_mode == MENU_MODE_LOAD_DISK) {
        start_requested = false;
        load(menu);
        if (menu->next_mode == MENU_MODE_LOAD_DISK) {
            // It failed. The page says why.
            game_viewer_close();
            launch_scene_end(false);
            in_3d = false;
        }
    }

    if (menu->next_mode != MENU_MODE_LOAD_DISK) {
        deinit(menu);
    }
}
