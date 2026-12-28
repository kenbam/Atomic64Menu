#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "boot/cic.h"
#include "host.h"
#include "libdragon.h"
#include "menu/library_check.h"
#include "menu/rom_info.h"
#include "menu/rom_metadata.h"
#include "utils/fs.h"

bool library_check_is_missing (int game) { return false; }
bool is_memory_expanded (void) { return true; }
bool memory_is_free (size_t bytes) { return true; }
size_t memory_left (void) { return 1 << 30; }

bool directory_exists (char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void write_rom (const char *path, const char *game_code, uint8_t version) {
    uint8_t header[4096] = { 0x80, 0x37, 0x12, 0x40 };
    memcpy(&header[0x20], "A TITLE FULL OF TEXT", 20);
    memcpy(&header[0x3B], game_code, 4);
    header[0x3F] = version;
    header[0x10] = version + 1;
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(header, 1, sizeof(header), f) == sizeof(header) && fclose(f) == 0);
}

static int boot_codes_checked;

/** The last byte says what it is. */
cic_type_t __wrap_cic_detect (uint8_t *ipl3) {
    boot_codes_checked++;
    return ipl3[IPL3_LENGTH - 1];
}

static void write_game (const char *path, uint8_t cic) {
    write_rom(path, "NCIE", 0);
    FILE *f = fopen(path, "r+b");
    CHECK(f && fseek(f, 0x40 + IPL3_LENGTH - 1, SEEK_SET) == 0 && fputc(cic, f) == cic && fclose(f) == 0);
}

static rom_cic_type_t load_cic_type (const char *file) {
    static rom_info_t rom_info;
    path_t *path = path_create(file);
    CHECK(rom_config_load(path, &rom_info) == ROM_OK);
    path_free(path);
    return rom_info.cic_type;
}

/** The type is remembered for a boot code, never for a file. With a wrong one the game doesn't start. */
static void test_cic (void) {
    mkdir("cic", 0755);
    mkdir("cic/sub", 0755);
    write_game("cic/game.z64", CIC_x102);
    write_game("cic/sub/game.z64", CIC_x105);
    CHECK(load_cic_type("cic/game.z64") == ROM_CIC_TYPE_x102);
    CHECK(load_cic_type("cic/sub/game.z64") == ROM_CIC_TYPE_x105);
    CHECK(load_cic_type("cic/game.z64") == ROM_CIC_TYPE_x102);
    CHECK(boot_codes_checked == 2);

    // Another game under the same name, and back
    write_game("cic/game.z64", CIC_x106);
    CHECK(load_cic_type("cic/game.z64") == ROM_CIC_TYPE_x106);
    write_game("cic/game.z64", CIC_x102);
    CHECK(load_cic_type("cic/game.z64") == ROM_CIC_TYPE_x102);
    CHECK(boot_codes_checked == 3);

    // More of them than it remembers
    for (int round = 0; round < 3; round++) {
        for (int cic = CIC_5101; cic < CIC_UNKNOWN; cic++) {
            write_game("cic/game.z64", cic);
            rom_cic_type_t type = load_cic_type("cic/game.z64");
            CHECK(type == load_cic_type("cic/game.z64"));
            CHECK((type == ROM_CIC_TYPE_x105) == (cic == CIC_x105) && (type == ROM_CIC_TYPE_5101) == (cic == CIC_5101));
        }
    }
    remove("cic/game.z64");
    remove("cic/sub/game.z64");
}

