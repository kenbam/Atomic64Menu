#include "../actions.h"
#include "../bookkeeping.h"
#include "../cart_load.h"
#include "../cheat_list.h"
#include "../disk_library.h"
#include "../disk_match.h"
#include "../disk_pairs.h"
#include "../library_index.h"
#include "../list_view.h"
#include "../look.h"
#include "../manuals.h"
#include "../menu.h"
#include "../player_start.h"
#include "../players.h"
#include "../playtime.h"
#include "../read_ahead.h"
#include "../remote.h"
#include "../rom_info.h"
#include "../rom_mod.h"
#include "../sound.h"
#include "../suspended_game.h"
#include "../time_text.h"
#include "../ui_clock.h"
#include "../virtual_pak.h"
#include "boot/boot.h"
#include "load_failure.h"
#include "suspend/suspend.h"
#include "suspend/tested_games.h"
#ifdef PANEL_AUTO
#include "suspend/auto/panel_auto.h"
#endif
#include "utils/fs.h"
#include "utils/memory.h"
#include "utils/hash.h"
#include "utils/date_text.h"
#include "views.h"
#include "../menu_paths.h"
#include "../rom_metadata.h"
#include "../ui_components/constants.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <rdk.h>

#include "../browser_grid.h"
#include "../clip_player.h"
#include "../facts.h"
#include "../game_name.h"
#include "../game_viewer.h"
#include "../launch_record.h"
#include "../launch_scene.h"
#include "../native_image.h"
#include "flashcart/rom_preload.h"
#include "flashcart/sector_cache.h"

#define GLYPH_WIDTH         (9)     // All letters of the font are equally wide
#define LINE_HEIGHT         (18)
#define VALUE_COLUMN        (16)
#define TEXT_Y              (VISIBLE_AREA_Y0 + 32)
#define TEXT_LINES          (18)
#define SCROLL_SPEED        (6)     // Pixels per frame
#define HEADING_MARK        '\x01'  // First letter of a line that is a heading
#define OPTIONS_MAX         (9)
#define FACTS_MAX           (8)     // As many lines as there is room for above the highest box art
#define CHOSEN_LINES        (3)     // The name of a mod can be long
#define FACT_CHARS          (((VISIBLE_AREA_X1 - TEXT_MARGIN_HORIZONTAL - BOXART_X) / GLYPH_WIDTH) - 1)   // A full line would end in "…"
#define LOAD_SLICE_MS       (8)     // Per frame, one step can take longer on a slow card
#define CHEATS_SLICE_MS     (4)
#define CHEATS_UNKNOWN      (-1)
#define DETAILS_PARTS       (32)
#define DETAILS_PART_CHARS  (1000)
#define DETAILS_PART_BYTES  (16 * 1024) // Laid out, with room to spare. RDK doesn't check for memory.
#define DETAILS_OTHER_CHARS (4096)      // Headings, the rows below "Details" and the last sessions
#define CLIP_OPEN_TICKS     (10)    // Of the UI clock. The page comes first.
#define GAME_SHARE          (0.6f)  // Of the progress, if the state of a suspended game is loaded after it
#define STATE_SHARE         (0.99f)

static bool show_extra_info_message = false;
static const char *notice = NULL;       // About what was just chosen
static const char *launching_mod = "";
static suspended_game_t suspended;
static bool knows_suspended = false;    // For this game
static bool goes_on = false;         // The game that loads goes on where it was suspended
static const char *go_on_warning = NULL;    // Waits for an answer
static bool in_3d = false;           // Loading is shown as a cartridge and a slot
static component_boxart_t *boxart;
static component_rect_t art_area;   // Where the image is on the screen, no width if there is none
static bool wants_box = false;      // The 3D box, in the next frame
static char *rom_filename = NULL;
static bool is_favorite = false;
static path_t *disk_path = NULL;    // Expansion disk that works with this game
static int64_t rom_size;
static int disks_seen;
static enum { FIND_DISK_DONE, FIND_DISK_KNOWN, FIND_DISK_SEARCH } find_disk_step = FIND_DISK_DONE;
static int details_scroll = 0;
static int details_max_scroll = 0;
static int details_scroll_target = 0;       // Always a whole number of lines
/** Text of the page. In parts, because the letters of one paragraph can't be more than 2048 pixels apart. */
static struct {
    rdpq_paragraph_t *part;
    int y;
    int height;
} details_layout[DETAILS_PARTS];
static int details_count = 0;
static int details_ascent;
static char *details_text = NULL;   // Not NULL while there is more to lay out
static char *details_rest;
static size_t details_memory;       // What was free when there was no room for the text, or 0
static rdpq_paragraph_t *facts_layout = NULL;   // What a player wants to know first, above the box art
static bool boxart_retry_pending = false;
static boxart_search_t boxart_search;
static bool boxart_is_searching = false;
static bool page_is_open = false;
static path_t *page_rom = NULL;     // The page is for this ROM, whether it is open or only prepared
/** What to load next for the page. Each step is short, so that the browser can prepare the page of the selected game. */
static enum {
    PAGE_FAILED,
    PAGE_OPEN,
    PAGE_HEADER,
    PAGE_SETTINGS,
    PAGE_PLACE,         // Before the first frame, so that no button changes while the player looks at them
    PAGE_METADATA,
    PAGE_TEXTS,
    PAGE_IMAGE,
    PAGE_OTHER_IMAGE,
    PAGE_SAVE,
    PAGE_MANUAL,
    PAGE_LAYOUT,
    PAGE_DONE,
} page_step = PAGE_FAILED;
static rom_err_t page_error;       // Why it failed
static FILE *page_file = NULL;
static bool clip_opened = false;
static bool preload_started = false;
static uint32_t opened_at;
static rom_metadata_loader_t *metadata_loader = NULL;
static bool metadata_directory_cached = false;
static bool metadata_directory_available = false;
static char cached_metadata_directory[64];

static int16_t current_metadata_image_index = 0;
static const file_image_type_t metadata_image_filename_cache[] = {
    IMAGE_BOXART_FRONT,
    IMAGE_BOXART_BACK,
    IMAGE_BOXART_LEFT,
    IMAGE_BOXART_RIGHT,
    IMAGE_BOXART_TOP,
    IMAGE_BOXART_BOTTOM,
    IMAGE_GAMEPAK_FRONT,
    IMAGE_GAMEPAK_BACK
};
static const uint16_t metadata_image_filename_cache_length = sizeof(metadata_image_filename_cache) / sizeof(metadata_image_filename_cache[0]);
static bool metadata_image_available[sizeof(metadata_image_filename_cache) / sizeof(metadata_image_filename_cache[0])] = {false};
static bool metadata_images_scanned = false;

// Pre-computed per-ROM display data (avoid per-frame I/O).
static char cached_total_buf[32];
static char cached_last_played_buf[32];
static char page_title[256];
static char cached_recent_sessions_buf[512];
static char cached_save_problem_buf[96];
static char cached_save_modified_buf[32];
static path_t *manual = NULL;       // Of this game, or NULL
static game_save_t game_save;       // Set when the options open
static int cached_cheats_on = 0;            // How many cheats the game starts with, or CHEATS_UNKNOWN
static cheat_list_t *page_cheats = NULL;    // These, if they are counted
static cheat_loader_t *cheat_counter = NULL;
static bool cheats_not_counted = false;     // After an error, so don't try again
static bool cheats_have_failed = false;     // The message asks whether to start without them
static bool skip_cheats = false;            // The player said so

static void open_page (menu_t *menu);
static void refresh_display_cache(menu_t *menu);
static void refresh_display_text_only(menu_t *menu);

static void invalidate_metadata_directory_cache(void) {
    metadata_directory_cached = false;
    metadata_directory_available = false;
    cached_metadata_directory[0] = '\0';
}

static bool resolve_metadata_directory_for_rom (path_t *path, const char game_code[4], char *resolved, size_t resolved_size) {
    if ((path == NULL) || (game_code == NULL)) {
        return false;
    }

    // Navigate to parent: menu/metadata/<C0>/<C1>/<C2>/
    char parent[32];
    snprintf(parent, sizeof(parent), "%c/%c/%c", game_code[0], game_code[1], game_code[2]);
    path_push(path, parent);

    // One look into the directory instead of up to 7.
    const char preferred_regions[] = { game_code[3], 'E', 'P', 'J', 'U', 'A', '\0' };
    char found_region = '\0';
    int found_priority = 99;

    directory_t directory;
    directory_result_t result = directory_first(&directory, path_get(path));
    bool exists = result != DIRECTORY_MISSING && !directory.has_bad_name;
    for (; result == DIRECTORY_MORE; result = directory_next(&directory)) {
        if (directory.is_directory && directory.name[0] != '.' && directory.name[1] == '\0') {
            char region = directory.name[0];
            for (int i = 0; preferred_regions[i] != '\0'; i++) {
                if (region == preferred_regions[i] && i < found_priority) {
                    found_region = region;
                    found_priority = i;
                    break;
                }
            }
        }
    }

    if (found_region != '\0') {
        char region_dir[4] = { found_region, '\0' };
        path_push(path, region_dir);
        if (resolved && resolved_size > 0) {
            snprintf(resolved, resolved_size, "%s/%c", parent, found_region);
        }
        return true;
    }

    // No region subdir found — use parent itself if it exists
    if (exists) {
        if (resolved && resolved_size > 0) {
            snprintf(resolved, resolved_size, "%s", parent);
        }
        return true;
    }

    path_pop(path);
    return false;
}

static bool resolve_metadata_directory_for_current_rom(menu_t *menu, char *resolved, size_t resolved_size) {
    if (!menu) {
        return false;
    }

    if (!metadata_directory_cached) {
        cached_metadata_directory[0] = '\0';
        metadata_directory_available = false;

        path_t *path = path_init(menu->storage_prefix, MENU_DIR_METADATA);
        if (path != NULL) {
            char game_code_path[64] = {0};

            if (menu->load.rom_info.game_code[1] == 'E' && menu->load.rom_info.game_code[2] == 'D') {
                char safe_title[21];
                memcpy(safe_title, menu->load.rom_info.title, 20);
                safe_title[20] = '\0';
                for (char *p = safe_title; *p; p++) {
                    if (*p == '/' || *p == '\\' || *p < 0x20) {
                        *p = '_';
                    }
                }

                snprintf(game_code_path, sizeof(game_code_path), "homebrew/%s", safe_title);
                path_push(path, game_code_path);
                metadata_directory_available = directory_exists(path_get(path));
                path_pop(path);
            } else {
                metadata_directory_available = resolve_metadata_directory_for_rom(
                    path,
                    menu->load.rom_info.game_code,
                    game_code_path,
                    sizeof(game_code_path)
                );
                if (metadata_directory_available) {
                    path_pop(path);
                }
            }

            if (metadata_directory_available) {
                snprintf(cached_metadata_directory, sizeof(cached_metadata_directory), "%s", game_code_path);
            }

            path_free(path);
        }

        metadata_directory_cached = true;
    }

    if (!metadata_directory_available) {
        return false;
    }

    if (resolved && resolved_size > 0) {
        snprintf(resolved, resolved_size, "%s", cached_metadata_directory);
    }

    return true;
}


/** A file in menu/manuals, or the folder of an older manual next to the metadata. The caller frees the path. */
static path_t *find_manual (menu_t *menu) {
    path_t *path = manuals_find(path_get(menu->load.rom_path), menu->load.rom_info.game_code);
    char folder[64];
    if (path || !resolve_metadata_directory_for_current_rom(menu, folder, sizeof(folder))) {
        return path;
    }
    path = path_init(menu->storage_prefix, MENU_DIR_METADATA);
    if (path) {
        path_push(path, folder);
        path_push(path, "manual");
        path_push(path, "manifest.ini");
        if (file_get_state(path_get(path), NULL) == FILE_FOUND) {
            path_pop(path);
            return path;
        }
        path_free(path);
    }
    return NULL;
}

bool view_load_rom_find_moved(menu_t *menu, bookkeeping_item_t *item) {
    if (!menu || !item) {
        return false;
    }

    const char *current_path = item->primary_path ? path_get(item->primary_path) : NULL;
    char resolved_path[512];
    if (resolve_existing_rom_path(menu->storage_prefix, current_path, resolved_path, sizeof(resolved_path))) {
        if (!item->primary_path || strcmp(path_get(item->primary_path), resolved_path) != 0) {
            if (item->primary_path) {
                path_free(item->primary_path);
            }
            item->primary_path = path_create(resolved_path);
            bookkeeping_save(&menu->bookkeeping);
        }
        return true;
    }
    if (item->game_id[0] == '\0') {
        return false;
    }

    ui_components_messagebox_show("Looking for the game on the SD card...");
    if (!rom_info_resolve_stable_id_path(menu->storage_prefix, item->game_id, current_path, resolved_path, sizeof(resolved_path))) {
        return false;
    }

    if (item->primary_path) {
        path_free(item->primary_path);
    }
    item->primary_path = path_create(resolved_path);
    bookkeeping_save(&menu->bookkeeping);
    return true;
}

