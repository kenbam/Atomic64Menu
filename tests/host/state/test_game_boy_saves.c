#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "rdk.h"
#include "menu/path.h"
#include "menu/save_history.h"
#include "utils/hash.h"

/* Two emulators run Game Boy games, and each has saves of its own. Whatever the player does, neither may change those of the other. */
#define MENU_STATE_H__
#define DISK_INFO_H__
#define DISK_MATCH_H__
#define FLASHCART_H__
#define ROM_INFO_H__
#define ROM_MOD_H__
#define PLAYERS_H__
#define PLAYER_START_H__
#define SECTOR_CACHE_H__
#define SNES_HEADER_H__
#define CART_FILL_H__
#define SOUND_H__

typedef enum { FLASHCART_OK, FLASHCART_ERR_LOAD } flashcart_err_t;
typedef enum {
    FLASHCART_SAVE_TYPE_NONE, FLASHCART_SAVE_TYPE_EEPROM_4KBIT, FLASHCART_SAVE_TYPE_EEPROM_16KBIT, FLASHCART_SAVE_TYPE_SRAM_256KBIT,
    FLASHCART_SAVE_TYPE_SRAM_BANKED, FLASHCART_SAVE_TYPE_SRAM_1MBIT, FLASHCART_SAVE_TYPE_FLASHRAM_1MBIT, FLASHCART_SAVE_TYPE_FLASHRAM_PKST2,
} flashcart_save_type_t;
typedef enum { FLASHCART_FEATURE_64DD, FLASHCART_FEATURE_ROM_REBOOT_FAST } flashcart_features_t;
typedef enum { FLASHCART_REBOOT_MODE_ROM } flashcart_reboot_mode_t;
typedef void flashcart_progress_callback_t (float progress);
typedef struct {
    char *path;
    struct { bool development_drive; int disk_type; uint8_t bad_system_area_lbas[24], defect_tracks[16][12]; } parameters;
} flashcart_disk_t;
#define FLASHCART_DISKS_MAX (4)
typedef enum { DISK_REGION_DEVELOPMENT } disk_region_t;
typedef struct { disk_region_t region; int disk_type; uint8_t bad_system_area_lbas[24], defect_tracks[16][12]; } disk_info_t;
typedef struct { int count; struct { path_t *disk_path; disk_info_t disk_info; } slot[4]; } disk_slots_t;
typedef struct { char *file_name; } disk_ipl_t;
typedef enum {
    SAVE_TYPE_NONE, SAVE_TYPE_EEPROM_4KBIT, SAVE_TYPE_EEPROM_16KBIT, SAVE_TYPE_SRAM_256KBIT, SAVE_TYPE_SRAM_BANKED, SAVE_TYPE_SRAM_1MBIT,
    SAVE_TYPE_FLASHRAM_1MBIT, SAVE_TYPE_FLASHRAM_PKST2,
} rom_save_type_t;
enum { ENDIANNESS_BYTE_SWAP = 1 };
typedef struct { int endianness; uint64_t check_code; struct { char mod[64]; } settings; struct { bool save; } boot_override; } rom_info_t;
typedef enum { ROM_MOD_OK, ROM_MOD_ERR_MISSING } rom_mod_err_t;
#define ROM_MOD_NAME_LENGTH (64)
typedef struct { char name[16], folder[32]; } player_t;
typedef enum { MENU_MODE_NONE } menu_mode_t;

#include "menu/emulator_choice.h"

typedef struct {
    const char *storage_prefix;
    time_t current_time;
    flashcart_err_t flashcart_err;
    struct { bool use_saves_folder, rom_fast_reboot_enabled; int game_boy_emulator; } settings;
    struct { path_t *rom_path; rom_info_t rom_info; disk_slots_t disk_slots; path_t *emulated_path; emulator_choice_t emulator; } load;
} menu_t;

#define KB (1024)
#define SAVE_SIZE (128 * KB)

static uint8_t cart[4 * KB];                    // The start of the program in the flashcart
static char open_save[600];                     // The flashcart writes to this file while the game runs
static bool saves_missing;                      // The card is full
static int player;
static const player_t people[] = { { "Player 1", "" }, { "Alice", "Alice - player K3F9Z" } };

