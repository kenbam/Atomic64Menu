#include <assert.h>

#include "menu/disk_match.c"

static disk_info_t make_disk(const char *id, disk_region_t region) {
    disk_info_t disk = { .region = region };
    memcpy(disk.id, id, 4);
    return disk;
}

static void check_game_code(const char *id, disk_region_t region, const char *expected) {
    disk_info_t disk = make_disk(id, region);
    char code[5];
    bool needs_game = disk_match_game_code(&disk, code);
    assert(needs_game == (expected != NULL));
    assert(!expected || strcmp(code, expected) == 0);
}

static void test_game_code(void) {
    check_game_code("EFZJ", DISK_REGION_JAPANESE, "CFZJ");
    check_game_code("EFZE", DISK_REGION_USA, "CFZE");
    check_game_code("EFZJ", DISK_REGION_USA, "CFZE");           // Translations keep the ID but change the region
    check_game_code("EFZE", DISK_REGION_DEVELOPMENT, "CFZE");
    check_game_code("EZLJ", DISK_REGION_JAPANESE, "CZLJ");
    check_game_code("EPSJ", DISK_REGION_JAPANESE, "CPSJ");
    check_game_code("ZP2J", DISK_REGION_JAPANESE, "CP2J");
    check_game_code("DEZA", DISK_REGION_DEVELOPMENT, "CDZJ");
    check_game_code("DMPJ", DISK_REGION_JAPANESE, NULL);
    check_game_code("DPGJ", DISK_REGION_JAPANESE, NULL);        // Golf, not a Pokémon disk
    check_game_code("TEST", DISK_REGION_DEVELOPMENT, NULL);
    check_game_code("\0\0\0\0", DISK_REGION_JAPANESE, NULL);

    assert(strcmp(disk_match_game_title("CFZE"), "F-Zero X") == 0);
    assert(disk_match_game_title("NSME") == NULL);
    assert(disk_match_game_title("CXXE") == NULL);
}

static void test_game_score(void) {
    disk_info_t usa = make_disk("EFZE", DISK_REGION_USA);
    disk_info_t zelda = make_disk("EZLJ", DISK_REGION_JAPANESE);
    disk_info_t dezaemon = make_disk("DEZA", DISK_REGION_DEVELOPMENT);
    int64_t mb = 1024 * 1024;

    int clean = disk_match_game_score(&usa, "CFZE", 0, 16 * mb, "F-Zero X (USA).z64");
    assert(clean > 0);
    assert(disk_match_game_score(&usa, "CFZJ", 0, 16 * mb, "F-Zero X (Japan).z64") == 0);
    assert(disk_match_game_score(&usa, "CZLE", 0, 32 * mb, "Zelda.z64") == 0);
    assert(disk_match_game_score(&usa, "CFZE", 0, 66 * mb, "F-Zero X - Expansion Kit.z64") == 0);
    int hack = disk_match_game_score(&usa, "CFZE", 0, 16 * mb, "F-Zero X [Hack].z64");
    assert(hack > 0 && hack < clean);
    assert(disk_match_game_score(&usa, "CFZE", 0, 16 * mb, "F-Zero X (U) [!].z64") == clean);

    // The GameCube version has no 64DD support.
    assert(disk_match_game_score(&zelda, "CZLJ", 0, 32 * mb, "Zelda.z64") > 0);
    assert(disk_match_game_score(&zelda, "CZLJ", 0x0F, 32 * mb, "Zelda.z64") == 0);

    // This one is the same game with a translation.
    int japan = disk_match_game_score(&dezaemon, "CDZJ", 0, 16 * mb, "Dezaemon 3D (Japan).z64");
    int other = disk_match_game_score(&dezaemon, "CDZE", 0, 16 * mb, "Dezaemon 3D (T-En).z64");
    assert(other > 0 && other < japan);
}

static void test_likely_names(void) {
    assert(disk_match_name_is_likely("F-ZERO X (USA).z64"));
    assert(disk_match_name_is_likely("Zelda no Densetsu - Toki no Ocarina (Japan).z64"));
    assert(!disk_match_name_is_likely("Super Mario 64 (USA).z64"));
    assert(!disk_match_name_is_likely(""));

    assert(disk_match_folder_priority("sd:/dd/F-Zero X - Expansion Kit (Japan)") == 3);
    assert(disk_match_folder_priority("sd:/64dd/Japan") == 2);
    assert(disk_match_folder_priority("sd:/N64 - USA") == 1);
    assert(disk_match_folder_priority("sd:/NES") == 0);
}

static void test_ipl(void) {
    uint8_t header[64] = { 0x80, 0x27, 0x07, 0x40 };
    memcpy(&header[0x3B], "NDDJ", 4);
    header[0x3F] = 2;
    assert(disk_match_ipl_version(disk_match_ipl(DISK_REGION_JAPANESE), header) == 3);
    assert(disk_match_ipl_version(disk_match_ipl(DISK_REGION_USA), header) == 0);
    assert(disk_match_ipl_version(disk_match_ipl(DISK_REGION_DEVELOPMENT), header) == 0);
    header[0] = 0x37;
    assert(disk_match_ipl_version(disk_match_ipl(DISK_REGION_JAPANESE), header) == 0);
}

static void test_set(void) {
    disk_info_t paint = make_disk("DMPJ", DISK_REGION_JAPANESE);
    disk_info_t talent = make_disk("DMTJ", DISK_REGION_JAPANESE);
    disk_info_t giants = make_disk("DKKJ", DISK_REGION_JAPANESE);
    disk_info_t giants_base = make_disk("DKDJ", DISK_REGION_JAPANESE);
    disk_info_t beta = make_disk("DMTJ", DISK_REGION_DEVELOPMENT);
    int position;

    const char *here = "sd:/dd/Paint Studio (Japan).ndd";
    int near = disk_match_set_score(&paint, here, &talent, "sd:/dd/Talent Studio (Japan).ndd", &position);
    assert(near > 0 && position == 1);
    int far = disk_match_set_score(&paint, here, &talent, "sd:/other/Talent Studio (Japan) [T-En].ndd", &position);
    assert(far > 0 && far < near);
    assert(disk_match_set_score(&paint, here, &paint, here, &position) == 0);
    assert(disk_match_set_score(&paint, here, &beta, "sd:/dd/Talent Studio (Japan).ndd", &position) == 0);
    assert(disk_match_set_score(&paint, here, &giants, "sd:/dd/x.ndd", &position) == 0);

    // Only the expansion asks for the other disk.
    assert(disk_match_set_score(&giants, "sd:/a.ndd", &giants_base, "sd:/b.ndd", &position) > 0);
    assert(disk_match_has_set(&giants));
    assert(!disk_match_has_set(&giants_base));

    // Names without an extension or tags
    disk_match_set_score(&paint, "a", &talent, "b", &position);
    assert(position == 1);
}

int main(void) {
    test_game_code();
    test_game_score();
    test_likely_names();
    test_ipl();
    test_set();
    return 0;
}
