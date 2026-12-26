#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "libdragon.h"
#include "menu/save_history.h"

#define NOW     (1782655380)    // 2026-06-28 14:03 UTC
#define DAY     (24 * 60 * 60)
#define KB      (1024)
#define SIZE    (2 * KB)

static save_history_t history;
static int present_index;
static game_save_t game;

void sound_poll_if_low (void) {}

static void set_game (const char *path, const char *id, size_t size) {
    CHECK(save_history_set_path(&game, path));
    snprintf(game.game, sizeof(game.game), "%s", id);
    game.size = size;
}

static uint8_t get_byte (int seed, size_t i) {
    return (i * 31) + (i >> 8) + seed;
}

static void write_save (const char *path, int seed, size_t size) {
    FILE *f = fopen(path, "wb");
    CHECK(f);
    for (size_t i = 0; i < size; i++) {
        fputc(get_byte(seed, i), f);
    }
    fclose(f);
}

static bool is_save (const char *path, int seed, size_t size) {
    struct stat st;
    if (stat(path, &st) || (size_t)st.st_size != size) {
        return false;
    }
    FILE *f = fopen(path, "rb");
    bool same = true;
    for (size_t i = 0; i < size; i++) {
        same &= fgetc(f) == get_byte(seed, i);
    }
    fclose(f);
    return same;
}

static bool exists (const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static int count_files (const char *folder) {
    int count = 0;
    dir_t dir;
    for (int r = dir_findfirst(folder, &dir); r == 0; r = dir_findnext(folder, &dir)) {
        count++;
    }
    return count;
}

static int find_present (void) {
    save_history_find_present(&game, &history, &present_index);
    return present_index;
}

/** The only folder in the history. */
static const char *get_folder (void) {
    static char folder[400];
    dir_t dir;
    folder[0] = '\0';
    for (int r = dir_findfirst("./menu/save_history", &dir); r == 0; r = dir_findnext("./menu/save_history", &dir)) {
        snprintf(folder, sizeof(folder), "./menu/save_history/%s", dir.d_name);
    }
    return folder;
}

static const char *get_copy (int index) {
    static char path[500];
    snprintf(path, sizeof(path), "%s/%s", get_folder(), history.copies[index].name);
    return path;
}

static void start_over (void) {
    CHECK(system("rm -rf menu games && mkdir -p games/saves games/other") == 0);
    set_game("./games/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
}

static void play (int seed) {
    write_save(game.path, seed, SIZE);
}

static void damage (const char *path) {
    FILE *f = fopen(path, "r+b");
    CHECK(f && fseek(f, 1000, SEEK_SET) == 0);
    int byte = fgetc(f);
    fseek(f, 1000, SEEK_SET);
    fputc(byte ^ 1, f);
    fclose(f);
}

static void limit_file_size (rlim_t size) {
    struct rlimit limit = { size, RLIM_INFINITY };
    CHECK(setrlimit(RLIMIT_FSIZE, &limit) == 0);
}

static void test_keep (void) {
    start_over();
    CHECK(save_history_keep(&game, NOW) && !save_history_list(&game, &history) && !exists("menu"));

    play(1);
    CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history) && history.count == 1);
    CHECK(strncmp(history.copies[0].name, "001 2026-06-28 1403 ", 20) == 0 && is_save(get_copy(0), 1, SIZE));
    CHECK(strncmp(get_folder(), "./menu/save_history/Super Game ", 31) == 0 && strlen(get_folder()) == 39);
    struct tm date;
    CHECK(save_history_get_date(&history.copies[0], &date));
    CHECK(date.tm_year == 126 && date.tm_mon == 5 && date.tm_mday == 28 && date.tm_hour == 14 && date.tm_min == 3);

    // Nothing changed.
    CHECK(save_history_keep(&game, NOW + DAY) && count_files(get_folder()) == 1);

    // Without a clock, and with one that went back.
    play(2);
    CHECK(save_history_keep(&game, 0));
    play(3);
    CHECK(save_history_keep(&game, NOW - (2 * DAY)));
    play(4);
    CHECK(save_history_keep(&game, -1));
    CHECK(save_history_list(&game, &history) && history.count == 4);
    CHECK(strncmp(history.copies[0].name, "004 no date ", 12) == 0 && strlen(history.copies[0].name) == 22);
    CHECK(!save_history_get_date(&history.copies[0], &date) && save_history_get_date(&history.copies[1], &date));
    for (int i = 0; i < 4; i++) {
        CHECK(is_save(get_copy(i), 4 - i, SIZE));
    }
    CHECK(find_present() == 0);

    // Only the last 8 stay, and files that somebody else put there.
    char other[500];
    snprintf(other, sizeof(other), "%s/my own copy.sav", get_folder());
    write_save(other, 99, SIZE);
    for (int seed = 5; seed <= 12; seed++) {
        play(seed);
        CHECK(save_history_keep(&game, NOW));
    }
    CHECK(save_history_list(&game, &history) && history.count == 8 && count_files(get_folder()) == 9 && is_save(other, 99, SIZE));
    for (int i = 0; i < 8; i++) {
        CHECK(is_save(get_copy(i), 12 - i, SIZE));
    }

    // An older one is back, such as from a PC. There is a copy of it.
    play(7);
    CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history));
    // It becomes the newest, so that it is not the next to go. Its date stays.
    CHECK(find_present() == 0 && is_save(get_copy(0), 7, SIZE) && is_save(get_copy(1), 12, SIZE) && history.count == 8);
    CHECK(strncmp(history.copies[0].name, "013 2026-06-28 1403 ", 20) == 0);

    // More than three digits
    char path[500];
    snprintf(path, sizeof(path), "%s", get_copy(0));
    snprintf(other, sizeof(other), "%s/999%s", get_folder(), history.copies[0].name + 3);
    CHECK(rename(path, other) == 0);
    play(13);
    CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history) && history.count == 8 && is_save(get_copy(0), 13, SIZE));
    CHECK(strncmp(history.copies[0].name, "1000 20260628 1403 ", 19) == 0 && strlen(history.copies[0].name) <= 30);
    CHECK(save_history_get_date(&history.copies[0], &date) && date.tm_mday == 28 && date.tm_hour == 14 && is_save(get_copy(1), 7, SIZE));
}