static flashcart_err_t flashcart_load_rom (char *path, bool swap, flashcart_progress_callback_t *progress) {
    FILE *f = fopen(path, "rb");
    memset(cart, 0, sizeof(cart));
    bool ok = f && fread(cart, 1, sizeof(cart), f) == sizeof(cart);
    if (f) {
        fclose(f);
    }
    return ok ? FLASHCART_OK : FLASHCART_ERR_LOAD;
}
static flashcart_err_t flashcart_load_file (char *path, uint32_t to, uint32_t from) { return FLASHCART_OK; }
static uint8_t note[8];
static bool cart_write (uint32_t offset, const void *data, uint32_t length) {
    CHECK(offset == 0x1FFFF0 && length == 8);
    memcpy(note, data, 8);
    return true;
}
static int fills;
static uint32_t fill_start, fill_end;
static bool cart_fill (uint32_t start, uint32_t end, uint8_t value) {
    CHECK(value == 0xFF);
    fills++;
    fill_start = start;
    fill_end = end;
    return true;
}
static size_t flashcart_get_save_size (flashcart_save_type_t type) {
    return type == FLASHCART_SAVE_TYPE_FLASHRAM_1MBIT || type == FLASHCART_SAVE_TYPE_SRAM_1MBIT ? SAVE_SIZE : 32 * KB;
}

static void fill_file (const char *path, size_t size, int content) {
    uint8_t *data = malloc(size + 1);
    for (size_t i = 0; i < size; i++) {
        data[i] = content < 0 ? 0xFF : content + (i >> 8) + (i % 251);
    }
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(data, 1, size, f) == size && fclose(f) == 0);
    free(data);
}

static flashcart_err_t flashcart_load_save (char *path, flashcart_save_type_t type) {
    open_save[0] = '\0';
    if (!path || type == FLASHCART_SAVE_TYPE_NONE) {
        return FLASHCART_OK;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        if (saves_missing) {
            return FLASHCART_ERR_LOAD;
        }
        fill_file(path, flashcart_get_save_size(type), -1);
    } else if (st.st_size != (off_t)flashcart_get_save_size(type)) {
        return FLASHCART_ERR_LOAD;
    }
    snprintf(open_save, sizeof(open_save), "%s", path);
    return FLASHCART_OK;
}
static uint32_t io_read (uint32_t address) {
    if (address < 0x10000000 || address + 4 > 0x10000000 + sizeof(cart)) {
        return 0;
    }
    uint32_t value;
    memcpy(&value, &cart[address - 0x10000000], sizeof(value));     // In the order of the memory, for the title
    return value;
}

static const player_t *players_get (int i) { return &people[i]; }
static int players_current (void) { return player; }
static const char *player_get_problem (void) { return NULL; }
#undef TICKS_READ
#define TICKS_READ()                        (0u)
#define TICKS_SINCE(start)                  (0u - (start))
#define TICKS_FROM_MS(ms)                   (ms)
#define sector_cache_on_access(draw)        ((void)(draw))
#define sound_music_fade_out()              ((void)0)
#define flashcart_has_feature(...)          (false)
#define flashcart_set_next_boot_mode(...)   (FLASHCART_OK)
#define flashcart_load_64dd_ipl(path, draw) ((void)(draw), FLASHCART_OK)
#define flashcart_load_64dd_disks(disks, count, draw) ((void)(draw), FLASHCART_OK)
#define disk_match_ipl(...)                 (&(disk_ipl_t) { "" })
#define disk_match_ipl_version(...)         (0)
#define rom_mod_get_rom_path(...)           ((char *)NULL)
#define rom_mod_get_patch_size(...)         (0)
#define rom_mod_apply(...)                  (ROM_MOD_OK)
#define rom_info_get_save_type(...)         (SAVE_TYPE_SRAM_1MBIT)
#define rom_info_get_stable_id(...)         (false)
#define rom_info_homebrew_save_type(...)    (SAVE_TYPE_NONE)
#define snes_header_get_missing_chip(...)   (NULL)

#include "menu/cart_load.c"

#define GB64_FILE   "card/menu/emulators/gb.v64"
#define GBC64_FILE  "card/menu/emulators/gbc.v64"
#define OWN_FILE    "card/menu/emulators/" EMULATOR_ATOMIC_FILE

static menu_t menu = { .storage_prefix = "card", .current_time = 1798400000 };

/** gb64 has no title. */
static void put_emulator (const char *path, const char *title) {
    uint8_t rom[4 * KB] = { 0x80, 0x37, 0x12, 0x40 };
    memcpy(&rom[0x20], title, strlen(title));
    remove(path);
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(rom, 1, sizeof(rom), f) == sizeof(rom) && fclose(f) == 0);
}