static void test_lookup (void) {
    mkdir("roms", 0755);
    mkdir("roms/sub", 0755);
    mkdir("menu", 0755);
    char path[64];
    for (int i = 0; i < 200; i++) {
        snprintf(path, sizeof(path), "roms/game%d.z64", i);
        char code[8];
        snprintf(code, sizeof(code), "N%03d", i);
        write_rom(path, code, 0);
    }
    write_rom("roms/sub/target.z64", "NXXE", 3);
    write_file("roms/short.z64", "short");

    char id[ROM_STABLE_ID_LENGTH], full_id[ROM_STABLE_ID_LENGTH], found[512];
    CHECK(rom_info_get_stable_id_for_path("roms/sub/target.z64", id, sizeof(id)));
    CHECK(strncmp(id, "NXXE-03-", 8) == 0);
    CHECK(!rom_info_get_stable_id_for_path("roms/short.z64", full_id, sizeof(full_id)));

    // A game for an emulator has no such header.
    write_rom("roms/game.nes", "NXXE", 3);
    CHECK(!rom_info_get_stable_id_for_path("roms/game.nes", full_id, sizeof(full_id)));

    // The full loader gives the same ID.
    static rom_info_t rom_info;
    path_t *rom_path = path_create("roms/sub/target.z64");
    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    CHECK(rom_info_get_stable_id(&rom_info, full_id, sizeof(full_id)) && strcmp(id, full_id) == 0);
    path_free(rom_path);

    CHECK(rom_info_resolve_stable_id_path("./", id, "roms/gone.z64", found, sizeof(found)));
    CHECK(strcmp(found, "./roms/sub/target.z64") == 0);
    // A hack has the game code of the original, but is another game.
    write_rom("roms/hack.z64", "NXXE", 4);
    write_rom("roms/sub/moved.z64", "NXXE", 5);
    CHECK(rom_info_get_stable_id_for_path("roms/sub/moved.z64", id, sizeof(id)));
    CHECK(rom_info_resolve_stable_id_path("./", id, "/old/moved.z64", found, sizeof(found)));
    CHECK(strcmp(found, "./roms/sub/moved.z64") == 0);
    CHECK(!rom_info_resolve_stable_id_path("./", "NXXE-99-0000000000000000", "/old/moved.z64", found, sizeof(found)));

    // roms/broken.z64 can't be read, so it may be the missing game and the search is repeated.
    break_file("roms/broken.z64");
    write_rom("roms/a.z64", "NAAA", 1);
    CHECK(rom_info_get_stable_id_for_path("roms/a.z64", id, sizeof(id)));
    remove("roms/a.z64");
    CHECK(!rom_info_resolve_stable_id_path("./", id, NULL, found, sizeof(found)));
    write_rom("roms/a.z64", "NAAA", 1);
    CHECK(rom_info_resolve_stable_id_path("./", id, NULL, found, sizeof(found)));

    // A complete search is not repeated until a file is added. A file too short to be a ROM is no error.
    remove("roms/broken.z64");
    write_rom("roms/b.z64", "NBBB", 1);
    CHECK(rom_info_get_stable_id_for_path("roms/b.z64", id, sizeof(id)));
    remove("roms/b.z64");
    CHECK(!rom_info_resolve_stable_id_path("./", id, NULL, found, sizeof(found)));
    write_rom("roms/b.z64", "NBBB", 1);
    CHECK(!rom_info_resolve_stable_id_path("./", id, NULL, found, sizeof(found)));
    rom_info_forget_missing();
    CHECK(rom_info_resolve_stable_id_path("./", id, NULL, found, sizeof(found)));
    CHECK(!rom_info_resolve_stable_id_path("./", "ZZZZ-00-0000000000000000", NULL, found, sizeof(found)));
}