static void test_bad_saves (void) {
    start_over();
    play(1);
    CHECK(save_history_keep(&game, NOW));
    char blank[SIZE + 1];
    memset(blank, 0xFF, SIZE);
    blank[SIZE] = '\0';
    write_file(game.path, blank);
    CHECK(save_history_keep(&game, NOW));
    FILE *f = fopen(game.path, "wb");
    CHECK(ftruncate(fileno(f), SIZE) == 0);
    fclose(f);
    CHECK(save_history_keep(&game, NOW));
    // A blank block at the start is a good save.
    CHECK(save_history_list(&game, &history) && history.count == 1);

    // A wrong size, also one that another game could have.
    static const size_t sizes[] = { 0, 1, 512, SIZE - 1, SIZE + 1, 32 * KB };
    for (int i = 0; i < 6; i++) {
        write_save(game.path, 2, sizes[i]);
        CHECK(save_history_keep(&game, NOW) == (sizes[i] == 0) && is_save(game.path, 2, sizes[i]));
    }
    break_file(game.path);
    CHECK(!save_history_keep(&game, NOW) && file_is_broken(game.path));
    remove(game.path);
    CHECK(save_history_list(&game, &history) && history.count == 1 && count_files(get_folder()) == 1);

    // A path that is too long is not cut.
    char path[600];
    memset(path, 'a', sizeof(path));
    path[599] = '\0';
    CHECK(!save_history_set_path(&game, path) && save_history_keep(&game, NOW) && !save_history_list(&game, &history));
}

