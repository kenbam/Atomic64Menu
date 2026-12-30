/**
 * @file cart_load.c
 * @brief Cart loading functions
 * @ingroup menu
 */

#include <string.h>
#include <sys/stat.h>
#include <rdk.h>
#include "cart_load.h"
#include "disk_match.h"
#include "cart_fill.h"
#include "emulator_save.h"
#include "path.h"
#include "player_start.h"
#include "players.h"
#include "rom_mod.h"
#include "snes_header.h"
#include "sound.h"
#include "suspend/suspend.h"
#include "flashcart/sector_cache.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/utils.h"

#ifndef DDIPL_LOCATION
#define DDIPL_LOCATION          "/menu/64ddipl"
#endif
#ifndef EMU_LOCATION
#define EMU_LOCATION            "/menu/emulators"
#endif
#define EMULATED_ROM_ID_BYTES   (4096)
#define PANEL_FLAG_OFFSET       (0x18)                  // In the header of an emulator that lets the panel in
#define PANEL_FLAG              "PANL"
#define NEON64_AUTOSAVE_TITLE   "Neon64 2.0 autosave"   // See tools/emulators/build.sh
#define GAME_SHARE              (0.8f)      // The saves are the rest of the progress
#define SAVE_STEP_MS            (12)

static flashcart_progress_callback_t *draw_start = NULL;
static float start_progress;

static void draw_game_step (float progress) {
    start_progress = progress * GAME_SHARE;
    draw_start(start_progress);
}

/** Runs inside FatFs. Nobody knows how long the saves take, so this gets slower and never reaches the end. */
static void draw_save_step (void) {
    static uint32_t last = 0;
    if (draw_start && (uint32_t)TICKS_SINCE(last) >= (uint32_t)TICKS_FROM_MS(SAVE_STEP_MS)) {
        start_progress += (0.97f - start_progress) * 0.03f;
        draw_start(start_progress);
        last = TICKS_READ();
    }
}

/** Returns what draws the progress of the game. */
static flashcart_progress_callback_t *begin_start (flashcart_progress_callback_t *progress) {
    // Nothing mixes the music while the game loads.
    sound_music_fade_out();
    draw_start = progress;
    start_progress = 0.0f;
    return progress ? draw_game_step : NULL;
}

void cart_load_draw_end (void) {
    sector_cache_on_access(NULL);
    if (draw_start) {
        draw_start(1.0f);
    }
}

/**
 * @brief Check if the 64DD is connected.
 * 
 * @return true if the 64DD is connected, false otherwise.
 */
static bool is_64dd_connected (void) {
    bool is_64dd_io_present = ((io_read(0x05000540) & 0x0000FFFF) == 0x0000);
    bool is_64dd_ipl_present = (io_read(0x06001010) == 0x2129FFF8);
    return (is_64dd_io_present || is_64dd_ipl_present);
}

/**
 * @brief Convert the ROM save type to the flashcart save type.
 * 
 * @param save_type The ROM save type.
 * @return flashcart_save_type_t The flashcart save type.
 */
static flashcart_save_type_t convert_save_type (rom_save_type_t save_type) {
    switch (save_type) {
        case SAVE_TYPE_EEPROM_4KBIT: return FLASHCART_SAVE_TYPE_EEPROM_4KBIT;
        case SAVE_TYPE_EEPROM_16KBIT: return FLASHCART_SAVE_TYPE_EEPROM_16KBIT;
        case SAVE_TYPE_SRAM_256KBIT: return FLASHCART_SAVE_TYPE_SRAM_256KBIT;
        case SAVE_TYPE_SRAM_BANKED: return FLASHCART_SAVE_TYPE_SRAM_BANKED;
        case SAVE_TYPE_SRAM_1MBIT: return FLASHCART_SAVE_TYPE_SRAM_1MBIT;
        case SAVE_TYPE_FLASHRAM_1MBIT: return FLASHCART_SAVE_TYPE_FLASHRAM_1MBIT;
        case SAVE_TYPE_FLASHRAM_PKST2: return FLASHCART_SAVE_TYPE_FLASHRAM_PKST2;
        default: return FLASHCART_SAVE_TYPE_NONE;
    }
}

/**
 * @brief Convert the cart load error code to a human-readable message.
 * 
 * @param err The cart load error code.
 * @return char* The error message.
 */