/** Returns a bit for each image in a directory or for it in the pack, in the order of metadata_image_filename_cache. */
static uint8_t find_images_in (const char *storage_prefix, const char *directory) {
    static const char *const names[] = {
        "boxart_front.png",
        "boxart_back.png",
        "boxart_left.png",
        "boxart_right.png",
        "boxart_top.png",
        "boxart_bottom.png",
        "gamepak_front.png",
        "gamepak_back.png"
    };

    // One look into the directory instead of 16
    directory_t files;
    uint8_t found = 0;
    directory_result_t result = directory_first(&files, directory);
    for (; result == DIRECTORY_MORE; result = directory_next(&files)) {
        for (uint16_t i = 0; i < metadata_image_filename_cache_length; i++) {
            size_t length = strlen(names[i]);
            if (strncasecmp(files.name, names[i], length) == 0
                && (files.name[length] == '\0' || strcasecmp(&files.name[length], ".nimg") == 0)) {
                found |= 1u << i;
                break;
            }
        }
    }
    for (uint16_t i = 0; i < metadata_image_filename_cache_length; i++) {
        if (!(found & (1u << i)) && ui_components_boxart_find_packed(storage_prefix, directory, metadata_image_filename_cache[i], NULL) == FILE_FOUND) {
            found |= 1u << i;
        }
    }
    return found;
}

static void scan_metadata_images(menu_t *menu) {
    if (metadata_images_scanned) {
        return;
    }

    char game_code_path[64] = {0};
    uint8_t found = 0;
    path_t *own = rom_metadata_own_directory(menu->storage_prefix, menu->load.rom_info.check_code);
    if (own) {
        found = find_images_in(menu->storage_prefix, path_get(own));
        path_free(own);
    }
    if (resolve_metadata_directory_for_current_rom(menu, game_code_path, sizeof(game_code_path))) {
        path_t *path = path_init(menu->storage_prefix, MENU_DIR_METADATA);
        path_push(path, game_code_path);
        found |= find_images_in(menu->storage_prefix, path_get(path));
        path_free(path);
    }
    for (uint16_t i = 0; i < metadata_image_filename_cache_length; i++) {
        metadata_image_available[i] = found & (1u << i);
    }

    debugf("Metadata: Scanned metadata for ROM ID %s. \n", game_code_path);
    metadata_images_scanned = true;
}

static void retry_boxart_load (menu_t *menu) {
    if (!boxart_retry_pending || boxart != NULL) {
        return;
    }

    scan_metadata_images(menu);

    if (!metadata_image_available[current_metadata_image_index]) {
        for (uint16_t i = 0; i < metadata_image_filename_cache_length; i++) {
            if (metadata_image_available[i]) {
                current_metadata_image_index = i;
                break;
            }
        }
    }

    if (!metadata_image_available[current_metadata_image_index]) {
        boxart_retry_pending = false;
        return;
    }

    boxart = ui_components_boxart_init(
        menu->storage_prefix,
        menu->load.rom_info.check_code,
        menu->load.rom_info.game_code,
        menu->load.rom_info.title,
        metadata_image_filename_cache[current_metadata_image_index]
    );

    if (boxart != NULL) {
        boxart_retry_pending = false;
    }
}

static const char *format_rom_description(menu_t *menu) {
    if (menu->load.rom_info.metadata.long_desc[0] != '\0') {
        return menu->load.rom_info.metadata.long_desc;
    }
    return menu->load.rom_info.metadata.short_desc;
}

static void append_detail_section(char *buffer, size_t buffer_length, const char *title, const char *body) {
    if ((buffer == NULL) || (buffer_length == 0) || (title == NULL) || (body == NULL) || (body[0] == '\0')) {
        return;
    }

    size_t used = strlen(buffer);
    if (used >= (buffer_length - 1)) {
        return;
    }

    size_t length = strlen(body);
    while (length > 0 && (body[length - 1] == '\n' || body[length - 1] == '\r' || body[length - 1] == ' ')) {
        length--;
    }
    snprintf(buffer + used, buffer_length - used, "%c%s\n%.*s\n\n", HEADING_MARK, title, (int)length, body);
}

static char *convert_error_message (rom_err_t err) {
    switch (err) {
        case ROM_ERR_LOAD_IO: return "This game can't be read.\n\nCopy it to the SD card again.";
        case ROM_ERR_SAVE_IO: return "The option can't be saved.\n\nThe SD card may be full.";
        case ROM_ERR_NO_FILE: return "This game can't be opened.\n\nCopy it to the SD card again.";
        default: return "This game can't be read.\n\nCopy it to the SD card again.";
    }
}

static const char *format_rom_endianness (rom_endianness_t endianness) {
    switch (endianness) {
        case ENDIANNESS_BIG: return "Big (default)";
        case ENDIANNESS_LITTLE: return "Little (unsupported)";
        case ENDIANNESS_BYTE_SWAP: return "Byte swapped";
        default: return "Unknown";
    }
}

static const char *format_rom_media_type (rom_category_type_t media_type) {
    switch (media_type) {
        case N64_CART: return "Cartridge";
        case N64_DISK: return "Disk";
        case N64_CART_EXPANDABLE: return "Cartridge (Expandable)";
        case N64_DISK_EXPANDABLE: return "Disk (Expandable)";
        case N64_ALECK64: return "Aleck64";
        default: return "Unknown";
    }
}

static const char *format_rom_destination_market (rom_destination_type_t market_type) {
    // TODO: These are all assumptions and should be corrected if required.
    // From http://n64devkit.square7.ch/info/submission/pal/01-01.html
    switch (market_type) {
        case MARKET_JAPANESE_MULTI: return "Japanese & English"; // 1080 Snowboarding JPN
        case MARKET_BRAZILIAN: return "Brazilian (Portuguese)";
        case MARKET_CHINESE: return "Chinese";
        case MARKET_GERMAN: return "German";
        case MARKET_NORTH_AMERICA: return "American English";
        case MARKET_FRENCH: return "French";
        case MARKET_DUTCH: return "Dutch";
        case MARKET_ITALIAN: return "Italian";
        case MARKET_JAPANESE: return "Japanese";
        case MARKET_KOREAN: return "Korean";
        case MARKET_CANADIAN: return "Canadian (English & French)";
        case MARKET_SPANISH: return "Spanish";
        case MARKET_AUSTRALIAN: return "Australian (English)";
        case MARKET_SCANDINAVIAN: return "Scandinavian";
        case MARKET_GATEWAY64_NTSC: return "LodgeNet/Gateway (NTSC)";
        case MARKET_GATEWAY64_PAL: return "LodgeNet/Gateway (PAL)";
        case MARKET_EUROPEAN_BASIC: return "PAL (includes English)"; // Mostly EU but is used on some Australian ROMs
        case MARKET_OTHER_X: return "Regional (non specific)"; // FIXME: AUS HSV Racing ROM's and Asia Top Gear Rally use this so not only EUR
        case MARKET_OTHER_Y: return "European (non specific)";
        case MARKET_OTHER_Z: return "Regional (unknown)";
        default: return "Unknown";
    }
}

static const char *format_rom_save_type (rom_save_type_t save_type, bool supports_cpak) {
    switch (save_type) {
        case SAVE_TYPE_NONE: return supports_cpak ? "Controller Pak" : "None";
        case SAVE_TYPE_EEPROM_4KBIT: return supports_cpak ?   "EEPROM 4kbit + Controller Pak" : "EEPROM 4kbit";
        case SAVE_TYPE_EEPROM_16KBIT: return supports_cpak ?  "EEPROM 16kbit + Controller Pak" : "EEPROM 16kbit";
        case SAVE_TYPE_SRAM_256KBIT: return supports_cpak ?   "SRAM 256kbit + Controller Pak" : "SRAM 256kbit";
        case SAVE_TYPE_SRAM_BANKED: return supports_cpak ?    "SRAM 768kbit / 3 banks + Controller Pak" : "SRAM 768kbit / 3 banks";
        case SAVE_TYPE_SRAM_1MBIT: return supports_cpak ?     "SRAM 1Mbit + Controller Pak" : "SRAM 1Mbit";
        case SAVE_TYPE_FLASHRAM_1MBIT: return supports_cpak ? "FlashRAM 1Mbit + Controller Pak" : "FlashRAM 1Mbit";
        case SAVE_TYPE_FLASHRAM_PKST2: return supports_cpak ? "FlashRAM (Pokemon Stadium 2) + Controller Pak" : "FlashRAM (Pokemon Stadium 2)";
        default: return "Unknown";
    }
}

static const char *format_rom_tv_type (rom_tv_type_t tv_type) {
    switch (tv_type) {
        case ROM_TV_TYPE_PAL: return "PAL";
        case ROM_TV_TYPE_NTSC: return "NTSC";
        case ROM_TV_TYPE_MPAL: return "MPAL";
        default: return "Unknown";
    }
}

static const char *format_rom_expansion_pak_info (rom_expansion_pak_t expansion_pak_info) {
    switch (expansion_pak_info) {
        case EXPANSION_PAK_REQUIRED: return "Required";
        case EXPANSION_PAK_RECOMMENDED: return "Recommended";
        case EXPANSION_PAK_SUGGESTED: return "Suggested";
        case EXPANSION_PAK_FAULTY: return "May require ROM patch";
        default: return "Not required";
    }
}

static const char *format_cic_type (rom_cic_type_t cic_type) {
    switch (cic_type) {
        case ROM_CIC_TYPE_5101: return "5101";
        case ROM_CIC_TYPE_5167: return "5167";
        case ROM_CIC_TYPE_6101: return "6101";
        case ROM_CIC_TYPE_7102: return "7102";
        case ROM_CIC_TYPE_x102: return "6102 / 7101";
        case ROM_CIC_TYPE_x103: return "6103 / 7103";
        case ROM_CIC_TYPE_x105: return "6105 / 7105";
        case ROM_CIC_TYPE_x106: return "6106 / 7106";
        case ROM_CIC_TYPE_8301: return "8301";
        case ROM_CIC_TYPE_8302: return "8302";
        case ROM_CIC_TYPE_8303: return "8303";
        case ROM_CIC_TYPE_8401: return "8401";
        case ROM_CIC_TYPE_8501: return "8501";
        default: return "Unknown";
    }
}

static const char *format_esrb_age_rating (rom_esrb_age_rating_t esrb_age_rating) {
    switch (esrb_age_rating) {
        case ROM_ESRB_AGE_RATING_NONE: return "None";
        case ROM_ESRB_AGE_RATING_EVERYONE: return "Everyone";
        case ROM_ESRB_AGE_RATING_EVERYONE_10_PLUS: return "Everyone 10+";
        case ROM_ESRB_AGE_RATING_TEEN: return "Teen";
        case ROM_ESRB_AGE_RATING_MATURE: return "Mature";
        case ROM_ESRB_AGE_RATING_ADULT: return "Adults Only";
        default: return "Unknown";
    }
}

static void set_cic_type (menu_t *menu, void *arg) {
    rom_cic_type_t cic_type = (rom_cic_type_t) (arg);
    rom_err_t err = rom_config_override_cic_type(menu->load.rom_path, &menu->load.rom_info, cic_type);
    if (err != ROM_OK) {
        menu_show_error(menu, convert_error_message(err));
    }
    refresh_display_text_only(menu);
}

static void set_save_type (menu_t *menu, void *arg) {
    rom_save_type_t save_type = (rom_save_type_t) (arg);
    rom_err_t err = rom_config_override_save_type(menu->load.rom_path, &menu->load.rom_info, save_type);
    if (err != ROM_OK) {
        menu_show_error(menu, convert_error_message(err));
    }
    refresh_display_cache(menu);
}

static void set_tv_type (menu_t *menu, void *arg) {
    rom_tv_type_t tv_type = (rom_tv_type_t) (arg);
    rom_err_t err = rom_config_override_tv_type(menu->load.rom_path, &menu->load.rom_info, tv_type);
    if (err != ROM_OK) {
        menu_show_error(menu, convert_error_message(err));
    }
    refresh_display_text_only(menu);
}
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
static void set_autoload_type (menu_t *menu, void *arg) {
    // Rebuilt from the storage prefix because path_pop() on a history path could leave only "sd:".
    path_t *rom = path_init(menu->storage_prefix, strip_fs_prefix(path_get(menu->load.rom_path)));
    free(menu->settings.rom_autoload_filename);
    menu->settings.rom_autoload_filename = strdup(path_last_get(rom));
    path_pop(rom);
    free(menu->settings.rom_autoload_path);
    menu->settings.rom_autoload_path = strdup(strip_fs_prefix(path_get(rom)));
    path_free(rom);
    // FIXME: add a confirmation box here! (press start on reboot)
    menu->settings.rom_autoload_enabled = true;
    settings_save(&menu->settings);
}
#endif

static int find_favorite (menu_t *menu) {
    char game_id[ROM_STABLE_ID_LENGTH] = "";
    rom_info_get_stable_id(&menu->load.rom_info, game_id, sizeof(game_id));
    return bookkeeping_favorite_find(&menu->bookkeeping, menu->load.rom_path, game_id);
}

static void toggle_favorite (menu_t *menu, void *arg) {
    int favorite = find_favorite(menu);
    if (favorite < 0) {
        bookkeeping_favorite_add(&menu->bookkeeping, menu->load.rom_path, NULL, BOOKKEEPING_TYPE_ROM);
    } else {
        bookkeeping_favorite_remove(&menu->bookkeeping, favorite);
    }
    is_favorite = favorite < 0;
    refresh_display_text_only(menu);
}