static bool is_own_running (void) {
    return memcmp(&cart[0x20], "Atomic64 Game Boy", 17) == 0;
}

/** Whether a save, or a file that was made from it, is from our emulator. */
static bool is_own_save (const char *path) {
    char name[1200];
    snprintf(name, sizeof(name), "%s", path);
    char *dot = strrchr(name, '.');
    if (dot && (strcmp(dot, ".tmp") == 0 || strncmp(dot, ".bak", 4) == 0)) {
        *dot = '\0';
        dot = strrchr(name, '.');
    }
    return dot && strcmp(dot, ".atomic") == 0;
}

/** Checksum of the names and contents of all saves of one emulator, with the files next to them and the older ones. */
static uint64_t hash_saves (const char *folder, bool own) {
    uint64_t hash = 0;
    DIR *dir = opendir(folder);
    CHECK(dir);
    for (struct dirent *entry; (entry = readdir(dir)); ) {
        char path[1200];
        snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
        struct stat st;
        if (entry->d_name[0] == '.' || lstat(path, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            hash += hash_saves(path, own);
        } else if (!strstr(path, "save_history") && (own ? is_own_save(path) : strstr(entry->d_name, ".sav") != NULL)) {
            uint8_t *data = malloc(st.st_size + 1);
            FILE *f = fopen(path, "rb");
            CHECK(f && fread(data, 1, st.st_size, f) == (size_t)st.st_size);
            fclose(f);
            hash += fnv1a64_buf(data, st.st_size) ^ fnv1a64_str(path);
            free(data);
        }
    }
    closedir(dir);
    return hash;
}

static void open_game (const char *path) {
    path_free(menu.load.emulated_path);
    menu.load.emulated_path = path_create(path);
}

static cart_load_emu_type_t get_type (void) {
    return strstr(path_get(menu.load.emulated_path), ".gbc") ? CART_LOAD_EMU_TYPE_GAMEBOY_COLOR : CART_LOAD_EMU_TYPE_GAMEBOY;
}

/** Starts the game from its page, saves in it, and comes back. Returns what the start said. */
static cart_load_err_t play (int content) {
    memset(cart, 0, sizeof(cart));
    open_save[0] = '\0';
    cart_load_choose_emulator(&menu, get_type());
    cart_load_err_t err = cart_load_emulator(&menu, get_type(), NULL);
    if (err == CART_LOAD_OK) {
        CHECK(open_save[0]);
        fill_file(open_save, SAVE_SIZE, content);
    }
    return err;
}

static bool get_older (game_save_t *save, save_history_t *history) {
    emulated_game_t game;
    cart_load_choose_emulator(&menu, get_type());
    return cart_load_read_emulated_game(&menu, &game) && cart_load_get_emulator_save(&menu, get_type(), &game, save) && save_history_list(save, history);
}

static uint32_t random_state = 1;
static uint32_t pick (uint32_t count) {
    random_state = random_state * 1664525 + 1013904223;
    return (random_state >> 16) % count;
}

static const char *const games[] = {
    "card/Game.gb", "card/Game.gbc", "card/Game.atomic.gb", "card/Game.gb.atomic.gb", "card/Game.gb.gb", "card/Other (USA).gb", "card/folder/Game.gb",
};
#define GAMES ((int)(sizeof(games) / sizeof(games[0])))

/** Starts Game.z64 with a mod that is called "atomic". */
static void play_n64_mod (int content) {
    open_save[0] = '\0';
    if (cart_load_n64_rom_and_save(&menu, NULL) == CART_LOAD_OK) {     // Not with a file of another size from a PC
        CHECK(!is_own_save(open_save));
        fill_file(open_save, SAVE_SIZE, content);
    }
}

/** Nothing but our emulator has its paths, whatever the other games, emulators and mods are called. */
static void test_paths (void) {
    struct { char path[300]; const char *game; bool is_own; } saves[2 * 2 * (2 * GAMES + 1)];
    int count = 0;
    for (int place = 0; place < 4; place++) {
        menu.settings.use_saves_folder = place & 1;
        for (int i = 0; i <= 2 * GAMES; i++) {
            bool is_n64 = i == 2 * GAMES;
            open_game(games[i % GAMES]);
            menu.load.emulator.is_atomic = !is_n64 && i >= GAMES;
            path_t *path = is_n64 ? cart_load_get_save_path(&menu, place >> 1) : cart_load_get_emulator_save_path(&menu, place >> 1);
            snprintf(saves[count].path, sizeof(saves[count].path), "%s", path_get(path));
            saves[count].game = is_n64 ? "card/Game.z64" : games[i % GAMES];
            saves[count++].is_own = menu.load.emulator.is_atomic;
            path_free(path);
        }
    }
    for (int i = 0; i < count; i++) {
        for (int k = 0; k < i; k++) {
            if ((saves[i].is_own || saves[k].is_own) && strcasecmp(saves[i].path, saves[k].path) == 0
                && (saves[i].is_own != saves[k].is_own || strcmp(saves[i].game, saves[k].game) != 0)) {
                fprintf(stderr, "%s and %s both have %s\n", saves[i].game, saves[k].game, saves[i].path);
                CHECK(false);
            }
        }
    }
    menu.settings.use_saves_folder = false;
}

/** The same game under names whose saves differ in little. Neither emulator offers the older saves of the other. */
static void test_older_saves (void) {
    game_save_t save;
    save_history_t history;
    menu.settings.game_boy_emulator = GAME_BOY_ATOMIC;
    open_game("card/Game.gb");
    CHECK(play(50) == CART_LOAD_OK && play(51) == CART_LOAD_OK && is_own_running());
    CHECK(get_older(&save, &history) && history.count == 1);
    menu.settings.game_boy_emulator = GAME_BOY_GB64;
    for (int i = 0; i < GAMES; i++) {
        open_game(games[i]);
        CHECK(!get_older(&save, &history) || history.count == 0);
    }
}

/** Nothing is written for a game whose save would have too long a name. */
static void test_long_names (void) {
    static const struct { int letters; const char *letter; cart_load_err_t expected; } names[] = {
        { 239, "a", CART_LOAD_OK }, { 240, "a", CART_LOAD_ERR_NAME_TOO_LONG }, { 252, "a", CART_LOAD_ERR_NAME_TOO_LONG },
        { 80, "\xE3\x81\x82", CART_LOAD_OK },
    };
    menu.settings.game_boy_emulator = GAME_BOY_ATOMIC;
    menu.settings.use_saves_folder = true;
    for (int i = 0; i < 4; i++) {
        char name[300] = "card/long/";
        for (int k = 0; k < names[i].letters; k++) {
            strcat(name, names[i].letter);
        }
        strcat(name, ".gb");
        CHECK(system("rm -rf card/long && mkdir card/long") == 0);
        fill_file(name, 32 * KB, 3);
        open_game(name);
        CHECK(play(50) == names[i].expected);
        CHECK((access("card/long/saves", F_OK) == 0) == (names[i].expected == CART_LOAD_OK));
    }
    CHECK(system("rm -rf card/long") == 0);
    menu.settings.use_saves_folder = false;
}

/** What a player can do, in any order. */
static void test_any_order (void) {
    int own_starts = 0, other_starts = 0, restores = 0;
    for (int round = 0; round < 600; round++) {
        open_game(games[pick(GAMES)]);
        player = pick(2);
        switch (pick(12)) {
            case 0: menu.settings.use_saves_folder = pick(2); break;
            case 1: menu.settings.game_boy_emulator = pick(2); break;
            case 2: pick(3) ? put_emulator(OWN_FILE, "Atomic64 Game Boy") : (void)remove(OWN_FILE); break;
            case 3: put_emulator(OWN_FILE, ""); break;              // gb64 under our name
            case 4: break_file(OWN_FILE); break;
            case 5: put_emulator(GB64_FILE, pick(4) ? "" : "Atomic64 Game Boy"); break;
            case 6: pick(2) ? put_emulator(GBC64_FILE, "") : (void)remove(GBC64_FILE); break;
            case 7: {
                // Somebody copies a save from a PC, of any size
                static const int sizes[] = { 8 * KB, 32 * KB, 32 * KB + 48, SAVE_SIZE, SAVE_SIZE + 48 };
                menu.load.emulator.is_atomic = pick(3) == 0;
                path_t *path = cart_load_get_emulator_save_path(&menu, player);
                save_path_create_folder(path, menu.load.emulated_path);
                fill_file(path_get(path), sizes[pick(5)], pick(200));
                path_free(path);
                break;
            }
            default: break;
        }
        uint64_t own = hash_saves("card", true), other = hash_saves("card", false);
        if (pick(8) == 0) {
            play_n64_mod(pick(200));
            CHECK(hash_saves("card", true) == own);
            continue;
        }
        if (pick(4) == 0) {
            game_save_t save;
            save_history_t history;
            if (get_older(&save, &history)) {
                bool is_own = is_own_save(save.path);
                CHECK(menu.load.emulator.is_atomic == is_own);
                save_history_restore(&save, &history.copies[pick(history.count)], menu.current_time);
                CHECK(is_own ? hash_saves("card", false) == other : hash_saves("card", true) == own);
                restores++;
            }
            continue;
        }
        saves_missing = pick(20) == 0;
        cart_load_err_t err = play(pick(200));
        saves_missing = false;
        bool is_own = is_own_running();
        CHECK(is_own ? hash_saves("card", false) == other : hash_saves("card", true) == own);
        if (err == CART_LOAD_OK) {
            struct stat st;
            CHECK(is_own_save(open_save) == is_own && stat(open_save, &st) == 0 && st.st_size == SAVE_SIZE);
            is_own ? own_starts++ : other_starts++;
        }
    }
    CHECK(own_starts > 50 && other_starts > 50 && restores > 20);
}

/** A Genesis game without a battery has no save: no type, no file, no folder, whatever the settings are. The emulator reads at least 2 MB, so what follows the game is filled. */
static void test_genesis (void) {
    CHECK(system("mkdir -p card/genesis") == 0);
    CHECK(system("find card \\( -name '*.sav' -o -name '*.atomic' -o -name '*.bak*' -o -name saves -o -name save_history \\) | sort > before_genesis.txt") == 0);
    uint8_t head[0x300] = { 0 };
    memcpy(&head[0x100], "SEGA MEGA DRIVE ", 16);
    static const struct { const char *name; size_t size; } games[] = { { "A.md", 300000 }, { "B.gen", 2097152 }, { "C.smd", 2097664 }, { "D.bin", 4096 }, { "E.md", 801 }, { "G.md", 4194304 } };
    put_emulator("card/menu/emulators/atomic64genesis.z64", "Atomic64 Genesis");
    for (int place = 0; place < 2; place++) {
        menu.settings.use_saves_folder = place;
        for (size_t i = 0; i < sizeof(games) / sizeof(games[0]); i++) {
            char path[64];
            snprintf(path, sizeof(path), "card/genesis/%s", games[i].name);
            fill_file(path, games[i].size, 3);
            FILE *f = fopen(path, "r+b");
            if (strstr(path, ".smd")) {
                memcpy(&head[0x280], "EA", 2);
                head[8] = 0xAA;
                head[9] = 0xBB;
            }
            CHECK(f && fwrite(head, 1, sizeof(head), f) == sizeof(head) && fclose(f) == 0);
            open_game(path);
            emulated_game_t game;
            game_save_t save;
            cart_load_choose_emulator(&menu, CART_LOAD_EMU_TYPE_GENESIS);
            CHECK(!strcmp(menu.load.emulator.file, "atomic64genesis.z64"));
            CHECK(cart_load_read_emulated_game(&menu, &game) && game.genesis == GENESIS_GAME && !game.missing_chip && !game.has_nes_battery);
            CHECK(!cart_load_get_emulator_save(&menu, CART_LOAD_EMU_TYPE_GENESIS, &game, &save));
            fills = 0;
            memset(note, 0, sizeof(note));
            open_save[0] = '\0';
            CHECK(cart_load_emulator(&menu, CART_LOAD_EMU_TYPE_GENESIS, NULL) == CART_LOAD_OK);
            CHECK(!memcmp(note, "GSIZ", 4) && ((uint32_t)note[4] << 24 | note[5] << 16 | note[6] << 8 | note[7]) == file_get_size(path));
            CHECK(!open_save[0] && fills == 1 && fill_start == 0x200000 + games[i].size && fill_end == 0x200000 + GENESIS_READ_SIZE);
        }
    }
    // Nothing was created but the games, and an older save is not touched
    CHECK(system("find card \\( -name '*.sav' -o -name '*.atomic' -o -name '*.bak*' -o -name saves -o -name save_history \\) | sort > after_genesis.txt; cmp -s before_genesis.txt after_genesis.txt") == 0);
    // One with a battery has a save of 32 KB
    menu.settings.use_saves_folder = false;
    fill_file("card/genesis/Battery.md", 300000, 3);
    memset(head, 0, sizeof(head));
    memcpy(&head[0x100], "SEGA MEGA DRIVE ", 16);
    memcpy(&head[0x1B0], "RA\xF8 \x00\x20\x00\x01\x00\x20\x3F\xFF", 12);
    FILE *b = fopen("card/genesis/Battery.md", "r+b");
    CHECK(b && fwrite(head, 1, sizeof(head), b) == sizeof(head) && fclose(b) == 0);
    open_game("card/genesis/Battery.md");
    cart_load_choose_emulator(&menu, CART_LOAD_EMU_TYPE_GENESIS);
    open_save[0] = '\0';
    CHECK(cart_load_emulator(&menu, CART_LOAD_EMU_TYPE_GENESIS, NULL) == CART_LOAD_OK);
    CHECK(!strcmp(open_save, "card/genesis/Battery.sav") && file_get_size(open_save) == 32768);
    // A text file with a name of games
    FILE *f = fopen("card/genesis/README.md", "wb");
    CHECK(f && fputs("# Title\n\nAbout SEGA games.\n", f) >= 0 && fclose(f) == 0);
    open_game("card/genesis/README.md");
    emulated_game_t game;
    CHECK(cart_load_read_emulated_game(&menu, &game) && game.genesis == GENESIS_NOT_A_GAME);
    fill_file("card/genesis/F.md", 4194305, 3);
    f = fopen("card/genesis/F.md", "r+b");
    CHECK(f && fseek(f, 0x100, SEEK_SET) == 0 && fwrite("SEGA", 1, 4, f) == 4 && fclose(f) == 0);
    open_game("card/genesis/F.md");
    CHECK(cart_load_read_emulated_game(&menu, &game) && game.genesis == GENESIS_TOO_LARGE);
    // The other emulators never ask
    open_game("card/Game.gb");
    CHECK(cart_load_read_emulated_game(&menu, &game) && game.genesis == GENESIS_GAME);
    CHECK(system("rm -r card/genesis card/menu/emulators/atomic64genesis.z64") == 0);
}

void suspend_stage_emulator (size_t rom_size, size_t save_size, bool enabled) {}

int main (void) {
    CHECK(system("mkdir -p card/menu/emulators card/folder") == 0);
    save_history_use_folder("card/menu/save_history");
    for (int i = 0; i < GAMES; i++) {
        fill_file(games[i], 32 * KB, i < 5 ? 10 : 10 + i);
    }
    fill_file("card/Game.z64", 32 * KB, 99);
    menu.load.rom_path = path_create("card/Game.z64");
    strcpy(menu.load.rom_info.settings.mod, "atomic");
    test_genesis();
    test_paths();

    // gb64 saved this game. Our emulator starts it, whatever its file is called, and saves too.
    for (int renamed = 0; renamed < 2; renamed++) {
        put_emulator(GB64_FILE, renamed ? "Atomic64 Game Boy" : "");
        if (!renamed) {
            put_emulator(OWN_FILE, "Atomic64 Game Boy");
        } else {
            remove(OWN_FILE);
        }
        open_game("card/Game.gb");
        fill_file("card/Game.sav", SAVE_SIZE, 7);
        uint64_t before = hash_saves("card", false);
        menu.settings.game_boy_emulator = GAME_BOY_ATOMIC;
        CHECK(play(50) == CART_LOAD_OK && is_own_running());
        CHECK(hash_saves("card", false) == before);
        CHECK(file_get_size("card/Game.gb.atomic") == SAVE_SIZE);
    }
    put_emulator(GB64_FILE, "");
    put_emulator(OWN_FILE, "Atomic64 Game Boy");

    // A save that is too large for it stays as it is.
    fill_file("card/Game.gb.atomic", SAVE_SIZE + 48, 9);
    uint64_t before = hash_saves("card", true) + hash_saves("card", false);
    CHECK(play(50) == CART_LOAD_ERR_SAVE_TOO_LARGE && !open_save[0]);
    CHECK(hash_saves("card", true) + hash_saves("card", false) == before);
    CHECK(system("rm -r card/menu/save_history; rm card/Game.gb.atomic") == 0);
    test_older_saves();
    test_long_names();
    test_any_order();
    return 0;
}