static void test_which_game (void) {
    start_over();
    play(1);
    CHECK(save_history_keep(&game, NOW));

    // The game moved to another folder, or the saves did.
    set_game("./games/other/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(save_history_list(&game, &history) && history.count == 1);
    set_game("./games/saves/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(save_history_list(&game, &history) && history.count == 1);

    // Another game with the same name, the same game with a mod, and another name.
    set_game("./games/other/Super Game (USA).sav", "NXXE-00-0123456789ABCDEF", SIZE);
    CHECK(!save_history_list(&game, &history));
    write_save(game.path, 5, SIZE);
    CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history) && history.count == 1);
    set_game("./games/Super Game (USA).Hard Mode.sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(!save_history_list(&game, &history));
    set_game("./games/Other Name.sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(!save_history_list(&game, &history));
    CHECK(count_files("./menu/save_history") == 2);

    // Long names that only differ at the end.
    start_over();
    char path[300];
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "./games/%0200d%d.sav", 0, i);
        set_game(path, "", SIZE);
        write_save(path, i, SIZE);
        CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history) && history.count == 1);
    }
    // Folder names have 16 to 30 letters.
    static const char *names[][2] = {
        { "F", "F " }, { "Legend of Zelda, The - Majora's Mask (USA)", "Legend..Majora's Mask " },
        { "1234567\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", "123456..\xC3\xA9" },
        { "123456789012345678901", "123456789012345678901 " }, { "(Test)", "(Test) " },
    };
    for (int i = 0; i < 5; i++) {
        snprintf(path, sizeof(path), "./games/%s.sav", names[i][0]);
        start_over();
        set_game(path, "", SIZE);
        write_save(path, 1, SIZE);
        CHECK(save_history_keep(&game, NOW));
        const char *name = get_folder() + strlen("./menu/save_history/");
        CHECK(strncmp(name, names[i][1], strlen(names[i][1])) == 0);
        size_t letters = 0;
        for (const char *c = name; *c; c++) {
            letters += (*c & 0xC0) != 0x80;
        }
        CHECK(letters >= 16 && letters <= 30);
    }
}

static void test_restore (void) {
    start_over();
    for (int seed = 1; seed <= 8; seed++) {
        play(seed);
        CHECK(save_history_keep(&game, NOW));
    }
    // The oldest one, with 8 copies there and a present save that has none.
    play(9);
    CHECK(save_history_list(&game, &history) && history.count == 8);
    save_copy_t first = history.copies[7];
    save_copy_t third = history.copies[5];
    CHECK(save_history_restore(&game, &first, NOW) == SAVE_HISTORY_OK && is_save(game.path, 1, SIZE));
    CHECK(save_history_list(&game, &history) && history.count == 8);
    // The one that is in use now is the newest.
    CHECK(is_save(get_copy(0), 1, SIZE) && is_save(get_copy(1), 9, SIZE) && is_save(get_copy(2), 8, SIZE) && is_save(get_copy(7), 3, SIZE));
    CHECK(count_files(get_folder()) == 8);

    // Again and again: no copy gets lost and none is made.
    for (int i = 0; i < 20; i++) {
        CHECK(save_history_restore(&game, i % 2 ? &first : &third, NOW) == SAVE_HISTORY_OK && is_save(game.path, i % 2 ? 1 : 3, SIZE));
        CHECK(save_history_keep(&game, NOW));
    }
    CHECK(save_history_list(&game, &history) && history.count == 8 && is_save(get_copy(0), 1, SIZE) && is_save(get_copy(2), 9, SIZE));
    // The same one twice
    CHECK(save_history_restore(&game, &first, NOW) == SAVE_HISTORY_OK && save_history_restore(&game, &first, NOW) == SAVE_HISTORY_OK);
    // Undo
    CHECK(save_history_restore(&game, &history.copies[2], NOW) == SAVE_HISTORY_OK && is_save(game.path, 9, SIZE));

    // The save is gone, or blank.
    remove(game.path);
    CHECK(save_history_restore(&game, &third, NOW) == SAVE_HISTORY_OK && is_save(game.path, 3, SIZE));
    CHECK(count_files("./games") == 3 && count_files(get_folder()) == 8);

    // The save was cut short, twice.
    for (int i = 0; i < 2; i++) {
        write_save(game.path, 20 + i, 100);
        CHECK(save_history_restore(&game, &third, NOW) == SAVE_HISTORY_OK && is_save(game.path, 3, SIZE));
    }
    CHECK(is_save("./games/Super Game (USA).sav.bak", 20, 100) && is_save("./games/Super Game (USA).sav.bak2", 21, 100));

    // A copy that is damaged, and one that is gone.
    CHECK(save_history_list(&game, &history) && is_save(get_copy(1), 9, SIZE));
    save_copy_t damaged = history.copies[1];
    damage(get_copy(1));
    CHECK(save_history_restore(&game, &damaged, NOW) == SAVE_HISTORY_ERR_DAMAGED && is_save(game.path, 3, SIZE));
    remove(get_copy(1));
    CHECK(save_history_restore(&game, &damaged, NOW) == SAVE_HISTORY_ERR_DAMAGED && is_save(game.path, 3, SIZE));
}