/** arg is the number of a virtual pak, or 0 for the player's own pak. */
static void set_virtual_pak (menu_t *menu, void *arg) {
    int number = (int)(intptr_t)arg;
    rom_err_t err = ROM_OK;
    if (number > 0) {
        err = rom_config_setting_set_virtual_pak_slot(menu->load.rom_path, &menu->load.rom_info, number);
    }
    if (err == ROM_OK) {
        err = rom_config_setting_set_virtual_pak_enabled(menu->load.rom_path, &menu->load.rom_info, number > 0);
    }
    if (err != ROM_OK) {
        menu_show_error(menu, convert_error_message(err));
        return;
    }
    sound_play_effect(SFX_SETTING);
    refresh_display_text_only(menu);
}

static int get_virtual_pak (menu_t *menu) {
    return menu->load.rom_info.settings.virtual_pak_enabled ? menu->load.rom_info.settings.virtual_pak_slot : 0;
}

static bool has_other_image (void) {
    for (int i = 0; i < metadata_image_filename_cache_length; i++) {
        if (metadata_image_available[i] && i != current_metadata_image_index) {
            return true;
        }
    }
    return false;
}

static void iterate_metadata_image(menu_t *menu, int direction) {
    scan_metadata_images(menu);

    // Transverse to next/previous available image based on direction (1 = next, -1 = previous)
    int16_t start_metadata_image_index = current_metadata_image_index;
    int16_t new_metadata_image_index = (current_metadata_image_index + direction + metadata_image_filename_cache_length) % metadata_image_filename_cache_length;

    // Find next available image from our cached list
    while (new_metadata_image_index != start_metadata_image_index) {
        if (metadata_image_available[new_metadata_image_index]) {
            component_boxart_t *new_boxart = ui_components_boxart_init(
                menu->storage_prefix,
                menu->load.rom_info.check_code,
                menu->load.rom_info.game_code,
                menu->load.rom_info.title,
                metadata_image_filename_cache[new_metadata_image_index]
            );

            if (new_boxart != NULL) {
                // Only free old boxart after successful new allocation
                ui_components_boxart_free(boxart);
                boxart = new_boxart;
                clip_player_restart();
                current_metadata_image_index = new_metadata_image_index;
                sound_play_effect(SFX_SETTING);
                break;
            }
        }
        new_metadata_image_index = (new_metadata_image_index + direction + metadata_image_filename_cache_length) % metadata_image_filename_cache_length;
    }
}

static int get_cic_choice (menu_t *menu);