static void test_config (void) {
    static rom_info_t rom_info;
    path_t *path = path_create("roms/sub/target.z64");

    // Automatic is the default, so there is nothing to save.
    CHECK(rom_config_override_save_type(path, &rom_info, SAVE_TYPE_AUTOMATIC) == ROM_OK);
    CHECK(!file_exists("roms/sub/target.ini"));

    CHECK(rom_config_override_save_type(path, &rom_info, SAVE_TYPE_SRAM_BANKED) == ROM_OK);
    CHECK(rom_config_setting_set_cheats(path, &rom_info, true) == ROM_OK);
    CHECK(rom_config_load(path, &rom_info) == ROM_OK);
    CHECK(rom_info.settings.cheats_enabled && rom_info_get_save_type(&rom_info) == SAVE_TYPE_SRAM_BANKED);

    // Another ROM without a config doesn't inherit the override.
    path_t *other = path_create("roms/game1.z64");
    CHECK(rom_config_load(other, &rom_info) == ROM_OK && !rom_info.boot_override.save);
    rom_load_options_t options = { 0 };
    CHECK(rom_config_load(path, &rom_info) == ROM_OK && rom_info.boot_override.save);
    CHECK(rom_config_load_ex(other, &rom_info, &options) == ROM_OK && !rom_info.boot_override.save);
    path_free(other);

    // Off unless the player turns it on, and off leaves nothing behind.
    CHECK(!rom_info.settings.in_game_panel);
    CHECK(rom_config_setting_set_in_game_panel(path, &rom_info, true) == ROM_OK);
    CHECK(rom_config_load(path, &rom_info) == ROM_OK && rom_info.settings.in_game_panel);
    CHECK(rom_config_setting_set_in_game_panel(path, &rom_info, false) == ROM_OK);
    CHECK(rom_config_load(path, &rom_info) == ROM_OK && !rom_info.settings.in_game_panel);

    // A full card keeps the old config.
    fill_card("roms/sub/target.ini");
    CHECK(rom_config_setting_set_virtual_pak_slot(path, &rom_info, 3) == ROM_ERR_SAVE_IO);
    CHECK(rom_config_load(path, &rom_info) == ROM_OK);
    CHECK(rom_info.settings.cheats_enabled && rom_info.settings.virtual_pak_slot == 1);
    remove("roms/sub/target.ini.tmp");
    path_free(path);
}

static void test_metadata (void) {
    CHECK(system("mkdir -p menu/metadata/N/X/X/E") == 0);
    write_file("menu/metadata/N/X/X/E/metadata.ini",
        "garbage\n=\n[meta]\n[\nname = A Game\nplayers = 1-4\nrelease-date = 1998-01-01\n"
        "long-desc = story.txt\n[curated]\nhook = my_hook.txt\nvibe =\ncontext = missing.txt\n");
    write_file("menu/metadata/N/X/X/E/story.txt", "The story");
    write_file("menu/metadata/N/X/X/E/description.txt", "Not this one");
    write_file("menu/metadata/N/X/X/E/my_hook.txt", "A hook");
    write_file("menu/metadata/N/X/X/E/hook.txt", "Not this one");
    write_file("menu/metadata/N/X/X/E/vibe.txt", "A vibe");
    write_file("menu/metadata/N/X/X/E/trivia.txt", "Some trivia");
    char path[128];
    for (int i = 0; i < 60; i++) {
        snprintf(path, sizeof(path), "menu/metadata/N/X/X/E/file%d.png", i);
        write_file(path, "");
    }
    static rom_info_t rom_info;
    path_t *rom_path = path_create("roms/sub/target.z64");
    path_t *prefixed = path_create("X:/roms/sub/target.z64");
    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    rom_metadata_load(prefixed, &rom_info, true);
    CHECK(strcmp(rom_info.metadata.name, "A Game") == 0);
    CHECK(rom_info.metadata.players_min == 1 && rom_info.metadata.players_max == 4);
    CHECK(rom_info.metadata.release_year == 1998);
    CHECK(strcmp(rom_info.metadata.trivia, "Some trivia") == 0);
    CHECK(strcmp(rom_info.metadata.long_desc, "The story") == 0);
    CHECK(strcmp(rom_info.metadata.hook, "A hook") == 0);
    CHECK(strcmp(rom_info.metadata.vibe, "A vibe") == 0);
    CHECK(rom_info.metadata.context[0] == '\0' && rom_info.metadata.warnings[0] == '\0');

    // Without a description the directory for all regions fills the gaps.
    write_file("menu/metadata/N/X/X/E/metadata.ini", "[meta]\nname = A Game\n");
    CHECK(remove("menu/metadata/N/X/X/E/description.txt") == 0);
    write_file("menu/metadata/N/X/X/metadata.ini", "[meta]\nname = Other\ndeveloper = Someone\n");
    write_file("menu/metadata/N/X/X/description.txt", "For all regions");
    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    rom_metadata_load(prefixed, &rom_info, true);
    CHECK(strcmp(rom_info.metadata.name, "A Game") == 0);
    CHECK(strcmp(rom_info.metadata.developer, "Someone") == 0);
    CHECK(strcmp(rom_info.metadata.long_desc, "For all regions") == 0);
    path_free(rom_path);
    path_free(prefixed);

    char list[16];
    rom_metadata_format_list(list, sizeof(list), "Action,3D, Gol");
    CHECK(strcmp(list, "Action, 3D, Gol") == 0);
    rom_metadata_format_list(list, sizeof(list), "Action,3D, Golf");
    CHECK(strcmp(list, "Action, 3D") == 0);
    rom_metadata_format_list(list, sizeof(list), "Golf,");
    CHECK(strcmp(list, "Golf") == 0);
    rom_metadata_format_list(list, sizeof(list), "First-Person Shooter");
    CHECK(strcmp(list, "") == 0);
}

