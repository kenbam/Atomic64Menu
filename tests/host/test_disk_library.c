#include <assert.h>

static unsigned long long fake_time;
#define get_ticks_us() (fake_time += 1000)

#include "menu/card_walk.c"
#include "menu/disk_library.c"
#include "menu/disk_match.c"
#include "menu/game_type.c"
#include "menu/path.c"
#include "utils/fs.c"

void sound_poll_if_low(void) {}

bool sector_cache_make_directory(const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

static int files_opened;

/** The test files start with the ID, and the region or the version. */
static bool read_start(const char *path, char out[5]) {
    char real[4200];
    snprintf(real, sizeof(real), "card%s", strip_fs_prefix((char *)path));
    FILE *f = fopen(real, "rb");
    if (!f) {
        return false;
    }
    files_opened++;
    bool ok = fread(out, 5, 1, f) == 1;
    fclose(f);
    return ok;
}

/** Takes two steps. */
void disk_label_open(disk_label_t *label, path_t *path) {
    char start[5];
    *label = (disk_label_t) { .err = DISK_ERR_INVALID };
    if (read_start(path_get(path), start)) {
        *label = (disk_label_t) { .copy = 2, .disk.region = start[4] - '0' };
        memcpy(label->disk.id, start, 4);
    }
}

bool disk_label_poll(disk_label_t *label) {
    return label->copy == 0 || --label->copy == 0;
}

void disk_label_close(disk_label_t *label) {}

rom_err_t rom_info_read_code(const char *path, char game_code_out[4], uint8_t *version_out) {
    char start[5];
    if (!read_start(path, start)) {
        return ROM_ERR_LOAD_IO;
    }
    memcpy(game_code_out, start, 4);
    *version_out = start[4] - '0';
    return ROM_OK;
}

static void add(const char *path, const char *start) {
    char real[4200];
    snprintf(real, sizeof(real), "card/%s", path);
    for (char *c = real; *c; c++) {
        if (*c == '/') {
            *c = '\0';
            mkdir(real, 0777);
            *c = '/';
        }
    }
    FILE *f = fopen(real, "wb");
    assert(f);
    fwrite(start, 5, 1, f);
    fclose(f);
}

static bool is(const char *path, const char *expected) {
    return path && strcmp(path, expected) == 0;
}

static int finish(void) {
    int calls = 1;
    while (!disk_library_poll("sd:/", 4000)) {
        calls++;
    }
    return calls;
}

static void finish_all_roms(const disk_info_t *disk) {
    while (!disk_library_poll_all_roms("sd:/", disk, 4000));
}

/** The folder with the disks comes before the rest of the card. */
static void check_likely_first(void) {
    bool perfect = false;
    while (!perfect) {
        assert(!disk_library_poll("sd:/", 1500));
        disk_library_find_disk("CFZJ", 0, 16, &perfect);
    }
    // Only the disks in it were opened, no ROM.
    assert(files_opened <= 4 && !disk_library_likely_folders_done());
    disk_library_forget();
    files_opened = 0;
}

int main(void) {
    char folder[] = "/tmp/disk_library_XXXXXX";
    assert(mkdtemp(folder) && chdir(folder) == 0);

    // The last character is the region of a disk (0 development, 1 Japan, 2 USA), or the version of a ROM.
    char jp[] = "EFZJ0", us[] = "EFZE0", mario[] = "ELBJ0", paint[] = "DMPJ0", talent[] = "DMTJ0";
    jp[4] = mario[4] = paint[4] = talent[4] = '0' + DISK_REGION_JAPANESE;
    us[4] = '0' + DISK_REGION_USA;
    add("64DD/F-Zero X Expansion Kit/F-Zero X - Expansion Kit.ndd", jp);
    add("64DD/T-En kit.ndd", us);
    add("64DD/Paint Studio.ndd", paint);
    add("64DD/Talent Studio.NDD", talent);
    add("64DD/._Talent Studio.ndd", talent);
    add("menu/Talent Studio copy.ndd", talent);
    add("JP/F-Zero X (Japan).z64", "CFZJ0");
    add("JP/saves/F-Zero X (Japan).z64", "CFZJ0");
    add("JP/Other.z64", "NSMJ0");
    add("US/F-Zero X (USA).z64", "CFZE0");
    add("US/F-Zero X (USA) [Hack].z64", "CFZE0");
    add("JP/party.z64", "CLBJ0");

    check_likely_first();

    // It takes many calls, and starts over when it was forgotten halfway.
    assert(!disk_library_poll("sd:/", 4000));
    disk_library_forget();
    assert(finish() > 3 && disk_library_likely_folders_done());
    int opened = files_opened;
    assert(opened == 7);
    assert(finish() == 1 && files_opened == opened);

    assert(disk_library_disk_count() == 4);
    bool perfect;

    disk_info_t disk = { .id = "EFZJ", .region = DISK_REGION_JAPANESE };
    assert(disk_library_has_perfect_game(&disk));
    assert(is(disk_library_find_game(&disk), "sd:/JP/F-Zero X (Japan).z64"));
    assert(disk_library_next_game(&disk, "sd:/JP/F-Zero X (Japan).z64") == NULL);

    disk_info_t usa = { .id = "EFZE", .region = DISK_REGION_USA };
    assert(is(disk_library_find_game(&usa), "sd:/US/F-Zero X (USA).z64"));
    const char *other = disk_library_next_game(&usa, "sd:/US/F-Zero X (USA).z64");
    assert(is(other, "sd:/US/F-Zero X (USA) [Hack].z64"));
    assert(is(disk_library_next_game(&usa, other), "sd:/US/F-Zero X (USA).z64"));

    assert(is(disk_library_find_disk("CFZJ", 0, 16, &perfect), "sd:/64DD/F-Zero X Expansion Kit/F-Zero X - Expansion Kit.ndd"));
    assert(is(disk_library_find_disk("CFZE", 0, 16, &perfect), "sd:/64DD/T-En kit.ndd") && perfect);
    assert(disk_library_find_disk("NSMJ", 0, 16, &perfect) == NULL && !perfect);
    assert(disk_library_find_disk("CZLJ", 0, 16, &perfect) == NULL);
    assert(is(disk_library_find_moved_disk("sd:/old/T-En kit.ndd"), "sd:/64DD/T-En kit.ndd"));

    disk_info_t paint_disk = { .id = "DMPJ", .region = DISK_REGION_JAPANESE };
    const char *paths[3];
    assert(disk_library_find_set("sd:/64DD/Paint Studio.ndd", &paint_disk, paths, 3) == 2);
    assert(is(paths[0], "sd:/64DD/Talent Studio.NDD"));
    assert(is(paths[1], "sd:/64DD/F-Zero X Expansion Kit/F-Zero X - Expansion Kit.ndd"));

    // A game with an unusual name is only found by opening every ROM.
    disk_info_t party = { .id = "ELBJ", .region = DISK_REGION_JAPANESE };
    assert(disk_library_find_game(&party) == NULL && !disk_library_has_perfect_game(&party));
    finish_all_roms(&party);
    assert(is(disk_library_find_game(&party), "sd:/JP/party.z64"));

    // A game that is not there is searched once.
    disk_info_t zelda = { .id = "EZLJ", .region = DISK_REGION_JAPANESE };
    finish_all_roms(&zelda);
    assert(disk_library_find_game(&zelda) == NULL);
    opened = files_opened;
    finish_all_roms(&zelda);
    assert(files_opened == opened);

    // Leaving halfway leaks nothing.
    disk_library_forget();
    finish();
    disk_library_poll_all_roms("sd:/", &zelda, 4000);
    disk_library_forget();

    char command[64];
    snprintf(command, sizeof(command), "rm -r %s", folder);
    return system(command);
}