char *cart_load_convert_error_message (cart_load_err_t err) {
    switch (err) {
        case CART_LOAD_OK: return "Cart load OK";
        case CART_LOAD_ERR_ROM_LOAD_FAIL: return "The game can't be read from the SD card.\n\nCopy it to the SD card again.";
        case CART_LOAD_ERR_SAVE_LOAD_FAIL: return "The save file can't be read or created.\n\nThe SD card may be full. If it is not, let a PC check it for errors.";
        case CART_LOAD_ERR_SAVE_UNFINISHED: return "Putting an older save back was interrupted. The save in use now may be incomplete.\n\n"
            "Open Older saves and put one back, or try to start the game again.\n\n"
            "If this comes back, let a PC check the SD card for errors.";
        case CART_LOAD_ERR_SAVE_TOO_LARGE: return "The save of this game is too large, so it isn't from Atomic64 Game Boy.\n\n"
            "It ends in .atomic. Rename it on a PC, and the game starts with a new save.";
        case CART_LOAD_ERR_NAME_TOO_LONG: return "The name of this game is too long for its save.\n\nGive the file a shorter name on a PC.";
        case CART_LOAD_ERR_BOOT_MODE_FAIL: return "The flashcart can't start this.\n\nTurn the N64 off and on again.";
        case CART_LOAD_ERR_64DD_PRESENT: return "A real 64DD is connected.\n\nTurn the N64 off and remove it to use disks from the SD card.";
        case CART_LOAD_ERR_64DD_IPL_NOT_FOUND: return "The 64DD system file is missing.\n\nIt belongs in /menu/64ddipl.";
        case CART_LOAD_ERR_64DD_IPL_LOAD_FAIL: return "The 64DD system file can't be read.\n\nCopy it to the SD card again.";
        case CART_LOAD_ERR_64DD_DISK_LOAD_FAIL: return "This disk is damaged or incomplete.\n\nCopy it to the SD card again.";
        case CART_LOAD_ERR_EMU_NOT_FOUND: return "The emulator for this game is missing.\n\nIt belongs in /menu/emulators.";
        case CART_LOAD_ERR_EMU_LOAD_FAIL: return "The emulator can't be read from the SD card.\n\nCopy it to /menu/emulators again.";
        case CART_LOAD_ERR_EMU_ROM_LOAD_FAIL: return "The game can't be read from the SD card.\n\nCopy it to the SD card again.";
        case CART_LOAD_ERR_CREATE_SAVES_SUBDIR_FAIL: return "The saves folder can't be created.\n\nThe SD card may be full.";
        case CART_LOAD_ERR_PLAYER_UNKNOWN: return (char *)player_get_problem();
        case CART_LOAD_ERR_EXP_PAK_NOT_FOUND: return "This needs an Expansion Pak.\n\nTurn the N64 off to put one in.";
        case CART_LOAD_ERR_FUNCTION_NOT_SUPPORTED: return "Your flashcart can't do this.";
        case CART_LOAD_ERR_MOD_MISSING: return "The chosen mod is not on the SD card.\n\nChoose another one in Cheats and mods.";
        case CART_LOAD_ERR_MOD_FAIL: return "The mod can't be read or is damaged.\n\nCopy it to the SD card again.";
        default: return "The game can't be started.\n\nTurn the N64 off and on again.";
    }
}

char *cart_load_get_rom_file (menu_t *menu, bool *byte_swap) {
    const char *mod = menu->load.rom_info.settings.mod;
    char *mod_rom = mod[0] ? rom_mod_get_rom_path(menu->storage_prefix, menu->load.rom_info.check_code, mod) : NULL;
    *byte_swap = !mod_rom && menu->load.rom_info.endianness == ENDIANNESS_BYTE_SWAP;
    return mod_rom ? mod_rom : strdup(path_get(menu->load.rom_path));
}

path_t *cart_load_get_save_path (menu_t *menu, int player) {
    char extension[ROM_MOD_NAME_LENGTH + 4];
    const char *mod = menu->load.rom_info.settings.mod;
    snprintf(extension, sizeof(extension), "%s%ssav", mod, mod[0] ? "." : "");

    return save_path_create(menu->load.rom_path, extension, menu->settings.use_saves_folder, players_get(player)->folder);
}