/** The tools read the same table in tests/host/test_make_library_index.py. */
static void test_metadata_table (void) {
    CHECK(system("mkdir -p menu/metadata/N/T/B/E") == 0);
    write_rom("roms/sub/table.z64", "NTBE", 0);
    path_t *rom_path = path_create("X:/roms/sub/table.z64");
    char *table = read_file("metadata.txt");
    CHECK(table);
    strtok(table, "\n");
    for (char *line; (line = strtok(NULL, "\n"));) {
        char *expected = strchr(line, '\t');
        *expected++ = '\0';
        char ini[512];
        char *end = ini;
        for (char *c = line; *c; c++) {
            if (strncmp(c, "\\ufeff", 6) == 0) {
                end = stpcpy(end, "\xEF\xBB\xBF");
                c += 5;
            } else if (*c == '\\') {
                *end++ = *++c == 'n' ? '\n' : '\r';
            } else {
                *end++ = *c;
            }
        }
        *end = '\0';
        write_file("menu/metadata/N/T/B/E/metadata.ini", ini);

        static rom_info_t rom_info;
        CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
        char found[512];
        int length = snprintf(found, sizeof(found), "%s|%s|%s|%s|%s", rom_info.metadata.name, rom_info.metadata.author, rom_info.metadata.developer,
            rom_info.metadata.genre, rom_info.metadata.series);
        int32_t numbers[] = { rom_info.metadata.players_min, rom_info.metadata.players_max, rom_info.metadata.release_year };
        for (int i = 0; i < 3; i++) {
            length += snprintf(&found[length], sizeof(found) - length, numbers[i] < 0 ? "|" : "|%ld", (long)numbers[i]);
        }
        if (strcmp(found, expected) != 0) {
            fprintf(stderr, "%s\n%s\n%s\n", line, expected, found);
            CHECK(false);
        }
    }
    free(table);
    path_free(rom_path);
}

/** Writes menu/texts.pack with one game. "|" ends a name or a text. */
static void write_pack (const char *code, const char *body, bool first) {
    struct { uint32_t magic, count, checksum, flags; uint64_t key; uint32_t offset, size; } pack = {
        .magic = 0x54585432, .count = 1, .checksum = 2166136261u, .flags = first, .offset = 32, .size = strlen(body),
        .key = (uint32_t)code[0] << 24 | code[1] << 16 | code[2] << 8 | code[3],
    };
    pack.checksum = (pack.checksum ^ pack.flags) * 16777619u;
    for (int i = 4; i < 8; i++) {
        pack.checksum = (pack.checksum ^ ((uint32_t *)&pack)[i]) * 16777619u;
    }
    FILE *f = fopen("menu/texts.pack", "wb");
    fwrite(&pack, sizeof(pack), 1, f);
    uint32_t checksum = 2166136261u;
    for (const char *c = body; *c; c++) {
        checksum = (checksum ^ (uint8_t)(*c == '|' ? '\0' : *c)) * 16777619u;
    }
    fwrite(&checksum, sizeof(checksum), 1, f);
    for (const char *c = body; *c; c++) {
        fputc(*c == '|' ? '\0' : *c, f);
    }
    fclose(f);
}