/** The copy of the present save is damaged, and only its name says that it is there. */
static void test_damaged_copy (void) {
    start_over();
    play(1);
    CHECK(save_history_keep(&game, NOW));
    play(2);
    CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history));
    damage(get_copy(0));
    save_copy_t first = history.copies[1];
    CHECK(save_history_restore(&game, &first, NOW) == SAVE_HISTORY_OK && is_save(game.path, 1, SIZE));
    CHECK(save_history_list(&game, &history) && history.count == 2 && count_files(get_folder()) == 2);
    CHECK(is_save(get_copy(0), 1, SIZE) && is_save(get_copy(1), 2, SIZE));
}

/** There is no save, or none that is of use. */
static void test_present (void) {
    start_over();
    play(1);
    CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history));
    save_copy_t copy = history.copies[0];
    CHECK(save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_GOOD && present_index == 0);
    write_save(game.path, 1, 100);
    CHECK(save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_UNUSABLE && present_index == -1);
    FILE *f = fopen(game.path, "wb");
    CHECK(ftruncate(fileno(f), SIZE) == 0);
    fclose(f);
    CHECK(save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_BLANK);
    break_file(game.path);
    CHECK(save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_UNKNOWN);
    CHECK(save_history_restore(&game, &copy, NOW) == SAVE_HISTORY_ERR_KEEP && file_is_broken(game.path));
    remove(game.path);
    CHECK(save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_NONE);

    // The game is in a new folder now, which has no folder for saves.
    set_game("./games/new/saves/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(save_history_list(&game, &history) && save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_OK);
    CHECK(is_save(game.path, 1, SIZE));

    // What an older put back left next to the save doesn't come back when the save is deleted.
    char tmp[600];
    snprintf(tmp, sizeof(tmp), "%s.tmp", game.path);
    write_save(tmp, 9, SIZE);
    CHECK(save_history_keep(&game, NOW) && !exists(tmp) && is_save(game.path, 1, SIZE));
    // It does when it is all there is.
    CHECK(rename(game.path, tmp) == 0 && save_history_keep(&game, NOW) && is_save(game.path, 1, SIZE));
    // The two can't be told apart from none if the leftover can't be read.
    remove(game.path);
    break_file(tmp);
    CHECK(!save_history_keep(&game, NOW) && save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_UNKNOWN);
}

/** Power was lost while a copy was written over the save. */
static void test_unfinished (void) {
    for (int part = 0; part < 4; part++) {
        start_over();
        for (int seed = 1; seed <= 8; seed++) {
            play(seed);
            CHECK(save_history_keep(&game, NOW));
        }
        CHECK(save_history_list(&game, &history));
        char marker[500];
        snprintf(marker, sizeof(marker), "%s/put back %.6s.tmp", get_folder(), history.copies[7].name + 20);
        write_save(marker, 0, 0);
        if (part == 0 || part == 1) {
            // Half of it was written.
            FILE *f = fopen(game.path, "r+b");
            for (size_t i = 0; i < SIZE / 2; i++) {
                fputc(get_byte(part ? 50 : 1, i), f);
            }
            fclose(f);
        } else if (part == 2) {
            play(1);
        } else {
            remove(game.path);
        }
        CHECK(save_history_keep(&game, NOW) && !exists(marker));
        CHECK(part == 3 ? !exists(game.path) : is_save(game.path, 1, SIZE));
        CHECK(save_history_list(&game, &history) && history.count == 8 && count_files(get_folder()) == 8);
        // A mix is not worth a copy, but anything else is.
        CHECK(is_save(get_copy(part == 3 ? 0 : 1), 8, SIZE) == (part != 1) && is_save(get_copy(7), 2, SIZE) == (part == 0 || part == 2));
    }
}

/** A mod can change the save type. */
static void test_sizes (void) {
    start_over();
    static const size_t sizes[] = { 512, 2 * KB, 32 * KB, 96 * KB, 128 * KB };
    for (int i = 0; i < 5; i++) {
        game.size = sizes[i];
        write_save(game.path, i, sizes[i]);
        CHECK(save_history_keep(&game, NOW) && save_history_list(&game, &history) && history.count == 1);
        CHECK(is_save(get_copy(0), i, sizes[i]) && find_present() == 0);
    }
    // Without a known size only what fits the present save is offered, and without a save what fits the newest copy.
    game.size = 0;
    CHECK(save_history_list(&game, &history) && history.count == 1 && history.copies[0].size == 128 * KB);
    write_save(game.path, 50, 32 * KB);
    CHECK(save_history_list(&game, &history) && history.count == 1 && history.copies[0].size == 32 * KB);
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_OK && is_save(game.path, 2, 32 * KB));
    remove(game.path);
    CHECK(save_history_list(&game, &history) && history.copies[0].size == 32 * KB);
    game.size = 4;
    CHECK(!save_history_list(&game, &history));
}