bool cart_load_get_save (menu_t *menu, game_save_t *save) {
    bool has_mod = menu->load.rom_info.settings.mod[0] != '\0';
    flashcart_save_type_t type = convert_save_type(rom_info_get_save_type(&menu->load.rom_info));
    if (type == FLASHCART_SAVE_TYPE_NONE && !has_mod) {
        return false;
    }
    // A mod can need another save type, which is only known once it is loaded.
    save->size = has_mod ? 0 : flashcart_get_save_size(type);
    path_t *path = cart_load_get_save_path(menu, players_current());
    bool ok = save_history_set_path(save, path_get(path)) && rom_info_get_stable_id(&menu->load.rom_info, save->game, sizeof(save->game));
    path_free(path);
    return ok;
}

#define MOD_COST    (4)     /**< How much longer a byte of a patch takes than one of the ROM */

/** A patch is a part of the loading, or else the screen would stand still at 100%. */
static flashcart_progress_callback_t *load_progress;
static float rom_share;

static void rom_progress (float progress) {
    load_progress(progress * rom_share);
}

static void patch_progress (float progress) {
    load_progress(rom_share + (progress * (1.0f - rom_share)));
}

/** A mod can need another save type than the game. Its header then has the game code "ED", like homebrew. */
static flashcart_save_type_t get_mod_save_type (const rom_info_t *rom_info, flashcart_save_type_t save_type) {
    uint32_t id = io_read(0x1000003C);
    if (rom_info->boot_override.save || (id >> 16) != (('E' << 8) | 'D')) {
        return save_type;
    }
    return convert_save_type(rom_info_homebrew_save_type(id & 0xFF));
}

static cart_load_err_t load_n64_rom_and_save (menu_t *menu, flashcart_progress_callback_t progress) {
    if (player_get_problem()) {
        return CART_LOAD_ERR_PLAYER_UNKNOWN;
    }
    flashcart_save_type_t save_type = convert_save_type(rom_info_get_save_type(&menu->load.rom_info));

    const char *mod = menu->load.rom_info.settings.mod;
    bool byte_swap;
    char *file = cart_load_get_rom_file(menu, &byte_swap);

    bool complete = file && strcmp(file, path_get(menu->load.rom_path)) != 0;   // Of a mod
    int64_t patch_size = mod[0] && !complete ? rom_mod_get_patch_size(menu->storage_prefix, menu->load.rom_info.check_code, mod) : 0;
    if (progress && patch_size > 0) {
        float rom_size = file_get_size(path_get(menu->load.rom_path));
        load_progress = progress;
        rom_share = rom_size / (rom_size + (patch_size * MOD_COST));
    }
    flashcart_progress_callback_t *patching = progress && patch_size > 0 ? patch_progress : NULL;

    menu->flashcart_err = flashcart_load_rom(file, byte_swap, patching ? rom_progress : progress);
    free(file);
    if (menu->flashcart_err != FLASHCART_OK) {
        return CART_LOAD_ERR_ROM_LOAD_FAIL;
    }

    if (complete && (io_read(0x10000000) >> 24) != 0x80) {
        return CART_LOAD_ERR_MOD_FAIL;
    }
    if (mod[0]) {
        rom_mod_err_t err = complete ? ROM_MOD_OK : rom_mod_apply(menu->storage_prefix, menu->load.rom_info.check_code, mod, patching);
        if (err != ROM_MOD_OK) {
            return err == ROM_MOD_ERR_MISSING ? CART_LOAD_ERR_MOD_MISSING : CART_LOAD_ERR_MOD_FAIL;
        }
        if (patching) {
            progress(1.0f);
        }
        save_type = get_mod_save_type(&menu->load.rom_info, save_type);
    }

    sector_cache_on_access(draw_save_step);
    path_t *path = cart_load_get_save_path(menu, players_current());
    if (save_type != FLASHCART_SAVE_TYPE_NONE && !save_path_create_folder(path, menu->load.rom_path)) {
        path_free(path);
        return CART_LOAD_ERR_CREATE_SAVES_SUBDIR_FAIL;
    }

    game_save_t save;
    if (save_type != FLASHCART_SAVE_TYPE_NONE && cart_load_get_save(menu, &save)) {
        save.size = flashcart_get_save_size(save_type);
        // The game starts without a copy too.
        if (save_history_keep(&save, menu->current_time) == SAVE_KEEP_UNFINISHED) {
            path_free(path);
            return CART_LOAD_ERR_SAVE_UNFINISHED;
        }
    }

    menu->flashcart_err = flashcart_load_save(path_get(path), save_type);
    if (menu->flashcart_err != FLASHCART_OK) {
        path_free(path);
        return CART_LOAD_ERR_SAVE_LOAD_FAIL;
    }

#ifndef FEATURE_AUTOLOAD_ROM_ENABLED
    if (menu->settings.rom_fast_reboot_enabled) {
        if (!flashcart_has_feature(FLASHCART_FEATURE_ROM_REBOOT_FAST)) {
            path_free(path);
            return CART_LOAD_ERR_FUNCTION_NOT_SUPPORTED;
        }
        menu->flashcart_err = flashcart_set_next_boot_mode(FLASHCART_REBOOT_MODE_ROM);
        if (menu->flashcart_err != FLASHCART_OK) {
            path_free(path);
            return CART_LOAD_ERR_BOOT_MODE_FAIL;
        }
    }
#endif

    path_free(path);

    return CART_LOAD_OK;
}