static void test_pack (void) {
    CHECK(system("mkdir -p menu") == 0);
    write_pack("NYYE", "metadata.ini|[meta]\nname = Packed\ndeveloper = Dev\nshort-desc = Short\nlong-desc = story.txt\n[curated]\nhook = hook.txt|"
        "hook.txt|Packed hook|story.txt|Packed story|trivia.txt|Packed trivia|vibe.txt|Packed vibe|", false);
    write_rom("roms/sub/packed.z64", "NYYE", 0);
    static rom_info_t rom_info;
    path_t *rom_path = path_create("X:/roms/sub/packed.z64");

    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    CHECK(strcmp(rom_info.metadata.name, "Packed") == 0 && strcmp(rom_info.metadata.long_desc, "Packed story") == 0);
    CHECK(strcmp(rom_info.metadata.hook, "Packed hook") == 0 && strcmp(rom_info.metadata.trivia, "Packed trivia") == 0);

    // One text of the player, one that they removed, and a fact. The pack has the rest.
    CHECK(system("mkdir -p menu/metadata/N/Y/Y/E") == 0);
    write_file("menu/metadata/N/Y/Y/E/hook.txt", "My hook");
    write_file("menu/metadata/N/Y/Y/E/vibe.txt", "");
    write_file("menu/metadata/N/Y/Y/E/metadata.ini", "[meta]\nname = Mine\n");
    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    CHECK(strcmp(rom_info.metadata.name, "Mine") == 0 && strcmp(rom_info.metadata.developer, "Dev") == 0);
    CHECK(strcmp(rom_info.metadata.hook, "My hook") == 0 && strcmp(rom_info.metadata.trivia, "Packed trivia") == 0);
    CHECK(rom_info.metadata.vibe[0] == '\0');
    write_file("menu/metadata/N/Y/Y/E/description.txt", "My story");
    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    CHECK(strcmp(rom_info.metadata.long_desc, "My story") == 0);
    path_free(rom_path);
}

/** Runs in a process of its own, because the pack is only read once. */
static void test_first_pack (void) {
    CHECK(system("mkdir -p menu/my-texts/NYYE menu/metadata/N/Y/Y/E") == 0);
    write_file("menu/metadata/N/Y/Y/E/metadata.ini", "[meta]\nname = Old\nseries = Old\n");
    write_file("menu/metadata/N/Y/Y/E/hook.txt", "Old hook");
    write_file("menu/my-texts/NYYE/trivia.txt", "My trivia");
    write_file("menu/my-texts/NYYE/description.txt", "");
    write_pack("NYYE", "metadata.ini|[meta]\nname = Packed\nshort-desc = Short\nlong-desc = story.txt|hook.txt|Packed hook|story.txt|Packed story|"
        "trivia.txt|Packed trivia|", true);
    write_rom("roms/sub/packed.z64", "NYYE", 0);
    static rom_info_t rom_info;
    path_t *rom_path = path_create("X:/roms/sub/packed.z64");
    CHECK(rom_config_load(rom_path, &rom_info) == ROM_OK);
    CHECK(strcmp(rom_info.metadata.name, "Packed") == 0 && rom_info.metadata.series[0] == '\0');
    CHECK(strcmp(rom_info.metadata.hook, "Packed hook") == 0 && strcmp(rom_info.metadata.trivia, "My trivia") == 0);
    CHECK(rom_info.metadata.long_desc[0] == '\0');
    path_free(rom_path);
    CHECK(system("rm -r menu") == 0);
}

int main (void) {
    test_cic();
    test_lookup();
    test_config();
    CHECK(symlink(".", "X:") == 0);
    pid_t child = fork();
    if (child == 0) {
        test_first_pack();
        exit(0);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child && status == 0);
    test_pack();    // Before the others, because the pack is only looked for once
    test_metadata();
    test_metadata_table();
    return 0;
}