static void test_full_card (void) {
    signal(SIGXFSZ, SIG_IGN);
    start_over();
    game.size = 128 * KB;
    write_save(game.path, 1, 128 * KB);
    CHECK(save_history_keep(&game, NOW));
    write_save(game.path, 2, 128 * KB);
    limit_file_size(100 * KB);
    CHECK(!save_history_keep(&game, NOW));
    CHECK(save_history_list(&game, &history) && history.count == 1 && count_files(get_folder()) == 1);
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_ERR_KEEP && is_save(game.path, 2, 128 * KB));
    limit_file_size(RLIM_INFINITY);
    CHECK(save_history_keep(&game, NOW));
    limit_file_size(100 * KB);
    // The end of the save can't be written, not even with what was there. The next start does it.
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_ERR_UNSURE);
    limit_file_size(RLIM_INFINITY);
    CHECK(save_history_keep(&game, NOW) && is_save(game.path, 1, 128 * KB));
    remove(game.path);
    limit_file_size(100 * KB);
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_ERR_WRITE && count_files("./games") == 2);
    limit_file_size(RLIM_INFINITY);
}

static void test_read_errors (void) {
    start_over();
    play(1);
    CHECK(save_history_keep(&game, NOW));
    CHECK(save_history_list(&game, &history));
    save_copy_t copy = history.copies[0];

    // The folder can't be read, so nothing is known about the copies in it.
    char folder[500], moved[520];
    snprintf(folder, sizeof(folder), "%s", get_folder());
    snprintf(moved, sizeof(moved), "%s.moved", folder);
    CHECK(rename(folder, moved) == 0);
    break_file(folder);
    play(2);
    CHECK(!save_history_keep(&game, NOW) && !save_history_list(&game, &history) && file_is_broken(folder));
    CHECK(save_history_restore(&game, &copy, NOW) == SAVE_HISTORY_ERR_KEEP && is_save(game.path, 2, SIZE));
    remove(folder);
    CHECK(rename(moved, folder) == 0);

    // The copy can't be read.
    CHECK(save_history_list(&game, &history));
    break_file(get_copy(0));
    CHECK(save_history_restore(&game, &copy, NOW) == SAVE_HISTORY_ERR_DAMAGED && is_save(game.path, 2, SIZE));
}

static void test_power_cut (void) {
    start_over();
    play(1);
    CHECK(save_history_keep(&game, NOW));
    play(2);
    CHECK(save_history_list(&game, &history));
    save_copy_t first = history.copies[0];
    // The copy of the present save didn't get its name.
    power_cut_before_rename = true;
    CHECK(save_history_restore(&game, &first, NOW) == SAVE_HISTORY_ERR_KEEP && is_save(game.path, 2, SIZE));
    CHECK(save_history_list(&game, &history) && history.count == 1);
    power_cut_before_rename = false;
    CHECK(save_history_keep(&game, NOW) && is_save(game.path, 2, SIZE));
    CHECK(save_history_list(&game, &history) && history.count == 2 && is_save(get_copy(0), 2, SIZE));

    // What is left of a copy that was being written is never offered, and goes away.
    char path[600];
    static const size_t sizes[] = { 0, 1000 };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "%s/%03d 2026-06-28 1403 0123AB.sav", get_folder(), 10 + i);
        write_save(path, 3, sizes[i]);
    }
    // A file that was half deleted has only its short name.
    snprintf(path, sizeof(path), "%s/001202~1.SAV", get_folder());
    write_save(path, 4, SIZE);
    CHECK(save_history_list(&game, &history) && history.count == 2);
    play(3);
    CHECK(save_history_keep(&game, NOW) && count_files(get_folder()) == 3);
}

int main (void) {
    setenv("TZ", "UTC", 1);
    save_history_init("./");
    test_keep();
    test_bad_saves();
    test_which_game();
    test_restore();
    test_damaged_copy();
    test_present();
    test_unfinished();
    test_sizes();
    test_full_card();
    test_read_errors();
    test_power_cut();
    return 0;
}