/**
 * @brief Load an N64 ROM and its save file.
 *
 * @param menu Pointer to the menu structure.
 * @param progress Progress callback function. Call cart_load_draw_end() after success.
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_n64_rom_and_save (menu_t *menu, flashcart_progress_callback_t progress) {
    cart_load_err_t err = load_n64_rom_and_save(menu, begin_start(progress));
    if (err != CART_LOAD_OK) {
        sector_cache_on_access(NULL);
        // The flashcart must not write to the save of a game that doesn't start.
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
    }
    return err;
}

cart_load_err_t cart_load_64dd_check (void) {
    if (!flashcart_has_feature(FLASHCART_FEATURE_64DD)) {
        return CART_LOAD_ERR_FUNCTION_NOT_SUPPORTED;
    }

    if (is_64dd_connected()) {
        return CART_LOAD_ERR_64DD_PRESENT;
    }

    if (!is_memory_expanded()) {
        return CART_LOAD_ERR_EXP_PAK_NOT_FOUND;
    }

    return CART_LOAD_OK;
}

/** Returns the version of the IPL plus 1, or 0 if the file is something else. */
static int read_ipl_version (path_t *path, const disk_ipl_t *ipl) {
    uint8_t header[64] __attribute__((aligned(16)));
    FILE *f = fopen(path_get(path), "rb");
    if (!f) {
        return 0;
    }
    setbuf(f, NULL);
    bool ok = fread(header, sizeof(header), 1, f) == 1;
    fclose(f);
    return ok ? disk_match_ipl_version(ipl, header) : 0;
}

path_t *cart_load_find_64dd_ipl (const char *storage_prefix, disk_region_t region) {
    static const char *extensions[] = { "n64", "z64", "rom", "bin", NULL };
    const disk_ipl_t *ipl = disk_match_ipl(region);

    path_t *path = path_init(storage_prefix, DDIPL_LOCATION);
    path_push(path, ipl->file_name);
    if (read_ipl_version(path, ipl) > 0) {
        return path;
    }
    path_pop(path);

    // The file can have any name, so look inside. The newest version wins.
    int best_version = 0;
    char best_name[256];
    directory_t directory;
    directory_result_t result = directory_first(&directory, path_get(path));
    for (; result == DIRECTORY_MORE; result = directory_next(&directory)) {
        if (!directory.is_directory && directory.name[0] != '.' && file_has_extensions((char *)directory.name, extensions)) {
            path_push(path, (char *)directory.name);
            int version = read_ipl_version(path, ipl);
            path_pop(path);
            if (version > best_version) {
                best_version = version;
                snprintf(best_name, sizeof(best_name), "%s", directory.name);
            }
        }
    }

    if (best_version == 0) {
        path_free(path);
        return NULL;
    }
    path_push(path, best_name);
    return path;
}

static float ipl_share;     // Of the time. The disks stay on the card, but the table of each takes about as long.

static void draw_ipl_step (float progress) {
    start_progress = progress * ipl_share;
    draw_start(start_progress);
}

static void draw_table_step (float progress) {
    start_progress = ipl_share + (progress * (1.0f - ipl_share));
    draw_start(start_progress);
}

/** Runs inside FatFs. */
static void draw_again (void) {
    if (draw_start) {
        draw_start(start_progress);
    }
}