static component_context_menu_t set_cic_type_context_menu = { .get_default_selection = get_cic_choice, .list = {
    {.text = "Automatic", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_AUTOMATIC) },
    {.text = "CIC-6101", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_6101) },
    {.text = "CIC-7102", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_7102) },
    {.text = "CIC-6102 / CIC-7101", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_x102) },
    {.text = "CIC-6103 / CIC-7103", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_x103) },
    {.text = "CIC-6105 / CIC-7105", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_x105) },
    {.text = "CIC-6106 / CIC-7106", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_x106) },
    {.text = "Aleck64 CIC-5101", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_5101) },
    {.text = "64DD ROM conversion CIC-5167", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_5167) },
    {.text = "NDDJ0 64DD IPL", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_8301) },
    {.text = "NDDJ1 64DD IPL", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_8302) },
    {.text = "NDDJ2 64DD IPL", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_8303) },
    {.text = "NDXJ0 64DD IPL", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_8401) },
    {.text = "NDDE0 64DD IPL", .action = set_cic_type, .arg = (void *) (ROM_CIC_TYPE_8501) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_save_choice (menu_t *menu);

static component_context_menu_t set_save_type_context_menu = { .get_default_selection = get_save_choice, .list = {
    { .text = "Automatic", .action = set_save_type, .arg = (void *) (SAVE_TYPE_AUTOMATIC) },
    { .text = "None", .action = set_save_type, .arg = (void *) (SAVE_TYPE_NONE) },
    { .text = "EEPROM 4kbit", .action = set_save_type, .arg = (void *) (SAVE_TYPE_EEPROM_4KBIT) },
    { .text = "EEPROM 16kbit", .action = set_save_type, .arg = (void *) (SAVE_TYPE_EEPROM_16KBIT) },
    { .text = "SRAM 256kbit", .action = set_save_type, .arg = (void *) (SAVE_TYPE_SRAM_256KBIT) },
    { .text = "SRAM 768kbit / 3 banks", .action = set_save_type, .arg = (void *) (SAVE_TYPE_SRAM_BANKED) },
    { .text = "SRAM 1Mbit", .action = set_save_type, .arg = (void *) (SAVE_TYPE_SRAM_1MBIT) },
    { .text = "FlashRAM 1Mbit", .action = set_save_type, .arg = (void *) (SAVE_TYPE_FLASHRAM_1MBIT) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int get_tv_choice (menu_t *menu);

static component_context_menu_t set_tv_type_context_menu = { .get_default_selection = get_tv_choice, .list = {
    { .text = "Automatic", .action = set_tv_type, .arg = (void *) (ROM_TV_TYPE_AUTOMATIC) },
    { .text = "PAL", .action = set_tv_type, .arg = (void *) (ROM_TV_TYPE_PAL) },
    { .text = "NTSC", .action = set_tv_type, .arg = (void *) (ROM_TV_TYPE_NTSC) },
    { .text = "MPAL", .action = set_tv_type, .arg = (void *) (ROM_TV_TYPE_MPAL) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static int find_choice (const component_context_menu_t *choices, void *value) {
    for (int i = 0; choices->list[i].text; i++) {
        if (choices->list[i].arg == value) {
            return i;
        }
    }
    return 0;
}

static int get_cic_choice (menu_t *menu) {
    return find_choice(&set_cic_type_context_menu, (void *) (menu->load.rom_info.boot_override.cic ? menu->load.rom_info.boot_override.cic_type : ROM_CIC_TYPE_AUTOMATIC));
}

static int get_save_choice (menu_t *menu) {
    return find_choice(&set_save_type_context_menu, (void *) (menu->load.rom_info.boot_override.save ? menu->load.rom_info.boot_override.save_type : SAVE_TYPE_AUTOMATIC));
}

static int get_tv_choice (menu_t *menu) {
    return find_choice(&set_tv_type_context_menu, (void *) (menu->load.rom_info.boot_override.tv ? menu->load.rom_info.boot_override.tv_type : ROM_TV_TYPE_AUTOMATIC));
}

static component_context_menu_t set_virtual_pak_menu = { .get_default_selection = get_virtual_pak, .list = {
    { .text = "My own pak", .action = set_virtual_pak, .arg = (void *) (0) },
    { .text = "Virtual pak 1", .action = set_virtual_pak, .arg = (void *) (1) },
    { .text = "Virtual pak 2", .action = set_virtual_pak, .arg = (void *) (2) },
    { .text = "Virtual pak 3", .action = set_virtual_pak, .arg = (void *) (3) },
    { .text = "Virtual pak 4", .action = set_virtual_pak, .arg = (void *) (4) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void set_menu_next_mode (menu_t *menu, void *arg) {
    menu_mode_t next_mode = (menu_mode_t) (arg);
    menu->next_mode = next_mode;
}

static void open_manual (menu_t *menu, void *arg) {
    view_manual_viewer_open(menu, path_clone(manual));
}

/** Get the disk that the game was started with last, if it is still there. */
static path_t *known_disk (const char *rom_path) {
    const char *known = disk_pairs_get_disk(rom_path);
    path_t *path = known ? path_create(known) : NULL;
    disk_info_t disk;
    if (path && disk_info_load_label(path, &disk) == DISK_OK && disk_library_game_fits(rom_path, &disk)) {
        return path;
    }
    path_free(path);
    return NULL;
}

/** Look for an expansion disk that works with this game, a bit per frame. */
static void find_disk (menu_t *menu) {
    const char *rom_path = path_get(menu->load.rom_path);
    switch (find_disk_step) {
        case FIND_DISK_DONE:
            break;
        case FIND_DISK_KNOWN:
            if (!disk_match_game_title(menu->load.rom_info.game_code) || !flashcart_has_feature(FLASHCART_FEATURE_64DD)) {
                find_disk_step = FIND_DISK_DONE;
                break;
            }
            disk_path = known_disk(rom_path);
            rom_size = file_get_size((char *)rom_path);
            disks_seen = 0;
            find_disk_step = disk_path ? FIND_DISK_DONE : FIND_DISK_SEARCH;
            break;
        case FIND_DISK_SEARCH:
            if (disk_library_poll(menu->storage_prefix, DISK_LIBRARY_BACKGROUND_US)) {
                find_disk_step = FIND_DISK_DONE;
            }
            // Offer a disk as soon as there is one, a better one may still replace it.
            if (disk_library_disk_count() != disks_seen || find_disk_step == FIND_DISK_DONE) {
                disks_seen = disk_library_disk_count();
                bool perfect;
                const char *found = disk_library_find_disk(menu->load.rom_info.game_code, menu->load.rom_info.version, rom_size, &perfect);
                if (perfect) {
                    find_disk_step = FIND_DISK_DONE;
                }
                path_free(disk_path);
                disk_path = found ? path_create(found) : NULL;
            }
            break;
    }
}

static void start_with_disk (menu_t *menu) {
    path_free(menu->load.disk_path);
    menu->load.disk_path = path_clone(disk_path);
    menu->load_pending.disk_file = true;
    menu->next_mode = MENU_MODE_LOAD_DISK;
}

/** Why this game can't have the panel now, or NULL. */
static const char *get_in_game_panel_obstacle (menu_t *menu) {
    const char *obstacle = suspend_get_obstacle(menu->load.rom_info.game_code, file_get_size(path_get(menu->load.rom_path)));
    if (obstacle) {
        return obstacle;
    }
    if (menu->load.rom_info.settings.cheats_enabled) {
        return "It is off while cheats are on.";
    }
    if (menu->load.rom_info.settings.mod[0]) {
        return "It is off while a mod is on.";
    }
    return NULL;
}

static void set_in_game_panel (menu_t *menu, void *arg) {
    bool enabled = (bool) (arg);
    if (enabled && suspend_is_impossible_game(menu->load.rom_info.game_code)) {
        notice = get_in_game_panel_obstacle(menu);
        return;
    }
    rom_err_t err = rom_config_setting_set_in_game_panel(menu->load.rom_path, &menu->load.rom_info, enabled);
    if (err != ROM_OK) {
        menu_show_error(menu, convert_error_message(err));
        return;
    }
    refresh_display_text_only(menu);
    if (!enabled) {
        return;
    }
    notice = get_in_game_panel_obstacle(menu);
    if (!notice && !suspend_is_tested_game(menu->load.rom_info.game_code, menu->load.rom_info.version)) {
        notice = suspend_is_suspendable_game(menu->load.rom_info.game_code, menu->load.rom_info.version)
            ? "This game only had a short test with it.\n\nIf it stops or looks wrong, turn this off again."
            : "This game wasn't tested with it, and Suspend is experimental.\nSave in the game too.\n\nIf it stops or looks wrong, turn this off again.";
    }
}

static int get_in_game_panel_choice (menu_t *menu) {
    return menu->load.rom_info.settings.in_game_panel;
}

static component_context_menu_t set_in_game_panel_menu = { .get_default_selection = get_in_game_panel_choice, .list = {
    { .text = "Off", .action = set_in_game_panel, .arg = (void *) (false) },
    { .text = "On: hold R + Z + Start", .action = set_in_game_panel, .arg = (void *) (true) },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void show_rom_info (menu_t *menu, void *arg) {
    show_extra_info_message = true;
}

static component_context_menu_t advanced_menu = { .list = {
    { .text = "TV type ▶", .submenu = &set_tv_type_context_menu },
    { .text = "Save type ▶", .submenu = &set_save_type_context_menu },
    { .text = "CIC type ▶", .submenu = &set_cic_type_context_menu },
    { .text = "Menu in the game ▶", .submenu = &set_in_game_panel_menu },
    { .text = "ROM information", .action = show_rom_info },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

/** What A does. A state that was already used is only in the options. */
static bool goes_on_first (void) {
    return suspended.found && !suspended.used;
}

static void find_suspended (menu_t *menu) {
    knows_suspended = true;
    game_save_t save;
    bool has_save = cart_load_get_save(menu, &save);
    suspended = suspended_game_find(&menu->load.rom_info, has_save ? &save : NULL);
    // The panel brings the state back, so whatever stops the panel stops this too
    suspended.found = suspended.found && !get_in_game_panel_obstacle(menu);
}

/** Whatever depends on it must not use the one of the last game. */
static void need_suspended (menu_t *menu) {
    if (!knows_suspended) {
        find_suspended(menu);
    }
}

static void format_suspended (const char *before, char *out, size_t size) {
    struct tm tm;
    char date[32];
    time_text_date(localtime_r(&suspended.when, &tm), false, date, sizeof(date));
    snprintf(out, size, "%s %s", before, date);
}

/** For the page. Empty if there is nothing to say. */
static void describe_place (char *out, size_t size) {
    out[0] = '\0';
    if (goes_on_first()) {
        format_suspended("Suspended", out, size);
    } else if (!suspended.used && suspended.damaged) {
        snprintf(out, size, "Your place is damaged");
    } else if (!suspended.used && suspended.other_version) {
        snprintf(out, size, "Can't continue: other menu version");
    } else if (!suspended.used && suspended.other_file) {
        snprintf(out, size, "Suspended with another ROM file");
    }
}

static bool has_no_panel (menu_t *menu) {
    const typeof(menu->load.rom_info.settings) *settings = &menu->load.rom_info.settings;
    return settings->in_game_panel && (settings->cheats_enabled || settings->mod[0]);
}

static void start_from_beginning (menu_t *menu, void *arg) {
    goes_on = false;
    menu->load_pending.rom_file = true;
}

static bool uses_pak (menu_t *menu) {
    bool present = false;
    JOYPAD_PORT_FOREACH (port) {
        present = present || pak_io_is_present(port);
    }
    return present && menu->load.rom_info.features.controller_pak;
}

static void go_on (menu_t *menu, void *arg) {
    if (!go_on_warning) {
        go_on_warning = suspended_game_get_warning(&suspended, uses_pak(menu));
        if (go_on_warning) {
            return;
        }
    }
    go_on_warning = NULL;
    goes_on = true;
    menu->load_pending.rom_file = true;
}

static void start_or_go_on (menu_t *menu, void *arg) {
    need_suspended(menu);
    if (goes_on_first()) {
        go_on(menu, NULL);
    } else {
        start_from_beginning(menu, NULL);
    }
}

/** Filled in when it opens, with only what this game has. */
static component_context_menu_t options_menu = { .row_selected = -1, .list = { [OPTIONS_MAX] = COMPONENT_CONTEXT_MENU_LIST_END } };

static void add_option (const char *text, void (*action) (menu_t *menu, void *arg), void *arg, component_context_menu_t *submenu) {
    int row = options_menu.row_count++;
    options_menu.list[row].text = text;
    options_menu.list[row].action = action;
    options_menu.list[row].arg = arg;
    options_menu.list[row].submenu = submenu;
    options_menu.list[row + 1].text = NULL;
}

static bool find_older_saves (menu_t *menu) {
    save_history_t history;
    return cart_load_get_save(menu, &game_save) && save_history_list(&game_save, &history);
}

static void open_older_saves (menu_t *menu, void *arg) {
    older_saves_open(menu, &game_save, page_title, MENU_MODE_LOAD_ROM);
}

static void open_take_save (menu_t *menu, void *arg) {
    take_save_open(menu, cart_load_get_save_path, &game_save, page_title, MENU_MODE_LOAD_ROM);
}

/* A look shows the page as buttons, with the text behind one of them. */
#define BUTTONS_MAX (5)     // As many as fit, see look_screens.c
static struct {
    const char *text[BUTTONS_MAX];
    void (*action[BUTTONS_MAX]) (menu_t *menu, void *arg);
    void *arg[BUTTONS_MAX];
    int count;
    int selected;
} buttons;
static int library_game = -1;
static bool shows_text = false;

static void add_button (const char *text, void (*action) (menu_t *menu, void *arg), void *arg) {
    buttons.text[buttons.count] = text;
    buttons.action[buttons.count] = action;
    buttons.arg[buttons.count++] = arg;
}

static void button_play_with_disk (menu_t *menu, void *arg) {
    start_with_disk(menu);
}

static void button_show_text (menu_t *menu, void *arg) {
    shows_text = true;
    sound_play_effect(SFX_ENTER);
}

static void button_open (menu_t *menu, void *arg) {
    sound_play_effect(SFX_ENTER);
    set_menu_next_mode(menu, arg);
}

/** The disk of a game can be found while the page is open. */
static void update_buttons (menu_t *menu) {
    static char start[48];
    view_load_rom_describe_start(start, sizeof(start), menu->load.rom_info.settings.mod[0], cached_cheats_on);
    buttons.count = 0;
    if (goes_on_first()) {
        add_button("Continue", go_on, NULL);
        add_button("Start from the beginning", start_from_beginning, NULL);
    } else {
        add_button(start, start_or_go_on, NULL);
    }
    add_button("Cheats and mods", button_open, (void *) (MENU_MODE_CHEATS));
    if (library_game >= 0 && !goes_on_first()) {    // Then there is only room for it in the options
        add_button("More like this", discover_open_similar, NULL);
    }
    add_button("About this game", button_show_text, NULL);
    if (disk_path) {
        // Last, so that no other button moves when it appears
        add_button("Play with 64DD disk", button_play_with_disk, NULL);
    } else if (manual) {
        add_button("Manual", open_manual, NULL);    // L opens it too
    }
    buttons.selected = buttons.selected < buttons.count ? buttons.selected : 0;
}

static void open_buttons (menu_t *menu) {
    library_game = library_index_find(path_get(menu->load.rom_path), menu->load.rom_info.check_code);
    is_favorite = find_favorite(menu) >= 0;
    buttons.selected = 0;
    shows_text = false;
}

/** Returns true if the buttons took the input. */
static bool process_buttons (menu_t *menu) {
    if (!look_is_active()) {
        return false;
    }
    if (shows_text) {
        if (menu->actions.back) {
            shows_text = false;
            sound_play_effect(SFX_EXIT);
            return true;
        }
        return false;
    }
    update_buttons(menu);
    remote_page_button(buttons.text[buttons.selected]);
    if (menu->actions.enter) {
        buttons.action[buttons.selected](menu, buttons.arg[buttons.selected]);
        return true;
    }
    if (menu->actions.go_up || menu->actions.go_down) {
        int next = buttons.selected + (menu->actions.go_down ? 1 : -1);
        if (next >= 0 && next < buttons.count) {
            buttons.selected = next;
            sound_play_effect(SFX_CURSOR);
        }
        return true;
    }
    return false;
}

/** Doesn't wait for the page to find it. */
static bool has_manual (menu_t *menu) {
    if (!manual && page_step < PAGE_MANUAL) {
        manual = find_manual(menu);
    }
    return manual;
}

static void open_options (menu_t *menu) {
    options_menu.row_count = 0;
    need_suspended(menu);
    static char go_back[48];
    if (goes_on_first()) {
        add_option("Start from the beginning", start_from_beginning, NULL, NULL);
    } else if (suspended.found) {
        format_suspended("Continue from", go_back, sizeof(go_back));
        add_option(go_back, go_on, NULL, NULL);
    }
    add_option(find_favorite(menu) < 0 ? "Add to favorites" : "Remove from favorites", toggle_favorite, NULL, NULL);
    if (discover_has_similar(menu)) {
        add_option("More like this", discover_open_similar, NULL, NULL);
    }
    if (has_manual(menu)) {
        add_option("Read the manual", open_manual, NULL, NULL);
    }
    if (disk_path) {
        // Otherwise Start opens them
        add_option("Cheats and mods", set_menu_next_mode, (void *) (MENU_MODE_CHEATS), NULL);
    }
    if (find_older_saves(menu)) {
        add_option("Older saves", open_older_saves, NULL, NULL);
    }
    if (rom_info_get_save_type(&menu->load.rom_info) != SAVE_TYPE_NONE && take_save_is_possible(menu, cart_load_get_save_path)) {
        add_option("Take a save from...", open_take_save, NULL, NULL);
    }
    if (menu->load.rom_info.features.controller_pak) {
        add_option("Controller Pak ▶", NULL, NULL, &set_virtual_pak_menu);
    }
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    add_option("Start with the console", set_autoload_type, NULL, NULL);
#endif
    add_option("Advanced ▶", NULL, NULL, &advanced_menu);
    ui_components_context_menu_show(&options_menu);
}

static size_t get_expected_save_size(rom_save_type_t save_type) {
    switch (save_type) {
        case SAVE_TYPE_EEPROM_4KBIT: return 512;
        case SAVE_TYPE_EEPROM_16KBIT: return 2 * 1024;
        case SAVE_TYPE_SRAM_256KBIT: return 32 * 1024;
        case SAVE_TYPE_SRAM_BANKED: return 96 * 1024;
        case SAVE_TYPE_SRAM_1MBIT: return 128 * 1024;
        case SAVE_TYPE_FLASHRAM_1MBIT: return 128 * 1024;
        case SAVE_TYPE_FLASHRAM_PKST2: return 128 * 1024;
        default: return 0;
    }
}

static bool get_save_file_path(menu_t *menu, char *out, size_t out_len) {
    if (!menu || !menu->load.rom_path || !out || out_len == 0) {
        return false;
    }

    path_t *save_path = cart_load_get_save_path(menu, players_current());

    snprintf(out, out_len, "%s", strip_fs_prefix(path_get(save_path)));
    path_free(save_path);
    return true;
}

static void format_recent_sessions (char *out, size_t out_len, const playtime_entry_t *pt) {
    if (out_len == 0) {
        return;
    }

    out[0] = '\0';

    if (!pt || pt->recent_sessions_count == 0) {
        return;
    }

    for (uint32_t i = 0; i < pt->recent_sessions_count; i++) {
        char when_buf[64];
        char dur_buf[64];

        time_t ended = pt->recent_sessions[i].ended_at;
        time_text_date(localtime(&ended), true, when_buf, sizeof(when_buf));
        time_text_duration(pt->recent_sessions[i].duration_seconds, dur_buf, sizeof(dur_buf));

        size_t used = strlen(out);
        if (used >= out_len - 1) {
            break;
        }

        snprintf(out + used, out_len - used, "%s%s, %s", i > 0 ? "\n" : "", when_buf, dur_buf);
    }
}

static void paragraph_builder_add_text(const char *text, size_t length) {
    const char *end = text + length;
    while (text < end) {
        const char *line_end = memchr(text, '\n', end - text);
        bool is_heading = *text == HEADING_MARK;
        text += is_heading;
        size_t line_length = (line_end ? line_end : end) - text;
        if (line_length > 0) {
            fonts_add(look_page_style(is_heading ? STL_YELLOW : STL_DEFAULT), text, line_length);
        }
        if (!line_end) {
            break;
        }
        rdpq_paragraph_builder_newline();
        text = line_end + 1;
    }
}

static void free_details_layout(void) {
    for (int i = 0; i < details_count; i++) {
        rdpq_paragraph_free(details_layout[i].part);
    }
    details_count = 0;
    if (facts_layout) {
        rdpq_paragraph_free(facts_layout);
        facts_layout = NULL;
    }
    free(details_text);
    details_text = NULL;
}

static int get_details_text_width(void) {
    return BOXART_X - 14 - (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL);
}

/** Adds a line with a label and a value. A long value continues below its first word. Nothing is added for an empty value. */
static void add_row (char *details, size_t size, const char *label, const char *value) {
    const int columns = (get_details_text_width() / GLYPH_WIDTH) - VALUE_COLUMN - 1;
    if (!value || !value[0]) {
        return;
    }

    // The letters of a look are not equally wide.
    bool with_tab = look_is_active();
    size_t used = strlen(details);
    used += with_tab ? snprintf(details + used, size - used, "%s\t", label) : snprintf(details + used, size - used, "%-*s", VALUE_COLUMN, label);
    while (used < size) {
        int length = strlen(value);
        const char *next = value + length;
        if (length > columns) {
            for (int i = columns; i > 0; i--) {
                if (value[i] == ' ') {
                    length = i;
                    next = value + i + 1;
                    break;
                }
            }
        }
        used += snprintf(details + used, size - used, "%.*s\n", length, value);
        if (!next[0] || used >= size) {
            break;
        }
        used += snprintf(details + used, size - used, with_tab ? "\t" : "%*s", VALUE_COLUMN, "");
        value = next;
    }
}

/** Lay out the next part of details_text. Returns false after the last one. */
static bool lay_out_next_part (void) {
    if (!details_text) {
        return false;
    }
    size_t length = strlen(details_rest);
    bool has_memory = length == 0 || memory_is_free(DETAILS_PART_BYTES);
    if (length == 0 || details_count == DETAILS_PARTS || !has_memory) {
        free(details_text);
        details_text = NULL;
        details_memory = has_memory ? 0 : memory_left();
        return false;
    }

    size_t size = length;
    if (size > DETAILS_PART_CHARS) {
        // End after a line, or after a word of a very long one.
        size = DETAILS_PART_CHARS;
        while (size > 0 && details_rest[size - 1] != '\n') {
            size--;
        }
        for (size = size ? size : DETAILS_PART_CHARS; size < length && details_rest[size - 1] != '\n' && details_rest[size - 1] != ' '; size++);
    }

    static int16_t tabstops[] = { VALUE_COLUMN * GLYPH_WIDTH, 0 };
    fonts_begin(
        &(rdpq_textparms_t) { .width = get_details_text_width(), .wrap = WRAP_WORD, .line_spacing = TEXT_LINE_SPACING_ADJUST, .tabstops = tabstops }
    );
    paragraph_builder_add_text(details_rest, size);
    if (size == length) {
        rdpq_paragraph_builder_newline();
    }
    rdpq_paragraph_t *part = fonts_end();
    int y = 0;
    if (details_count == 0) {
        details_ascent = -part->bbox.y0;
    } else {
        y = details_layout[details_count - 1].y + details_layout[details_count - 1].height;
    }
    details_layout[details_count].part = part;
    details_layout[details_count].y = y;
    details_layout[details_count].height = part->advance_y;
    details_count++;
    details_rest += size;

    int hidden_height = y + part->advance_y - (TEXT_LINES * LINE_HEIGHT);
    details_max_scroll = hidden_height > 0 ? ((hidden_height + LINE_HEIGHT - 1) / LINE_HEIGHT) * LINE_HEIGHT : 0;
    return true;
}

/** Adds as many whole entries of a list such as "Action,Shooter" as fit on the line. */
static void add_list_fact (char *facts, size_t size, const char *list) {
    char line[FACT_CHARS + 1] = "";
    size_t used = 0;
    while (*list) {
        size_t length = strcspn(list, ",");
        if (used + (used ? 2 : 0) + length > FACT_CHARS) {
            break;
        }
        if (strncmp(list, "Miscellaneous,", 14) == 0) {
            list += 14 + strspn(list + 14, " ");
            continue;
        }
        used += snprintf(line + used, sizeof(line) - used, "%s%.*s", used ? ", " : "", (int)length, list);
        list += length;
        list += strspn(list, ", ");
    }
    if (used) {
        size_t facts_used = strlen(facts);
        snprintf(facts + facts_used, size - facts_used, "%s\n", line);
    }
}

static void set_page_title (menu_t *menu) {
    if (menu->load.rom_info.metadata.name[0]) {
        snprintf(page_title, sizeof(page_title), "%s", menu->load.rom_info.metadata.name);
        return;
    }
    game_name_from_file(rom_filename ? rom_filename : "", page_title, sizeof(page_title));
}

void view_load_rom_describe_start (char *out, size_t size, bool mod, int cheats) {
    size_t used = snprintf(out, size, "Play%s", mod ? " with mod" : "");
    // The buttons of a look have less room.
    const char *before = !mod ? " with" : look_is_active() ? "," : " and";
    if (cheats > 0) {
        snprintf(out + used, size - used, "%s %d cheat%s", before, cheats, cheats == 1 ? "" : "s");
    } else if (cheats < 0) {
        snprintf(out + used, size - used, "%s cheats", before);
    }
}

/** What the player chose for this game. */
static void add_chosen_fact (const char *text) {
    for (int line = 1; *text; line++) {
        size_t length = strlen(text);
        if (length > FACT_CHARS && line < CHOSEN_LINES) {
            for (length = FACT_CHARS; length > 0 && text[length] != ' '; length--);
            length = length ? length : FACT_CHARS;
        }
        fonts_add(look_page_style(STL_YELLOW), text, length);
        rdpq_paragraph_builder_newline();
        text += length;
        text += *text == ' ';
    }
}

/** Leaves the text alone if the game doesn't use one. */
static void format_virtual_pak (menu_t *menu, char *out, size_t size) {
    if (menu->load.rom_info.features.controller_pak && get_virtual_pak(menu) > 0) {
        snprintf(out, size, "Virtual pak %u", (uint8_t)get_virtual_pak(menu));
    }
}

static void lay_out_facts (menu_t *menu, const char *players, const char *release_year) {
    const typeof(menu->load.rom_info.metadata) *metadata = &menu->load.rom_info.metadata;
    char facts[512] = "";
    if (players[0]) {
        snprintf(facts, sizeof(facts), "%s player%s\n", players, strcmp(players, "1") == 0 ? "" : "s");
    }
    add_list_fact(facts, sizeof(facts), metadata->genre);
    const char *maker = metadata->developer[0] ? metadata->developer : metadata->author;
    snprintf(facts + strlen(facts), sizeof(facts) - strlen(facts), "%s%s%s%s", release_year, release_year[0] ? "\n" : "", maker, maker[0] ? "\n" : "");

    fonts_begin(
        &(rdpq_textparms_t) {
            .width = VISIBLE_AREA_X1 - TEXT_MARGIN_HORIZONTAL - BOXART_X,
            .height = (FACTS_MAX + 1) * LINE_HEIGHT,
            .wrap = WRAP_ELLIPSES,
        }
    );
    const typeof(menu->load.rom_info.settings) *settings = &menu->load.rom_info.settings;
    add_chosen_fact(settings->mod);
    if (has_no_panel(menu)) {
        add_chosen_fact("No menu in the game");
    }
    char place[48];
    describe_place(place, sizeof(place));
    add_chosen_fact(place);
    char pak[16] = "";
    format_virtual_pak(menu, pak, sizeof(pak));
    add_chosen_fact(pak);
    if (facts[0]) {
        paragraph_builder_add_text(facts, strlen(facts));
    }
    if (menu->load.rom_info.features.expansion_pak == EXPANSION_PAK_REQUIRED && !is_memory_expanded()) {
        fonts_add(look_page_style(STL_ORANGE), "Needs Expansion Pak", 19);
        rdpq_paragraph_builder_newline();
    }
    if (players_shown_name()) {
        // "Playing as" doesn't fit next to a long name.
        fonts_add(look_page_style(STL_YELLOW), players_shown_name(), strlen(players_shown_name()));
        rdpq_paragraph_builder_newline();
    }
    fonts_add(look_page_style(STL_GRAY), cached_last_played_buf, strlen(cached_last_played_buf));
    if (cached_total_buf[0]) {
        rdpq_paragraph_builder_newline();
        fonts_add(look_page_style(STL_GRAY), cached_total_buf, strlen(cached_total_buf));
    }
    if (find_favorite(menu) >= 0) {
        rdpq_paragraph_builder_newline();
        fonts_add(look_page_style(STL_GREEN), "Favorite", 8);
    }
    facts_layout = fonts_end();
}

static size_t get_details_size (menu_t *menu) {
    const typeof(menu->load.rom_info.metadata) *metadata = &menu->load.rom_info.metadata;
    const char *texts[] = {
        format_rom_description(menu), metadata->hook, metadata->why_play, metadata->vibe, metadata->notable, metadata->context,
        metadata->play_curator_note, metadata->warnings, metadata->museum_card, metadata->trivia_museum, metadata->oddities,
        metadata->design_quirks, metadata->discovery_prompts, metadata->curator, metadata->museum, metadata->trivia, metadata->reception,
    };
    size_t size = DETAILS_OTHER_CHARS;
    for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
        size += strlen(texts[i]);
    }
    return size;
}

static void write_details_text(menu_t *menu) {
    if (!menu) {
        return;
    }

    free_details_layout();

    set_page_title(menu);
    char virtual_pak[128];
    char age_rating[16];
    char release_year[16];
    char players[24];
    char save_path[512];

    virtual_pak_describe(menu, virtual_pak, sizeof(virtual_pak));

    if (menu->load.rom_info.metadata.age_rating >= 0) {
        snprintf(age_rating, sizeof(age_rating), "%d+", (int)menu->load.rom_info.metadata.age_rating);
    } else {
        age_rating[0] = '\0';
    }

    if (menu->load.rom_info.metadata.release_year >= 0) {
        snprintf(release_year, sizeof(release_year), "%d", (int)menu->load.rom_info.metadata.release_year);
    } else {
        release_year[0] = '\0';
    }

    if ((menu->load.rom_info.metadata.players_min > 0) && (menu->load.rom_info.metadata.players_max > 0)) {
        if (menu->load.rom_info.metadata.players_min == menu->load.rom_info.metadata.players_max) {
            snprintf(players, sizeof(players), "%d", (int)menu->load.rom_info.metadata.players_max);
        } else if (menu->load.rom_info.metadata.players_max >= 99) {
            snprintf(players, sizeof(players), "%d+", (int)menu->load.rom_info.metadata.players_min);
        } else {
            snprintf(players, sizeof(players), "%d-%d",
                     (int)menu->load.rom_info.metadata.players_min,
                     (int)menu->load.rom_info.metadata.players_max);
        }
    } else if (menu->load.rom_info.metadata.players_max > 0) {
        snprintf(players, sizeof(players), "%d", (int)menu->load.rom_info.metadata.players_max);
    } else {
        players[0] = '\0';
    }

    rom_save_type_t effective_save_type = rom_info_get_save_type(&menu->load.rom_info);
    bool save_expected = (effective_save_type != SAVE_TYPE_NONE);
    bool supports_cpak = menu->load.rom_info.features.controller_pak;
    if (save_expected && get_save_file_path(menu, save_path, sizeof(save_path))) {
        if (players_get(players_current())->folder[0]) {
            // The folder has a code in its name that tells nobody anything.
            char name[256];
            snprintf(name, sizeof(name), "%s", file_basename(save_path));
            snprintf(save_path, sizeof(save_path), "%s, with the saves of %s", name, players_get(players_current())->name);
        }
    } else {
        snprintf(save_path, sizeof(save_path), "N/A");
    }

    const typeof(menu->load.rom_info.metadata) *metadata = &menu->load.rom_info.metadata;
    char genre[sizeof(metadata->genre) + 32];
    char modes[sizeof(metadata->modes) + 32];
    rom_metadata_format_list(genre, sizeof(genre), metadata->genre);
    rom_metadata_format_list(modes, sizeof(modes), metadata->modes);

    lay_out_facts(menu, players, release_year);

    const size_t details_size = get_details_size(menu);
    char *details = malloc(details_size);
    details_memory = details ? 0 : memory_left();
    if (!details) {
        return;
    }
    details[0] = '\0';
    if (format_rom_description(menu)[0]) {
        snprintf(details, details_size, "%s", format_rom_description(menu));
        size_t end = strlen(details);
        while (end > 0 && (details[end - 1] == '\n' || details[end - 1] == '\r')) {
            end--;
        }
        snprintf(details + end, details_size - end, "\n\n");
    }
    append_detail_section(details, details_size, "In short", menu->load.rom_info.metadata.hook);
    append_detail_section(details, details_size, "Why play", menu->load.rom_info.metadata.why_play);
    append_detail_section(details, details_size, "Vibe", menu->load.rom_info.metadata.vibe);
    append_detail_section(details, details_size, "Notable", menu->load.rom_info.metadata.notable);
    append_detail_section(details, details_size, "Context", menu->load.rom_info.metadata.context);
    append_detail_section(details, details_size, "Curator's note", menu->load.rom_info.metadata.play_curator_note);
    append_detail_section(details, details_size, "Warnings", menu->load.rom_info.metadata.warnings);
    append_detail_section(details, details_size, "Museum card", menu->load.rom_info.metadata.museum_card);
    append_detail_section(details, details_size, "Museum trivia", menu->load.rom_info.metadata.trivia_museum);
    append_detail_section(details, details_size, "Oddities", menu->load.rom_info.metadata.oddities);
    if (menu->load.rom_info.features.controller_pak && menu->load.rom_info.settings.virtual_pak_enabled) {
        append_detail_section(details, details_size, "Virtual pak",
            "The game saves on the real Controller Pak in controller 1. The menu keeps your own saves on the SD card and puts them back when you return, so leave the Controller Pak in.");
    }
    append_detail_section(details, details_size, "Design quirks", menu->load.rom_info.metadata.design_quirks);
    append_detail_section(details, details_size, "Things to try", menu->load.rom_info.metadata.discovery_prompts);
    append_detail_section(details, details_size, "Curator", menu->load.rom_info.metadata.curator);
    append_detail_section(details, details_size, "Museum", menu->load.rom_info.metadata.museum);
    size_t trivia_start = strlen(details);
    append_detail_section(details, details_size, "Trivia", menu->load.rom_info.metadata.trivia);
    facts_hide_marks(details + trivia_start);
    append_detail_section(details, details_size, "Reception", menu->load.rom_info.metadata.reception);
    snprintf(details + strlen(details), details_size - strlen(details), "%cDetails\n", HEADING_MARK);
    add_row(details, details_size, "Genre:", genre);
    add_row(details, details_size, "Modes:", modes);
    add_row(details, details_size, "Series:", metadata->series);
    add_row(details, details_size, "Developer:", metadata->developer);
    add_row(details, details_size, "Publisher:", metadata->author);
    add_row(details, details_size, "Rating:", metadata->esrb_age_rating != ROM_ESRB_AGE_RATING_NONE ?
        format_esrb_age_rating(metadata->esrb_age_rating) : age_rating);
    add_row(details, details_size, "File:", rom_filename);
    const char *tv_type = format_rom_tv_type(rom_info_get_tv_type(&menu->load.rom_info));
    add_row(details, details_size, "TV region:", strcmp(tv_type, "Unknown") == 0 ? "" : tv_type);
    if (menu->load.rom_info.features.expansion_pak != EXPANSION_PAK_NONE) {
        add_row(details, details_size, "Expansion Pak:", format_rom_expansion_pak_info(menu->load.rom_info.features.expansion_pak));
    }
    add_row(details, details_size, "Rumble Pak:", menu->load.rom_info.features.rumble_pak ? "Supported" : "");
    add_row(details, details_size, "Transfer Pak:", menu->load.rom_info.features.transfer_pak ? "Supported" : "");
    add_row(details, details_size, "Controller Pak:", supports_cpak ? virtual_pak : "");
    if (save_expected) {
        add_row(details, details_size, "Save type:", format_rom_save_type(effective_save_type, false));
        add_row(details, details_size, "Save file:", save_path);
        add_row(details, details_size, "Saved:", cached_save_modified_buf);
        add_row(details, details_size, "Problem:", cached_save_problem_buf);
    }
    snprintf(details + strlen(details), details_size - strlen(details), "\n");
    append_detail_section(details, details_size, "Last sessions", cached_recent_sessions_buf);

    size_t length = strlen(details);
    while (length > 0 && details[length - 1] == '\n') {
        details[--length] = '\0';
    }
    details_text = details;
    details_rest = details;
}

static void rebuild_details_layout(menu_t *menu) {
    write_details_text(menu);
    while (lay_out_next_part());
    if (details_scroll_target > details_max_scroll) {
        details_scroll = details_scroll_target = details_max_scroll;
    }
}

/** For the page of a look: "Dec 12", a tab, "1h 40m". */
static char short_sessions[96];
static bool is_played;

static void format_short_sessions (const playtime_entry_t *pt) {
    short_sessions[0] = '\0';
    for (uint32_t i = 0; pt && i < pt->recent_sessions_count && i < 3; i++) {
        time_t ended = pt->recent_sessions[i].ended_at;
        struct tm *tm = localtime(&ended);
        char month[8], length[20];
        if (!tm || date_text(month, sizeof(month), "%b", tm) == 0) {
            continue;
        }
        time_text_duration(pt->recent_sessions[i].duration_seconds, length, sizeof(length));
        size_t used = strlen(short_sessions);
        snprintf(short_sessions + used, sizeof(short_sessions) - used, "%s %d\t%s\n", month, tm->tm_mday, length);
    }
}

static void refresh_playtime_info (menu_t *menu) {
    playtime_entry_t *pt = playtime_get_if_cached(&menu->playtime, path_get(menu->load.rom_path));
    format_short_sessions(pt);
    is_played = pt && pt->last_played > 0;
    if (pt) {
        cached_total_buf[0] = '\0';
        if (pt->total_seconds > 0) {
            char total[24];
            time_text_duration(pt->total_seconds, total, sizeof(total));
            snprintf(cached_total_buf, sizeof(cached_total_buf), "%s total", total);
        }
        time_text_last_played(pt->last_played, menu->current_time, cached_last_played_buf, sizeof(cached_last_played_buf));
        format_recent_sessions(cached_recent_sessions_buf, sizeof(cached_recent_sessions_buf), pt);
    } else {
        cached_total_buf[0] = '\0';
        time_text_last_played(0, 0, cached_last_played_buf, sizeof(cached_last_played_buf));
        cached_recent_sessions_buf[0] = '\0';
    }
}

static void refresh_save_info(menu_t *menu) {
    need_suspended(menu);
    refresh_playtime_info(menu);
    cached_save_problem_buf[0] = '\0';
    cached_save_modified_buf[0] = '\0';

    rom_save_type_t init_save_type = rom_info_get_save_type(&menu->load.rom_info);
    bool init_save_expected = (init_save_type != SAVE_TYPE_NONE);
    char init_save_path[512];
    if (init_save_expected && get_save_file_path(menu, init_save_path, sizeof(init_save_path))) {
        struct stat save_st;
        path_t *save_stat_path = path_init(menu->storage_prefix, init_save_path);
        bool save_stat_ok = file_get_details(path_get(save_stat_path), &save_st) && S_ISREG(save_st.st_mode);
        path_free(save_stat_path);

        size_t init_expected_size = get_expected_save_size(init_save_type);
        if (!save_stat_ok) {
            snprintf(cached_save_modified_buf, sizeof(cached_save_modified_buf), "Not yet");
        } else {
            if (init_expected_size > 0 && (size_t)save_st.st_size != init_expected_size) {
                snprintf(cached_save_problem_buf, sizeof(cached_save_problem_buf), "The save file has %lld bytes, not %u",
                         (long long)save_st.st_size, (unsigned int)init_expected_size);
            }
            time_t changed = save_st.st_mtime;
            time_text_date(localtime(&changed), true, cached_save_modified_buf, sizeof(cached_save_modified_buf));
        }
    }
}

static void refresh_manual_info(menu_t *menu) {
    path_free(manual);
    manual = find_manual(menu);
}

static void refresh_display_cache(menu_t *menu) {
    if (!menu) {
        return;
    }
    find_suspended(menu);
    refresh_save_info(menu);
    refresh_manual_info(menu);
    rebuild_details_layout(menu);
}

/** Lightweight refresh: only rebuilds the text layout without re-statting SD files. */
static void refresh_display_text_only(menu_t *menu) {
    if (!menu) {
        return;
    }
    rebuild_details_layout(menu);
}

static bool mod_is_rebuilt (menu_t *menu) {
    const char *mod = menu->load.rom_info.settings.mod;
    return mod[0] && rom_mod_is_rebuilt(menu->storage_prefix, menu->load.rom_info.check_code, mod, path_get(menu->load.rom_path));
}

/** Whether the player turned cheats on. The cheat engine lives in the memory of the Expansion Pak. */
static bool wants_cheats (menu_t *menu) {
    return is_memory_expanded() && menu->load.rom_info.settings.cheats_enabled && !skip_cheats;
}

/** The cheats for the next start, with the choice of the player. */
static cheat_loader_t *start_cheats (menu_t *menu) {
    path_t *path = path_clone(menu->load.rom_path), *ini_path = path_clone(menu->load.rom_path);
    path_ext_replace(path, "datel.txt");
    path_ext_replace(ini_path, "ini");
    cheat_loader_t *loader = cheat_loader_start(path_get(path), path_get(ini_path), menu->load.rom_info.game_code);
    path_free(path);
    path_free(ini_path);
    return loader;
}

/** It starts again when the page is shown. */
static void stop_counting_cheats (void) {
    cheat_loader_free(cheat_counter);
    cheat_counter = NULL;
}

static void finish_counting_cheats (void) {
    page_cheats = cheat_loader_finish(cheat_counter, &cheats_not_counted);
    cheat_counter = NULL;
    if (!cheats_not_counted) {
        cached_cheats_on = page_cheats ? page_cheats->count_on : 0;
    }
}

/**
 * Count the cheats that are on, a bit per frame. A large file takes a second, so only an open page does it, and nothing waits for it. The files can have changed since the choice, so that it has fewer cheats or none.
 */
static void count_cheats (menu_t *menu) {
    if (cached_cheats_on != CHEATS_UNKNOWN || cheats_not_counted) {
        return;
    }
    if (!cheat_counter) {
        if (mod_is_rebuilt(menu)) {
            cached_cheats_on = 0;
            return;
        }
        cheat_counter = start_cheats(menu);
    }
    uint32_t start = TICKS_READ();
    while (cheat_counter && cheat_loader_continue(cheat_counter)) {
        if (TICKS_SINCE(start) >= TICKS_FROM_MS(CHEATS_SLICE_MS)) {
            return;
        }
    }
    finish_counting_cheats();
}

/** The page could not be read, or the game could not be started from it. */
static void process_failure (menu_t *menu) {
    switch (load_failure_process(menu)) {
        case LOAD_FAILURE_RETRY:
            if (page_step == PAGE_FAILED) {
                open_page(menu);
            } else {
                skip_cheats = skip_cheats || cheats_have_failed;
                cached_cheats_on = skip_cheats ? 0 : cached_cheats_on;
                menu->load_pending.rom_file = true;
            }
            cheats_have_failed = false;
            break;
        case LOAD_FAILURE_BACK:
            goes_on = false;
            cheats_have_failed = false;
            if (page_step == PAGE_FAILED) {
                menu->next_mode = menu->load.back_mode ? menu->load.back_mode : MENU_MODE_BROWSER;
            }
            break;
        default:
            break;
    }
}

static unsigned int count_starts (menu_t *menu) {
    const playtime_entry_t *played = playtime_get_if_cached(&menu->playtime, path_get(menu->load.rom_path));
    return played ? played->play_count : 0;
}

static void process (menu_t *menu) {
    if (load_failure_is_shown()) {
        process_failure(menu);
        return;
    }
    if (ui_components_context_menu_process(menu, &options_menu)) {
        return;
    }
    if (show_extra_info_message || notice) {
        if (menu->actions.enter || menu->actions.back) {
            show_extra_info_message = false;
            notice = NULL;
            sound_play_effect(SFX_EXIT);
        }
        return;
    }

    if (go_on_warning) {
        if (menu->actions.enter) {
            go_on(menu, NULL);
        } else if (menu->actions.back) {
            go_on_warning = NULL;
            sound_play_effect(SFX_EXIT);
        }
        return;
    }

    if (process_buttons(menu)) {
        return;
    }
    if (menu->actions.enter) {
        start_or_go_on(menu, NULL);
    } else if (menu->actions.look && game_model_is_enabled(menu) && page_step == PAGE_DONE) {
        sound_play_effect(SFX_PICKUP);
        clip_player_close();
        wants_box = true;
    } else if (menu->actions.settings && disk_path) {
        start_with_disk(menu);
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->load.back_mode ? menu->load.back_mode : MENU_MODE_BROWSER;
    } else if (menu->actions.settings) {
        sound_play_effect(SFX_ENTER);
        menu->next_mode = MENU_MODE_CHEATS;
    } else if (menu->actions.lz_context && has_manual(menu)) {
        open_manual(menu, NULL);
    } else if (menu->actions.options) {
        open_options(menu);
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.go_right) {
        iterate_metadata_image(menu, 1);
    } else if (menu->actions.go_left) {
        iterate_metadata_image(menu, -1);
    } else if (menu->actions.go_down || menu->actions.go_up) {
        int step = menu->actions.go_fast ? (TEXT_LINES / 2) * LINE_HEIGHT : LINE_HEIGHT;
        if (abs(details_scroll_target - details_scroll) < step) {
            int target = details_scroll_target + (menu->actions.go_down ? step : -step);
            details_scroll_target = target < 0 ? 0 : (target > details_max_scroll ? details_max_scroll : target);
        }
    }
}

static void update_scroll (void) {
    int distance = details_scroll_target - details_scroll;
    int step = abs(distance) / 4;
    step = step < SCROLL_SPEED ? SCROLL_SPEED : step;
    if (abs(distance) <= step) {
        details_scroll = details_scroll_target;
    } else {
        details_scroll += distance > 0 ? step : -step;
    }
}

/** Until the box art is loaded, the cover from the grid takes its place. */
static void draw_art (void) {
    int x, y, width, height;
    ui_components_boxart_get_area(boxart, &x, &y, &width, &height);

    bool loaded = boxart && boxart->image;
    surface_t *image = loaded ? boxart->image : ui_components_cover_move_get_image();
    bool moving = false;
    art_area = (component_rect_t) { 0 };
    if (image) {
        art_area = loaded ? (component_rect_t) { x, y, width, height } : ui_components_boxart_get_cover_area(image);
        moving = ui_components_cover_move_update(&art_area);
    }

    if (image && (moving || !loaded)) {
        ui_components_image_draw_scaled(image, art_area);
    } else if (boxart) {
        ui_components_boxart_draw(boxart);
    }
    if (!moving) {
        clip_player_draw(x, y, width, height);
    }
}

static void draw_buttons (menu_t *menu) {
    char played[80];
    snprintf(played, sizeof(played), "%s%s%s", cached_last_played_buf, cached_total_buf[0] ? ", " : "", cached_total_buf);
    update_buttons(menu);
    char place[48], pak[16] = "";
    describe_place(place, sizeof(place));
    format_virtual_pak(menu, pak, sizeof(pak));
    char chosen[PLAYER_NAME_LENGTH + 64];
    const char *player = players_shown_name();
    snprintf(chosen, sizeof(chosen), "%s%s%s%s", player ? "Playing as " : "", player ? player : "", player && pak[0] ? ", " : "", pak);
    if (has_no_panel(menu)) {
        snprintf(chosen + strlen(chosen), sizeof(chosen) - strlen(chosen), "%sNo menu in the game", chosen[0] ? ", " : "");
    }
    art_area = look_draw_game(&(look_game_t) {
        .game = library_game,
        // Its own title comes with the texts from the card.
        .title = page_title[0] || library_game < 0 ? page_title : library_index_text(library_index_get(library_game)->title),
        .played = played,
        .sessions = is_played && !short_sessions[0] ? NULL : short_sessions,     // Then it shows when
        .is_favorite = is_favorite,
        .place = place,
        .chosen = chosen,
        .art = boxart ? boxart->image : NULL,
        .is_photo = metadata_image_filename_cache[current_metadata_image_index] != IMAGE_BOXART_FRONT,
        .buttons = buttons.text,
        .button_count = buttons.count,
        .button_selected = buttons.selected,
    });
    look_draw_actions("A: Choose|B: Back|R: Options");
    if (game_model_is_enabled(menu)) {
        look_draw_actions("Z: Pick up");
    }
    if (manual) {
        look_draw_actions("L: Manual");
    }
    if (has_other_image()) {
        look_draw_actions("◀ ▶: Pictures");
    }
    if (load_failure_is_shown()) {
        load_failure_draw();
    }
    ui_components_context_menu_draw(&options_menu);
}

static void draw_actions (menu_t *menu) {
    char start[48];
    view_load_rom_describe_start(start, sizeof(start), menu->load.rom_info.settings.mod[0], cached_cheats_on);
    if (goes_on_first()) {
        snprintf(start, sizeof(start), "Continue");
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: %s\nB: Back%s\n", start, manual ? " | L: Manual" : "");
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
        "Start: %s\n"
        "%s%sR: Options\n",
        disk_path ? "Play with 64DD disk" : "Cheats and mods",
        has_other_image() ? "◀ ▶: Pictures | " : "",
        game_model_is_enabled(menu) ? "Z: Pick up | " : ""
    );
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    bool with_buttons = look_is_active() && !shows_text && !show_extra_info_message && !notice && !go_on_warning;
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    with_buttons = with_buttons && !(menu->load_pending.rom_file && menu->settings.loading_progress_bar_enabled);
#endif
    if (with_buttons) {
        look_begin_screen(LOOK_GAME);
    }
    ui_components_background_draw();
    if (with_buttons) {
        ui_components_layout_draw();
        draw_buttons(menu);
        canvas_show();
        return;
    }
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    if (menu->load_pending.rom_file && menu->settings.loading_progress_bar_enabled) {
        ui_components_launch_draw(0.0f, page_title, NULL);
    } else {
#endif
        ui_components_layout_draw();

        ui_components_title_draw(page_title);

        int base_x = VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL;
        int base_y = TEXT_Y;
        int text_width = get_details_text_width();

        int clip_y0 = base_y;
        int clip_y1 = base_y + (TEXT_LINES * LINE_HEIGHT);

        canvas_set_clip(base_x, clip_y0, base_x + text_width, clip_y1);
        for (int i = 0; i < details_count; i++) {
            int y = base_y - details_scroll + details_layout[i].y;
            if (y < clip_y1 && y + details_layout[i].height > clip_y0) {
                canvas_paragraph(details_layout[i].part, base_x, y + details_ascent, false);
            }
        }
        canvas_reset_clip();

        if (facts_layout) {
            canvas_paragraph(facts_layout, BOXART_X, TEXT_Y - facts_layout->bbox.y0, false);
        }
        if (details_max_scroll > 0) {
            int height = details_max_scroll + (TEXT_LINES * LINE_HEIGHT);
            ui_components_scrollbar_draw(BOXART_X - 12, clip_y0, 4, clip_y1 - clip_y0,
                (details_scroll * (height - 1)) / details_max_scroll, height, TEXT_LINES * LINE_HEIGHT);
        }

        if (!load_failure_is_shown()) {
            draw_actions(menu);
        }

        draw_art();

        if (load_failure_is_shown()) {
            load_failure_draw();
        }

        if (notice) {
            ui_components_messagebox_draw("%s\n\nA: OK", notice);
        }
        if (go_on_warning) {
            ui_components_messagebox_draw("%s", go_on_warning);
        }

        if (show_extra_info_message) {
            ui_components_messagebox_draw(
                "ROM information\n"
                "\n"
                "Endianness: %s\n"
                "Title: %.20s\n"
                "Game code: %c%c%c%c\n"
                "Media type: %s\n"
                "Variant: %s\n"
                "Version: %hhu\n"
                "Check code: 0x%016llX\n"
                "CIC: %s\n"
                "Boot address: 0x%08lX\n"
                "SDK version: %.1f%c\n"
                "Clock rate: %.2f MHz\n"
                "\n"
                "A: OK",
                format_rom_endianness(menu->load.rom_info.endianness),
                menu->load.rom_info.title,
                menu->load.rom_info.game_code[0], menu->load.rom_info.game_code[1], menu->load.rom_info.game_code[2], menu->load.rom_info.game_code[3],
                format_rom_media_type(menu->load.rom_info.category_code),
                format_rom_destination_market(menu->load.rom_info.destination_code),
                menu->load.rom_info.version,
                menu->load.rom_info.check_code,
                format_cic_type(rom_info_get_cic_type(&menu->load.rom_info)),
                menu->load.rom_info.boot_address,
                (menu->load.rom_info.libultra.version / 10.0f), menu->load.rom_info.libultra.revision,
                menu->load.rom_info.clock_rate
            );
        }

        ui_components_context_menu_draw(&options_menu);
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    }
#endif

    canvas_show();
}

static void draw_loader_progress(float progress, const char *message) {
    char title[sizeof(page_title) + ROM_MOD_NAME_LENGTH + 2];
    const char *mod = launching_mod;
    snprintf(title, sizeof(title), "%s%s%s", page_title, mod[0] ? ", " : "", mod);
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

        ui_components_launch_draw(progress, message ? message : title, boxart ? boxart->image : NULL);

        canvas_show();
    }
}

static bool shows_progress = true;

/** The state comes after the game and is part of the same progress. */
static void draw_step (float progress) {
    if (in_3d) {
        launch_scene_draw_progress(progress);
    } else {
        draw_loader_progress(progress, NULL);
    }
}

static void draw_progress (float progress) {
    if (shows_progress) {
        draw_step(goes_on ? progress * GAME_SHARE : progress);
    }
}

static void draw_state_progress (float progress) {
    if (shows_progress) {
        draw_step(GAME_SHARE + progress * (STATE_SHARE - GAME_SHARE));
    }
}

static const char *state_error_text (state_file_err_t err) {
    switch (err) {
        case STATE_FILE_ERR_OTHER_VERSION: return "The game was suspended with another version of the menu.\n\nYou can still start the game from the beginning.";
        case STATE_FILE_ERR_CARD: return "The game can't go on from your place.\n\nThe SD card can't be read or written.";
        case STATE_FILE_ERR_OTHER_FILE: return "The ROM file is not the one that you played.\n\nPut the old file back to continue, or start the game from the beginning.";
        default: return "Your place in the game is damaged.\n\nYou can still start the game from the beginning.";
    }
}

static void draw_pak_progress (float progress, const char *message) {
    if (in_3d) {
        launch_scene_draw_waiting(message);
    } else {
        draw_loader_progress(progress, message);
    }
}

/** For the cheat engine. NULL if there are none. Returns false if they can't be loaded. */
static bool load_cheats (menu_t *menu, uint32_t **codes) {
    *codes = NULL;
    if (!wants_cheats(menu) || mod_is_rebuilt(menu)) {
        return true;
    }
    if (cached_cheats_on == CHEATS_UNKNOWN) {
        cheat_counter = cheat_counter ? cheat_counter : start_cheats(menu);
        while (cheat_counter && cheat_loader_continue(cheat_counter)) {
            sound_poll_if_low();
            draw_pak_progress(0.0f, "Getting the cheats ready");
        }
        finish_counting_cheats();
    }
    if (!cheats_not_counted && cached_cheats_on > 0) {
        *codes = cheat_list_build(page_cheats);
        return *codes;
    }
    return !cheats_not_counted;
}

static void load (menu_t *menu) {
    debugf("Load ROM: load function called\n");
    if (player_get_problem()) {
        load_failure_show(player_get_problem(), false);
        return;
    }
    cart_load_err_t err;
    launching_mod = menu->load.rom_info.settings.mod;
    in_3d = launch_scene_start(menu, art_area);
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    shows_progress = menu->settings.loading_progress_bar_enabled;
#endif
    uint32_t *cheats;
    if (!load_cheats(menu, &cheats)) {
        launch_scene_end(false);
        cheats_have_failed = true;
        load_failure_show_question("The cheats can't be loaded.", "A: Start without cheats");
        return;
    }
    pak_err_t pak_err = virtual_pak_prepare_launch(menu, draw_pak_progress);
    if (pak_err != PAK_OK) {
        free(cheats);
        launch_scene_end(false);
        load_failure_show(pak_error_text(pak_err), true);
        return;
    }
    bool in_game_panel = (menu->load.rom_info.settings.in_game_panel || goes_on) && !get_in_game_panel_obstacle(menu);
    if (in_game_panel && !suspend_read_panel()) {
        free(cheats);
        launch_scene_end(false);
        load_failure_show("There is not enough memory for the menu in the game.\n\nTurn the N64 off and on again.", false);
        return;
    }
    err = cart_load_n64_rom_and_save(menu, draw_progress);

    if (err != CART_LOAD_OK) {
        free(cheats);
        launch_scene_end(false);
        menu->flashcart_err = FLASHCART_OK;
        load_failure_show_cart_error(err);
        return;
    }
    size_t rom_size = file_get_size(path_get(menu->load.rom_path));
    state_origin_t origin = { 0 };
    if (in_game_panel) {
        origin = suspended_game_get_origin(rom_size);
    }
    if (goes_on) {
        state_file_err_t state_err = suspended_game_load(&menu->load.rom_info, &origin.rom_file, draw_state_progress);
        if (state_err != STATE_FILE_OK) {
            free(cheats);
            // The flashcart must not write to the save of a game that doesn't start.
            flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
            cart_load_draw_end();
            launch_scene_end(false);
            if (state_err != STATE_FILE_ERR_CARD) {
                // It would fail again. Without it, the page offers to play from the beginning.
                suspended.found = false;
                suspended.other_version = (state_err == STATE_FILE_ERR_OTHER_VERSION);
                suspended.other_file = (state_err == STATE_FILE_ERR_OTHER_FILE);
                suspended.damaged = !suspended.other_version && !suspended.other_file;
                goes_on = false;
                rebuild_details_layout(menu);
            }
            load_failure_show(state_error_text(state_err), state_err == STATE_FILE_ERR_CARD);
            return;
        }
    }

    if (!launch_record(menu, menu->load.rom_path, NULL, BOOKKEEPING_TYPE_ROM)) {
        free(cheats);
        launch_scene_end(false);
        sector_cache_on_access(NULL);
        flashcart_set_next_boot_mode(FLASHCART_REBOOT_MODE_MENU);       // Without the save, a reset must not start the game
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
        load_failure_show_question(LAUNCH_RECORD_PROBLEM, "A: Start anyway");
        return;
    }
    cart_load_draw_end();

    menu->next_mode = MENU_MODE_BOOT;

    menu->boot_params->device_type = BOOT_DEVICE_TYPE_ROM;
    menu->boot_params->detect_cic_seed = rom_info_get_cic_seed(&menu->load.rom_info, &menu->boot_params->cic_seed);
    switch (rom_info_get_tv_type(&menu->load.rom_info)) {
        case ROM_TV_TYPE_PAL: menu->boot_params->tv_type = BOOT_TV_TYPE_PAL; break;
        case ROM_TV_TYPE_NTSC: menu->boot_params->tv_type = BOOT_TV_TYPE_NTSC; break;
        case ROM_TV_TYPE_MPAL: menu->boot_params->tv_type = BOOT_TV_TYPE_MPAL; break;
        default: menu->boot_params->tv_type = BOOT_TV_TYPE_PASSTHROUGH; break;
    }

    // The ROM of a mod may only exist since a moment ago.
    if (cheats && mod_is_rebuilt(menu)) {
        free(cheats);
        cheats = NULL;
    }
    menu->boot_params->cheat_list = cheats;

    menu->boot_params->in_game_panel = in_game_panel;
    menu->boot_params->go_on = goes_on;
    if (menu->boot_params->in_game_panel) {
#ifdef PANEL_AUTO
        panel_auto_stage(goes_on);
#endif
        need_suspended(menu);
        bool is_tested = suspend_is_suspendable_game(menu->load.rom_info.game_code, menu->load.rom_info.version);
        suspend_stage(rom_size, get_expected_save_size(rom_info_get_save_type(&menu->load.rom_info)), is_tested ? SUSPEND_TESTED : SUSPEND_EXPERIMENTAL, !goes_on && suspended.exists, &origin);
    }
}

#ifdef PANEL_AUTO
uint32_t view_load_rom_get_page (void) {
    if (page_step != PAGE_DONE || !knows_suspended) {
        return load_failure_is_shown() ? PANEL_AUTO_PAGE_FAILURE : 0;
    }
    return PANEL_AUTO_PAGE_DONE
        | (goes_on_first() ? PANEL_AUTO_PAGE_GOES_ON : 0)
        | (suspended.used ? PANEL_AUTO_PAGE_USED : 0)
        | (suspended.exists ? PANEL_AUTO_PAGE_EXISTS : 0)
        | (suspended.damaged ? PANEL_AUTO_PAGE_DAMAGED : 0)
        | ((suspended.other_version || suspended.other_file) ? PANEL_AUTO_PAGE_OTHER : 0)
        | (suspended.save_changed ? PANEL_AUTO_PAGE_NEWER_SAVE : 0)
        | (load_failure_is_shown() ? PANEL_AUTO_PAGE_FAILURE : 0)
        | ((go_on_warning || notice) ? PANEL_AUTO_PAGE_QUESTION : 0);
}
#endif

static void close_page (void) {
    path_free(page_rom);
    page_rom = NULL;
    page_step = PAGE_FAILED;
    knows_suspended = false;
    suspended = (suspended_game_t) { 0 };
    if (page_file) {
        fclose(page_file);
        page_file = NULL;
    }
    stop_counting_cheats();
    cheat_list_free(page_cheats);
    page_cheats = NULL;
    cached_cheats_on = 0;
    cheats_not_counted = cheats_have_failed = skip_cheats = false;
    rom_metadata_loader_free(metadata_loader);
    metadata_loader = NULL;
    ui_components_boxart_search_cancel(&boxart_search);
    boxart_is_searching = false;
    ui_components_boxart_free(boxart);
    boxart = NULL;
    page_title[0] = '\0';
    free_details_layout();
    invalidate_metadata_directory_cache();
    current_metadata_image_index = 0;
    metadata_images_scanned = false;
    boxart_retry_pending = false;
    details_max_scroll = 0;

    // Clear availability cache
    for (uint16_t i = 0; i < metadata_image_filename_cache_length; i++) {
        metadata_image_available[i] = false;
    }

    path_free(manual);
    manual = NULL;
}

void view_load_rom_stop_clip (void) {
    clip_player_close();
    // It starts again, but not next to the 3D box.
    clip_opened = game_viewer_is_open();
    opened_at = ui_clock_ticks();
}

static void deinit (menu_t *menu) {
    page_is_open = false;
    wants_box = false;
    stop_counting_cheats();
    clip_player_close();
    rom_preload_cancel();
    game_viewer_close();
    launch_scene_end(menu->next_mode == MENU_MODE_BOOT);
    path_free(disk_path);
    disk_path = NULL;
    details_scroll = details_scroll_target = 0;

    ui_components_cover_move_stop();
    bool to_grid = menu->next_mode == MENU_MODE_BROWSER ? view_browser_is_grid(menu)
        : menu->next_mode != MENU_MODE_DISCOVER && menu_is_tab(menu->next_mode) && list_view_is_grid(menu);
    if (to_grid && art_area.width > 0) {
        ui_components_cover_move_start(NULL, art_area);
    }

    // The browser still has this game selected, and may open it again. A manual always comes back.
    bool stays = menu->next_mode == MENU_MODE_BROWSER ? current_metadata_image_index == 0
        : menu->next_mode == MENU_MODE_MANUAL_VIEWER && is_memory_expanded();
    if (!stays) {
        close_page();
    }
}

/** For menu->load.rom_path. Everything that reads the card follows in continue_page. */
static void start_page (menu_t *menu) {
    close_page();
    page_rom = path_clone(menu->load.rom_path);
    rom_filename = path_last_get(menu->load.rom_path);
    refresh_playtime_info(menu);        // A look shows it before the rest of the page is loaded
    page_error = ROM_OK;
    page_step = PAGE_OPEN;
}

/** Returns true after an error, when the next step has no use. */
static bool page_failed (rom_err_t err) {
    page_error = err;
    if (err != ROM_OK) {
        page_step = PAGE_FAILED;
    }
    return err != ROM_OK;
}

/** One step. Returns true if it needs another one of the same kind. */
static bool run_page_step (menu_t *menu) {
    switch (page_step) {
        case PAGE_FAILED:
        case PAGE_DONE:
            return true;
        case PAGE_OPEN:
            page_file = rom_config_open_header(menu->load.rom_path);
            return page_failed(page_file ? ROM_OK : ROM_ERR_NO_FILE);
        case PAGE_HEADER: {
            FILE *file = page_file;
            page_file = NULL;
            return page_failed(rom_config_read_header(file, menu->load.rom_path, &menu->load.rom_info));
        }
        case PAGE_SETTINGS:
            rom_config_load_settings(menu->load.rom_path, &menu->load.rom_info);
            cached_cheats_on = wants_cheats(menu) ? CHEATS_UNKNOWN : 0;
            break;
        case PAGE_PLACE:
            find_suspended(menu);
            break;
        case PAGE_METADATA:
            metadata_loader = rom_metadata_loader_start(menu->load.rom_path, &menu->load.rom_info);
            break;
        case PAGE_TEXTS:
            // Up to 18 text files, each at least one SD command
            if (rom_metadata_loader_step(metadata_loader)) {
                return true;
            }
            rom_metadata_loader_free(metadata_loader);
            metadata_loader = NULL;
            break;
        case PAGE_IMAGE:
            // Each step looks in one place on the card
            if (!boxart) {
                if (!boxart_is_searching) {
                    rom_info_t *info = &menu->load.rom_info;
                    ui_components_boxart_search_start(&boxart_search, info->check_code, info->game_code, info->title, IMAGE_BOXART_FRONT);
                }
                boxart_is_searching = ui_components_boxart_search_continue(&boxart_search, menu->storage_prefix, &boxart);
                if (boxart_is_searching) {
                    return true;
                }
                boxart_retry_pending = (boxart == NULL);
            }
            break;
        case PAGE_OTHER_IMAGE:
            retry_boxart_load(menu);
            break;
        case PAGE_SAVE:
            refresh_save_info(menu);
            break;
        case PAGE_MANUAL:
            refresh_manual_info(menu);
            break;
        case PAGE_LAYOUT:
            if (!details_text) {
                write_details_text(menu);
                if (details_text) {
                    return true;
                }
            }
            if (lay_out_next_part()) {
                return true;
            }
            break;
    }
    return false;
}

static void continue_page (menu_t *menu) {
    static const char *const names[] = {
        [PAGE_OPEN] = "page_open", [PAGE_HEADER] = "page_header", [PAGE_SETTINGS] = "page_settings", [PAGE_PLACE] = "page_place", [PAGE_METADATA] = "page_metadata", [PAGE_TEXTS] = "page_texts",
        [PAGE_IMAGE] = "page_image", [PAGE_OTHER_IMAGE] = "page_other_image", [PAGE_SAVE] = "page_save",
        [PAGE_MANUAL] = "page_manual", [PAGE_LAYOUT] = "page_layout",
    };
    if (page_step == PAGE_FAILED || page_step == PAGE_DONE) {
        return;
    }
    sound_poll_if_low();
    remote_end_step("other");
    const char *name = names[page_step];
    bool again = run_page_step(menu);
    remote_end_step(name);
    if (!again) {
        page_step++;
    }
}

/** Steps for one frame that began at `start`. The settings can need a search of the whole folder, so they get a frame of their own. */
static void continue_page_for_frame (menu_t *menu, uint32_t start) {
    while (page_step != PAGE_FAILED && page_step != PAGE_DONE && TICKS_SINCE(start) < TICKS_FROM_MS(LOAD_SLICE_MS)) {
        continue_page(menu);
        if (page_step == PAGE_SETTINGS) {
            break;
        }
    }
}

static bool page_is_for (const char *path) {
    return page_rom && strcmp(path_get(page_rom), path) == 0;
}

void view_load_rom_prepare (menu_t *menu, const char *path) {
    if (!menu_frame_has_time()) {
        return;
    }
    if (page_is_for(path)) {
        continue_page(menu);
        return;
    }
    path_free(menu->load.rom_path);
    menu->load.rom_path = path_create(path);
    remote_end_step("other");
    start_page(menu);
    remote_end_step("page_start");
}

void view_load_rom_forget (menu_t *menu) {
    close_page();
    path_free(menu->load.rom_path);
    menu->load.rom_path = NULL;
    rom_filename = NULL;
}

bool view_load_rom_restore (menu_t *menu) {
    uint32_t start = TICKS_READ();
    if (!page_rom) {
        if (!menu->load.rom_path) {
            return true;
        }
        start_page(menu);
    }
    continue_page_for_frame(menu, start);
    return page_step == PAGE_FAILED || (page_step == PAGE_DONE && !(boxart && boxart->loading));
}

void view_load_rom_free_prepared (void) {
    if (!page_is_open) {
        close_page();
    }
}

static uint64_t selected = 0;           // Hash of the path of the game that a list has selected

bool view_load_rom_is_preparing (void) {
    return selected != 0 && is_memory_expanded() && !(page_rom && (page_step == PAGE_DONE || page_step == PAGE_FAILED));
}

void view_load_rom_prepare_selected (menu_t *menu, const char *path, bool wait) {
    static uint32_t selected_at = 0;

    if (menu->next_mode != menu->mode) {
        if (menu->next_mode != MENU_MODE_LOAD_ROM) {
            view_load_rom_forget(menu);
        }
        selected = 0;
        return;
    }

    uint64_t hash = path ? fnv1a64_str(path) : 0;
    if (hash != selected) {
        view_load_rom_forget(menu);
        selected = hash;
        selected_at = ui_clock_ticks();
    }
    // Two pages of text and pictures at once are too much without an Expansion Pak.
    if (path && !wait && !actions_will_repeat() && !menu->safe_start && is_memory_expanded() && !ui_components_background_is_busy() && ui_clock_ticks() - selected_at >= PREPARE_PAGE_TICKS
        && read_ahead_directory(path)) {
        view_load_rom_prepare(menu, path);
    }
}

// Without this, the next ROM opened from the browser would open this history or favorite item again.
static void forget_bookkeeping_item (menu_t *menu) {
    menu->load.load_history_id = -1;
    menu->load.load_favorite_id = -1;
}

/** Read what is needed to start the game. After an error, the message stays on the empty page. */
static void open_page (menu_t *menu) {
    if (page_step == PAGE_FAILED || !page_is_for(path_get(menu->load.rom_path))) {
        start_page(menu);
    }
    while (page_step >= PAGE_OPEN && page_step <= PAGE_SETTINGS) {
        continue_page(menu);
    }
    if (page_step == PAGE_FAILED) {
        menu->load_pending.rom_file = false;
        menu->load.rom_info.metadata.name[0] = '\0';     // Of the game before
        set_page_title(menu);
        bool missing = file_is_missing(path_get(menu->load.rom_path));
        load_failure_show(missing ? ERROR_TEXT_GAME_MISSING : convert_error_message(page_error), !missing);
    }
}

/** The game starts without its page, but the loading screen needs its name and box art. */
static void prepare_launch (menu_t *menu) {
    set_page_title(menu);
    if (!boxart) {
        boxart = ui_components_boxart_init(
            menu->storage_prefix,
            menu->load.rom_info.check_code,
            menu->load.rom_info.game_code,
            menu->load.rom_info.title,
            IMAGE_BOXART_FRONT
        );
    }
}

void view_load_rom_init (menu_t *menu) {
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    if (!menu->settings.rom_autoload_enabled) {
#endif
        if(menu->load.load_history_id != -1) {
            path_free(menu->load.rom_path);
            bookkeeping_item_t *item = &menu->bookkeeping.history_items[menu->load.load_history_id];
            view_load_rom_find_moved(menu, item);
            menu->load.rom_path = item->primary_path ? path_clone(item->primary_path) : NULL;
        } else if(menu->load.load_favorite_id != -1) {
            path_free(menu->load.rom_path);
            bookkeeping_item_t *item = &menu->bookkeeping.favorite_items[menu->load.load_favorite_id];
            view_load_rom_find_moved(menu, item);
            menu->load.rom_path = item->primary_path ? path_clone(item->primary_path) : NULL;
        } else if(menu->load.rom_path && path_has_value(menu->load.rom_path)) {
            // rom_path pre-set by caller (e.g. playtime view) — use it as-is.
        } else {
            path_free(menu->load.rom_path);
            if (menu->browser.entry && menu->browser.entry->path) {
                menu->load.rom_path = path_create(menu->browser.entry->path);
            } else if (menu->browser.entry) {
                menu->load.rom_path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
            } else {
                menu->load.rom_path = NULL;
            }
        }

        // From here on only the path counts. The lists can change while the page is open.
        forget_bookkeeping_item(menu);
        rom_filename = menu->load.rom_path ? path_last_get(menu->load.rom_path) : NULL;
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    }
#endif 

    show_extra_info_message = false;
    notice = NULL;
    go_on_warning = NULL;
    goes_on = false;

    if (!menu->load.rom_path || !path_has_value(menu->load.rom_path)) {
        menu->load_pending.rom_file = false;
        menu_show_error(menu, ERROR_TEXT_GAME_MISSING);
        return;
    }
    page_is_open = true;

    debugf("Load ROM: loading ROM info from %s\n", path_get(menu->load.rom_path));
    remote_page_opened(path_get(menu->load.rom_path));

    load_failure_reset();
    open_page(menu);
    if (menu->load_pending.rom_file) {
        prepare_launch(menu);
    }
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    if (!menu->settings.rom_autoload_enabled) {
#endif
        ui_components_context_menu_init(&options_menu);
        open_buttons(menu);
        clip_opened = false;
        preload_started = false;
        opened_at = ui_clock_ticks();
        find_disk_step = FIND_DISK_KNOWN;
        disk_library_retry_after_error();
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    }
#endif

}

/** Load the game while the player looks at its page. */
static void start_preload (menu_t *menu) {
    preload_started = true;
    if (menu->safe_start) {
        return;
    }
    bool byte_swap;
    char *file = cart_load_get_rom_file(menu, &byte_swap);
    if (file) {
        rom_preload_start(file, byte_swap);
    }
    free(file);
}

void view_load_rom_display (menu_t *menu, surface_t *display) {
    bool shown = false;
    continue_page_for_frame(menu, TICKS_READ());
    if (page_step == PAGE_DONE) {
        find_disk(menu);
        if (!clip_opened && ui_clock_ticks() - opened_at >= CLIP_OPEN_TICKS) {
            clip_player_open(menu->storage_prefix, menu->load.rom_info.check_code);
            clip_opened = true;
        } else if (clip_opened && !preload_started) {
            start_preload(menu);
        } else if (clip_opened) {
            scan_metadata_images(menu);
        }
    }
    // Before the page is drawn, or it would take the memory that was freed for the box
    if (wants_box) {
        wants_box = false;
        game_viewer_open(menu, game_model_create(menu, true), art_area);
        game_viewer_set_facts(menu->load.rom_info.metadata.trivia, count_starts(menu));
    }
    if (game_viewer_is_open()) {
        menu->load_pending.rom_file = game_viewer_display(menu, display, NULL) || menu->load_pending.rom_file;
        shown = game_viewer_is_open();
    } else {
        if (page_step == PAGE_DONE && !menu->load_pending.rom_file && !load_failure_is_shown()) {
            count_cheats(menu);
        }
        process(menu);
        update_scroll();
        clip_player_poll();
    }

    // Reads the card, so it has to happen before rdpq_attach().
    if (page_step == PAGE_DONE && (details_memory > 0 ? memory_left() > details_memory + 1024 : details_count == 0)) {
        rebuild_details_layout(menu);
    }

    if (!shown) {
        draw(menu, display);
    }

    if (menu->load_pending.rom_file) {
        menu->load_pending.rom_file = false;
        load(menu);
    }

    if (menu->next_mode != MENU_MODE_LOAD_ROM) {
        deinit(menu);
    }
}
