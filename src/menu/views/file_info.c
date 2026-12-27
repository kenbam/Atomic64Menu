#include <ctype.h>
#include <string.h>
#include <sys/stat.h>
#include "../sound.h"
#include "utils/fs.h"
#include "../game_name.h"
#include "../rom_mod.h"

#include "views.h"

static struct stat st;

static file_info_t info;

static path_t *patch = NULL;    // The file, if the menu can use it as a mod
static path_t *game = NULL;     // What it is for, or NULL
static char game_title[GAME_NAME_LENGTH];

static bool is_letter (char c) {
    return isalnum((unsigned char)c) || (unsigned char)c >= 0x80;
}

/** How many letters and digits two names have in common at their start. */
static int count_same_letters (const char *a, const char *b) {
    int count = 0;
    while (true) {
        for (; *a && !is_letter(*a); a++);
        for (; *b && !is_letter(*b); b++);
        if (!*a || tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return count;
        }
        a++;
        b++;
        count++;
    }
}

static int count_letters (const char *text) {
    return count_same_letters(text, text);
}

/** The game next to the patch whose title is at the start of its name. Of several versions, the one with more in common. */
static path_t *find_game (menu_t *menu, const char *patch_name) {
    const entry_t *best = NULL;
    int best_count = 0;
    bool unclear = false;
    for (int i = 0; i < menu->browser.entries; i++) {
        const entry_t *entry = &menu->browser.list[i];
        if (entry->type != ENTRY_TYPE_ROM) {
            continue;
        }
        const char *file = file_basename(entry->path ? entry->path : entry->name);
        char title[GAME_NAME_LENGTH];
        snprintf(title, sizeof(title), "%.*s", (int)strcspn(file, "(["), file);
        char *extension = strrchr(title, '.');
        if (extension && !strpbrk(file, "([")) {
            *extension = '\0';
        }
        int count = count_same_letters(file, patch_name);
        if (count < count_letters(title) || count < best_count) {
            continue;
        }
        unclear = count == best_count;
        best = entry;
        best_count = count;
    }
    if (!best || unclear) {
        return NULL;
    }
    game_name_from_file(file_basename(best->path ? best->path : best->name), game_title, sizeof(game_title));
    return best->path ? path_create(best->path) : path_clone_push(menu->browser.directory, best->name);
}

/** Turn the patch on for the game and open its page. */
static void use_patch (menu_t *menu) {
    rom_info_t *rom_info = &menu->load.rom_info;
    rom_mod_name_t name;
    if (rom_config_load_header(game, rom_info) != ROM_OK) {
        menu_show_error(menu, "The game can't be read.\n\nCopy it to the SD card again.");
        return;
    }
    if (!rom_mod_add(menu->storage_prefix, rom_info->check_code, path_get(patch), name)) {
        menu_show_error(menu, "The file can't be added to the mods of the game.\n\nIt may already have a mod with this name.");
        return;
    }
    menu->browser.reload = true;
    if (rom_config_setting_set_mod(game, rom_info, name) != ROM_OK) {
        menu_show_error(menu, ERROR_TEXT_CARD_FULL);
        return;
    }
    sound_play_effect(SFX_ENTER);
    path_free(menu->load.rom_path);
    menu->load.rom_path = path_clone(game);
    menu->load.back_mode = MENU_MODE_BROWSER;
    menu->next_mode = MENU_MODE_LOAD_ROM;
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    } else if (menu->actions.enter && game) {
        use_patch(menu);
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    ui_components_layout_draw();

    ui_components_file_info_draw(menu->browser.entry->name, &info);

    if (patch) {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\n\n\n\n\n\n%s%s%s",
            game ? "This changes " : "Put it next to its game, and give both the same name.",
            game ? game_title : "",
            game ? ". The menu keeps it with the mods of the game and changes the game while it loads. The game file stays as it is." : "");
    }

    ui_components_actions_bar_text_draw(STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%s%s\n"
        "B: Back",
        game ? "A: Use with " : "", game ? game_title : ""
    );

    canvas_show();
}


void view_file_info_init (menu_t *menu) {
    path_t *path;
    if (menu->browser.entry->path) {
        path = path_create(menu->browser.entry->path);
    } else {
        path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
    }

    if (!file_get_details(path_get(path), &st)) {
        path_free(path);
        menu_show_error(menu, "This file can't be read.\n\nCopy it to the SD card again.");
        return;
    }
    info = (file_info_t){
        .directory = S_ISDIR(st.st_mode),
        .writeable = (st.st_mode & S_IWUSR),
        .encrypted = false,
        .mtime = st.st_mtime,
        .size = st.st_size,
        .compressed = false,
        .crc32 = 0,
    };

    static const char *patch_extensions[] = { "ips", NULL };
    patch = NULL;
    game = NULL;
    if (file_has_extensions(path_get(path), patch_extensions)) {
        patch = path;
        game = find_game(menu, path_last_get(patch));
    } else {
        path_free(path);
    }
}

void view_file_info_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
    if (menu->next_mode != MENU_MODE_FILE_INFO) {
        path_free(patch);
        path_free(game);
        patch = game = NULL;
    }
}