static cart_load_err_t load_64dd_ipl_and_disks (menu_t *menu, flashcart_progress_callback_t progress) {
    if (player_get_problem()) {
        return CART_LOAD_ERR_PLAYER_UNKNOWN;
    }
    cart_load_err_t err = cart_load_64dd_check();
    if (err != CART_LOAD_OK) {
        return err;
    }

    sector_cache_on_access(draw_again);
    disk_slots_t *slots = &menu->load.disk_slots;
    path_t *path = cart_load_find_64dd_ipl(menu->storage_prefix, slots->slot[0].disk_info.region);
    if (!path) {
        return CART_LOAD_ERR_64DD_IPL_NOT_FOUND;
    }

    ipl_share = 1.0f / (1 + slots->count);
    menu->flashcart_err = flashcart_load_64dd_ipl(path_get(path), progress ? draw_ipl_step : NULL);
    path_free(path);
    if (menu->flashcart_err != FLASHCART_OK) {
        return CART_LOAD_ERR_64DD_IPL_LOAD_FAIL;
    }

    flashcart_disk_t disks[FLASHCART_DISKS_MAX];
    for (int i = 0; i < slots->count; i++) {
        const disk_info_t *disk_info = &slots->slot[i].disk_info;
        disks[i].path = path_get(slots->slot[i].disk_path);
        disks[i].parameters.development_drive = (disk_info->region == DISK_REGION_DEVELOPMENT);
        disks[i].parameters.disk_type = disk_info->disk_type;
        memcpy(disks[i].parameters.bad_system_area_lbas, disk_info->bad_system_area_lbas, sizeof(disks[i].parameters.bad_system_area_lbas));
        memcpy(disks[i].parameters.defect_tracks, disk_info->defect_tracks, sizeof(disks[i].parameters.defect_tracks));
    }

    menu->flashcart_err = flashcart_load_64dd_disks(disks, slots->count, progress ? draw_table_step : NULL);
    if (menu->flashcart_err != FLASHCART_OK) {
        return CART_LOAD_ERR_64DD_DISK_LOAD_FAIL;
    }

    return CART_LOAD_OK;
}

/**
 * @brief Load the 64DD IPL and the disks.
 * 
 * @param menu Pointer to the menu structure.
 * @param progress Progress callback function.
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_64dd_ipl_and_disks (menu_t *menu, flashcart_progress_callback_t progress) {
    begin_start(progress);
    cart_load_err_t err = load_64dd_ipl_and_disks(menu, progress);
    sector_cache_on_access(NULL);
    return err;
}

static flashcart_save_type_t get_emulator_save_type (menu_t *menu, cart_load_emu_type_t emu_type) {
    switch (emu_type) {
        // Neon64 v2 saves at 0x08010000, which banked SRAM doesn't map. v1.2 and v0.3 work with this type too.
        case CART_LOAD_EMU_TYPE_NES: return FLASHCART_SAVE_TYPE_SRAM_1MBIT;
        case CART_LOAD_EMU_TYPE_SNES: return FLASHCART_SAVE_TYPE_SRAM_256KBIT;
        // Room for two copies. Versions of smsPlus64 that can't save don't touch it.
        case CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT: return FLASHCART_SAVE_TYPE_SRAM_1MBIT;
        // TODO: Saves might be less problematic by using the FAKE type.
        case CART_LOAD_EMU_TYPE_GAMEBOY: return FLASHCART_SAVE_TYPE_FLASHRAM_1MBIT; //FLASHCART_SAVE_TYPE_FLASHRAM_FAKE;
        case CART_LOAD_EMU_TYPE_GAMEBOY_COLOR: return FLASHCART_SAVE_TYPE_FLASHRAM_1MBIT; //FLASHCART_SAVE_TYPE_FLASHRAM_FAKE;
        case CART_LOAD_EMU_TYPE_GENESIS: {
            // Most games have no battery
            emulated_game_t game;
            return cart_load_read_emulated_game(menu, &game) && game.has_genesis_save ? FLASHCART_SAVE_TYPE_SRAM_256KBIT : FLASHCART_SAVE_TYPE_NONE;
        }
        default: return FLASHCART_SAVE_TYPE_NONE;
    }
}

bool cart_load_read_emulated_game (menu_t *menu, emulated_game_t *game) {
    memset(game, 0, sizeof(*game));
    uint8_t *start = malloc(EMULATED_ROM_ID_BYTES);
    FILE *f = start ? fopen(path_get(menu->load.emulated_path), "rb") : NULL;
    bool is_open = f != NULL;
    if (f) {
        setbuf(f, NULL);
        struct stat info;
        size_t length = fread(start, 1, EMULATED_ROM_ID_BYTES, f);
        if (!ferror(f) && length > 0 && fstat(fileno(f), &info) == 0) {
            snprintf(game->id, sizeof(game->id), "%lld-%016llX", (long long)info.st_size, (unsigned long long)fnv1a64_buf(start, length));
        }
        game->has_nes_battery = length >= 8 && memcmp(start, "NES\x1A", 4) == 0 && (start[6] & 2);
        static const char *snes[] = { "sfc", "smc", NULL };
        if (game->id[0] && file_has_extensions(path_get(menu->load.emulated_path), snes)) {
            game->missing_chip = snes_header_get_missing_chip(f, info.st_size, is_memory_expanded());
        }
        if (game->id[0] && genesis_header_has_extension(path_get(menu->load.emulated_path))) {
            game->genesis = genesis_header_check(path_get(menu->load.emulated_path), start, length, info.st_size);
            if (game->genesis == GENESIS_GAME) {
                uint8_t upper[GENESIS_UPPER_BYTES];
                bool has_upper = genesis_header_needs_upper(start, length, info.st_size) && fseek(f, GENESIS_UPPER_AT, SEEK_SET) == 0 && fread(upper, 1, sizeof(upper), f) == sizeof(upper);
                game->has_genesis_save = genesis_header_has_save(start, length, info.st_size, has_upper ? upper : NULL);
            }
        }
        fclose(f);
    }
    free(start);
    return is_open;
}

/** The save of Atomic64 Game Boy has the whole name of the game, as in "Game.gb.atomic". Nothing else in the menu makes such a name. */
path_t *cart_load_get_emulator_save_path (menu_t *menu, int player) {
    char extension[16] = "sav";
    if (menu->load.emulator.is_atomic) {
        const char *dot = strrchr(file_basename(path_get(menu->load.emulated_path)), '.');
        snprintf(extension, sizeof(extension), "%s.atomic", dot ? dot + 1 : "");
    }
    return save_path_create(menu->load.emulated_path, extension, menu->settings.use_saves_folder, players_get(player)->folder);
}

bool cart_load_get_emulator_save (menu_t *menu, cart_load_emu_type_t emu_type, const emulated_game_t *game, game_save_t *save) {
    flashcart_save_type_t type = get_emulator_save_type(menu, emu_type);
    if (type == FLASHCART_SAVE_TYPE_NONE || !game->id[0] || menu->load.emulator.is_unreadable) {
        return false;
    }
    save->size = flashcart_get_save_size(type);
    path_t *path = cart_load_get_emulator_save_path(menu, players_current());
    snprintf(save->game, sizeof(save->game), "%s", game->id);
    bool ok = save_history_set_path(save, path_get(path));
    path_free(path);
    return ok;
}

/** Name of the file in /menu/emulators. */
static const char *get_emulator_file (cart_load_emu_type_t emu_type) {
    switch (emu_type) {
        case CART_LOAD_EMU_TYPE_NES: return "neon64bu.rom";
        case CART_LOAD_EMU_TYPE_SNES: return "sodium64.z64";
        case CART_LOAD_EMU_TYPE_GAMEBOY: return "gb.v64";
        case CART_LOAD_EMU_TYPE_GAMEBOY_COLOR: return "gbc.v64";
        case CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT: return "smsPlus64.z64";
        case CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF: return "Press-F.z64";
        case CART_LOAD_EMU_TYPE_GENESIS: return "atomic64genesis.z64";
    }
    return "";
}

/** Whether the file of an emulator has a text at this place of its header. */
static bool header_has (menu_t *menu, const char *emulator, size_t offset, const char *text) {
    path_t *path = path_init(menu->storage_prefix, EMU_LOCATION);
    path_push(path, (char *)emulator);
    char header[0x34];      // With the title at the end
    bool ok = false;
    FILE *f = fopen(path_get(path), "rb");
    if (f) {
        setbuf(f, NULL);
        ok = fread(header, 1, sizeof(header), f) == sizeof(header) && memcmp(&header[offset], text, strlen(text)) == 0;
        fclose(f);
    }
    path_free(path);
    return ok;
}

void cart_load_choose_emulator (menu_t *menu, cart_load_emu_type_t emu_type) {
    const char *file = get_emulator_file(emu_type);
    menu->load.emulator = (emulator_choice_t) { .file = file };
    if (emu_type == CART_LOAD_EMU_TYPE_GAMEBOY || emu_type == CART_LOAD_EMU_TYPE_GAMEBOY_COLOR) {
        path_t *folder = path_init(menu->storage_prefix, EMU_LOCATION);
        menu->load.emulator = emulator_choice_game_boy(path_get(folder), file, menu->settings.game_boy_emulator);
        path_free(folder);
    }
    menu->load.emulator.has_panel = header_has(menu, menu->load.emulator.file, PANEL_FLAG_OFFSET, PANEL_FLAG);
}

bool cart_load_can_choose_game_boy (menu_t *menu) {
    path_t *folder = path_init(menu->storage_prefix, EMU_LOCATION);
    bool can_choose = emulator_choice_is_possible(path_get(folder));
    path_free(folder);
    return can_choose;
}

/** The title of the emulator that is in the flashcart now. */
static bool is_atomic_loaded (void) {
    uint32_t title[5];
    for (int i = 0; i < 5; i++) {
        title[i] = io_read(0x10000020 + (i * 4));
    }
    return emulator_choice_is_atomic((const char *)title);
}

bool cart_load_neon64_has_autosave (menu_t *menu) {
    return header_has(menu, get_emulator_file(CART_LOAD_EMU_TYPE_NES), 0x20, NEON64_AUTOSAVE_TITLE);
}

/** Says so only if a file is surely missing, and not if the card can't be read. */
bool cart_load_emulator_find_problem (menu_t *menu, cart_load_emu_type_t emu_type, char *text, size_t size) {
    static const char *console_files[] = { "sl31253.bin", "sl31254.bin" };
    path_t *path = path_init(menu->storage_prefix, EMU_LOCATION);
    path_push(path, (char *)menu->load.emulator.file);
    bool missing = file_is_missing(path_get(path));
    path_free(path);
    if (missing) {
        snprintf(text, size, "The emulator for this game is missing.\nCopy it to the SD card:\n%s/%s", EMU_LOCATION, menu->load.emulator.file);
        return true;
    }
    for (int i = 0; emu_type == CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF && i < 2 && !missing; i++) {
        path = path_init(menu->storage_prefix, "/press-f");
        path_push(path, (char *)console_files[i]);
        missing = file_is_missing(path_get(path));
        path_free(path);
    }
    if (missing) {
        // Press F Ultra also looks in other places
        snprintf(text, size, "If the game doesn't start, copy the two\nChannel F system files to the SD card:\n/press-f/%s\n/press-f/%s", console_files[0], console_files[1]);
    }
    return false;
}

static cart_load_err_t load_emulator_and_save (menu_t *menu, cart_load_emu_type_t emu_type, flashcart_progress_callback_t progress) {
    if (player_get_problem()) {
        return CART_LOAD_ERR_PLAYER_UNKNOWN;
    }
    if (menu->load.emulator.is_atomic) {
        path_t *save_path = cart_load_get_emulator_save_path(menu, players_current());
        bool is_too_long = save_path_is_too_long(save_path);
        path_free(save_path);
        if (is_too_long) {
            return CART_LOAD_ERR_NAME_TOO_LONG;
        }
    }

    path_t *path = path_init(menu->storage_prefix, EMU_LOCATION);
    flashcart_save_type_t save_type = get_emulator_save_type(menu, emu_type);
    uint32_t emulated_rom_offset = 0x200000;
    uint32_t emulated_file_offset = 0;
    uint32_t fill_start = 0;       // What follows the game is filled up to the size that the emulator reads, unless this is 0
    uint32_t genesis_size = 0;

    path_push(path, (char *)menu->load.emulator.file);

    if (menu->load.emulator.is_unreadable) {
        path_free(path);
        return CART_LOAD_ERR_EMU_LOAD_FAIL;
    }

    if (!file_exists(path_get(path))) {
        path_free(path);
        return CART_LOAD_ERR_EMU_NOT_FOUND;
    }

    menu->flashcart_err = flashcart_load_rom(path_get(path), false, progress);
    if (menu->flashcart_err != FLASHCART_OK) {
        path_free(path);
        return CART_LOAD_ERR_EMU_LOAD_FAIL;
    }

    path_free(path);

    // The save was chosen by the title that the file had before.
    bool is_game_boy = emu_type == CART_LOAD_EMU_TYPE_GAMEBOY || emu_type == CART_LOAD_EMU_TYPE_GAMEBOY_COLOR;
    if (is_game_boy && is_atomic_loaded() != menu->load.emulator.is_atomic) {
        return CART_LOAD_ERR_EMU_LOAD_FAIL;
    }

    path = path_clone(menu->load.emulated_path);

    switch (emu_type) {
        case CART_LOAD_EMU_TYPE_SNES:
            // NOTE: The emulator expects the header to be removed from the ROM being uploaded.
            emulated_file_offset = ((file_get_size(path_get(path)) & 0x3FF) == 0x200) ? 0x200 : 0;
            break;
        case CART_LOAD_EMU_TYPE_GENESIS:
            // The emulator reads at least 2 MB and a header of 512 bytes more. Nothing of the program before may stay behind a smaller game.
            genesis_size = (uint32_t)MAX(file_get_size(path_get(path)), 0);
            fill_start = emulated_rom_offset + genesis_size;
            break;
        default:
            break;
    }

    menu->flashcart_err = flashcart_load_file(path_get(path), emulated_rom_offset, emulated_file_offset);
    if (menu->flashcart_err != FLASHCART_OK) {
        path_free(path);
        return CART_LOAD_ERR_EMU_ROM_LOAD_FAIL;
    }

    if (fill_start && !cart_fill(fill_start, emulated_rom_offset + GENESIS_READ_SIZE, 0xFF)) {
        path_free(path);
        return CART_LOAD_ERR_EMU_ROM_LOAD_FAIL;
    }
    if (emu_type == CART_LOAD_EMU_TYPE_GENESIS) {
        // Some headers give the wrong size. The emulator can read the real one here, and it is always written, so no old note stays.
        const uint8_t note[8] = { 'G', 'S', 'I', 'Z', genesis_size >> 24, genesis_size >> 16, genesis_size >> 8, genesis_size };
        if (!cart_write(GENESIS_SIZE_NOTE, note, sizeof(note))) {
            path_free(path);
            return CART_LOAD_ERR_EMU_ROM_LOAD_FAIL;
        }
    }

    sector_cache_on_access(draw_save_step);
    path_free(path);
    path = cart_load_get_emulator_save_path(menu, players_current());
    if ((save_type != FLASHCART_SAVE_TYPE_NONE) && !save_path_create_folder(path, menu->load.emulated_path)) {
        path_free(path);
        return CART_LOAD_ERR_CREATE_SAVES_SUBDIR_FAIL;
    }

    if (menu->load.emulator.is_atomic && file_get_size(path_get(path)) > (int64_t)flashcart_get_save_size(save_type)) {
        path_free(path);
        return CART_LOAD_ERR_SAVE_TOO_LARGE;
    }

    // Older versions of the menu and other menus made smaller saves for the same games.
    if ((save_type != FLASHCART_SAVE_TYPE_NONE) && !emulator_save_grow(path_get(path), flashcart_get_save_size(save_type))) {
        path_free(path);
        return CART_LOAD_ERR_SAVE_LOAD_FAIL;
    }

    emulated_game_t game;
    game_save_t save;
    if (save_type != FLASHCART_SAVE_TYPE_NONE && cart_load_read_emulated_game(menu, &game) && cart_load_get_emulator_save(menu, emu_type, &game, &save)) {
        // The game starts without a copy too.
        if (save_history_keep(&save, menu->current_time) == SAVE_KEEP_UNFINISHED) {
            path_free(path);
            return CART_LOAD_ERR_SAVE_UNFINISHED;
        }
    }

    menu->flashcart_err = flashcart_load_save(path_get(path), save_type);
    if (menu->flashcart_err != FLASHCART_OK) {
        path_free(path);
        return CART_LOAD_ERR_SAVE_LOAD_FAIL;
    }

    path_free(path);

    return CART_LOAD_OK;
}

void cart_load_stage_emulator_panel (menu_t *menu, cart_load_emu_type_t emu_type, bool enabled) {
    size_t rom_size = 0x200000 + (size_t)MAX(file_get_size(path_get(menu->load.emulated_path)), 0);
    suspend_stage_emulator(rom_size, flashcart_get_save_size(get_emulator_save_type(menu, emu_type)), enabled);
}

/**
 * @brief Load an emulator and its ROM.
 * 
 * @param menu Pointer to the menu structure.
 * @param emu_type The type of emulator to load.
 * @param progress Progress callback function. Call cart_load_draw_end() after success.
 * @return cart_load_err_t Error code.
 */
cart_load_err_t cart_load_emulator (menu_t *menu, cart_load_emu_type_t emu_type, flashcart_progress_callback_t progress) {
    cart_load_err_t err = load_emulator_and_save(menu, emu_type, begin_start(progress));
    if (err != CART_LOAD_OK) {
        sector_cache_on_access(NULL);
    }
    return err;
}
