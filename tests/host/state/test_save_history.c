#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "utils/fs.h"
#include "libdragon.h"
#include "menu/save_history.h"

#define NOW     (1782655380)    // 2026-06-28 14:03 UTC
#define DAY     (24 * 60 * 60)
#define KB      (1024)
#define SIZE    (2 * KB)

static save_history_t history;
static int present_index;
static game_save_t game;

static void set_game (const char *path, const char *id, size_t size) {
    CHECK(save_history_set_path(&game, path));
    snprintf(game.game, sizeof(game.game), "%s", id);
    game.size = size;
}

/** A start. Returns true if nothing went wrong. */
static bool keep (time_t now) {
    return save_history_keep(&game, now) == SAVE_KEEP_OK;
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
    directory_t dir;
    for (directory_result_t r = directory_first(&dir, folder); r == DIRECTORY_MORE; r = directory_next(&dir)) {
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
    directory_t dir;
    folder[0] = '\0';
    for (directory_result_t r = directory_first(&dir, "./menu/save_history"); r == DIRECTORY_MORE; r = directory_next(&dir)) {
        snprintf(folder, sizeof(folder), "./menu/save_history/%s", dir.name);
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
    CHECK(keep(NOW) && !save_history_list(&game, &history) && !exists("menu"));

    play(1);
    CHECK(keep(NOW) && save_history_list(&game, &history) && history.count == 1);
    CHECK(strncmp(history.copies[0].name, "001 2026-06-28 1403 ", 20) == 0 && is_save(get_copy(0), 1, SIZE));
    CHECK(strncmp(get_folder(), "./menu/save_history/Super Game ", 31) == 0 && strlen(get_folder()) == 39);
    struct tm date;
    CHECK(save_history_get_date(&history.copies[0], &date));
    CHECK(date.tm_year == 126 && date.tm_mon == 5 && date.tm_mday == 28 && date.tm_hour == 14 && date.tm_min == 3);

    // Nothing changed.
    CHECK(keep(NOW + DAY) && count_files(get_folder()) == 1);

    // Without a clock, and with one that went back.
    play(2);
    CHECK(keep(0));
    play(3);
    CHECK(keep(NOW - (2 * DAY)));
    play(4);
    CHECK(keep(-1));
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
        CHECK(keep(NOW));
    }
    CHECK(save_history_list(&game, &history) && history.count == 8 && count_files(get_folder()) == 9 && is_save(other, 99, SIZE));
    for (int i = 0; i < 8; i++) {
        CHECK(is_save(get_copy(i), 12 - i, SIZE));
    }

    // An older one is back, such as from a PC. There is a copy of it.
    play(7);
    CHECK(keep(NOW) && save_history_list(&game, &history));
    // It becomes the newest, so that it is not the next to go. Its date stays.
    CHECK(find_present() == 0 && is_save(get_copy(0), 7, SIZE) && is_save(get_copy(1), 12, SIZE) && history.count == 8);
    CHECK(strncmp(history.copies[0].name, "013 2026-06-28 1403 ", 20) == 0);

    // More than three digits
    char path[500];
    snprintf(path, sizeof(path), "%s", get_copy(0));
    snprintf(other, sizeof(other), "%s/999%s", get_folder(), history.copies[0].name + 3);
    CHECK(rename(path, other) == 0);
    play(13);
    CHECK(keep(NOW) && save_history_list(&game, &history) && history.count == 8 && is_save(get_copy(0), 13, SIZE));
    CHECK(strncmp(history.copies[0].name, "1000 20260628 1403 ", 19) == 0 && strlen(history.copies[0].name) <= 30);
    CHECK(save_history_get_date(&history.copies[0], &date) && date.tm_mday == 28 && date.tm_hour == 14 && is_save(get_copy(1), 7, SIZE));
}

static void test_bad_saves (void) {
    start_over();
    play(1);
    CHECK(keep(NOW));
    char blank[SIZE + 1];
    memset(blank, 0xFF, SIZE);
    blank[SIZE] = '\0';
    write_file(game.path, blank);
    CHECK(keep(NOW));
    FILE *f = fopen(game.path, "wb");
    CHECK(ftruncate(fileno(f), SIZE) == 0);
    fclose(f);
    CHECK(keep(NOW));
    // A blank block at the start is a good save.
    CHECK(save_history_list(&game, &history) && history.count == 1);

    // A wrong size, also one that another game could have.
    static const size_t sizes[] = { 0, 1, 512, SIZE - 1, SIZE + 1, 32 * KB };
    for (int i = 0; i < 6; i++) {
        write_save(game.path, 2, sizes[i]);
        CHECK(keep(NOW) == (sizes[i] == 0) && is_save(game.path, 2, sizes[i]));
    }
    break_file(game.path);
    CHECK(!keep(NOW) && file_is_broken(game.path));
    remove(game.path);
    CHECK(save_history_list(&game, &history) && history.count == 1 && count_files(get_folder()) == 1);

    // A path that is too long is not cut.
    char path[600];
    memset(path, 'a', sizeof(path));
    path[599] = '\0';
    CHECK(!save_history_set_path(&game, path) && keep(NOW) && !save_history_list(&game, &history));
}

static void test_which_game (void) {
    start_over();
    play(1);
    CHECK(keep(NOW));

    // The game moved to another folder, or the saves did.
    set_game("./games/other/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(save_history_list(&game, &history) && history.count == 1);
    set_game("./games/saves/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(save_history_list(&game, &history) && history.count == 1);

    // Another game with the same name, the same game with a mod, and another name.
    set_game("./games/other/Super Game (USA).sav", "NXXE-00-0123456789ABCDEF", SIZE);
    CHECK(!save_history_list(&game, &history));
    write_save(game.path, 5, SIZE);
    CHECK(keep(NOW) && save_history_list(&game, &history) && history.count == 1);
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
        CHECK(keep(NOW) && save_history_list(&game, &history) && history.count == 1);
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
        CHECK(keep(NOW));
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
        CHECK(keep(NOW));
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
        CHECK(keep(NOW));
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
    CHECK(keep(NOW));
    play(2);
    CHECK(keep(NOW) && save_history_list(&game, &history));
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
    CHECK(keep(NOW) && save_history_list(&game, &history));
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
    CHECK(keep(NOW) && !exists(tmp) && is_save(game.path, 1, SIZE));
    // It does when it is all there is.
    CHECK(rename(game.path, tmp) == 0 && keep(NOW) && is_save(game.path, 1, SIZE));
    // The two can't be told apart from none if the leftover can't be read.
    remove(game.path);
    break_file(tmp);
    CHECK(!keep(NOW) && save_history_find_present(&game, &history, &present_index) == SAVE_PRESENT_UNKNOWN);
}

/** Power was lost while a copy was written over the save. */
static uint32_t get_sum (void) {
    uint32_t sum = 0;
    FILE *f = fopen(game.path, "rb");
    for (int byte = fgetc(f); byte != EOF; byte = fgetc(f)) {
        sum = sum * 31 + byte;
    }
    fclose(f);
    return sum;
}

/** The file that says which copies the save can be made of. Returns how many there are. */
static int find_marker (char *path) {
    int count = 0;
    char folder[400];
    snprintf(folder, sizeof(folder), "%s", get_folder());
    directory_t dir;
    for (directory_result_t r = directory_first(&dir, folder); r == DIRECTORY_MORE; r = directory_next(&dir)) {
        if (strncmp(dir.name, "put ", 4) == 0) {
            // See FOLDER_LETTERS_MAX
            CHECK(strlen(dir.name) == 30);
            snprintf(path, 700, "%s/%s", folder, dir.name);
            count++;
        }
    }
    return count;
}

/** Saves 1 to `count` have a copy. Number 1 was put back over the last one, and the marker is still there. */
static void stop_put_back (int count, char *marker) {
    start_over();
    for (int seed = 1; seed <= count; seed++) {
        play(seed);
        CHECK(keep(NOW));
    }
    CHECK(save_history_list(&game, &history));
    delete_fails = true;
    CHECK(save_history_restore(&game, &history.copies[count - 1], NOW) == SAVE_HISTORY_ERR_UNSURE);
    delete_fails = false;
    CHECK(is_save(game.path, 1, SIZE) && find_marker(marker) == 1);
}

/** The first half is from one save and the second half from another. */
static void mix (int first, int second) {
    FILE *f = fopen(game.path, "wb");
    for (size_t i = 0; i < SIZE; i++) {
        fputc(get_byte(i < SIZE / 2 ? first : second, i), f);
    }
    fclose(f);
}

static save_present_t get_present (void) {
    CHECK(save_history_list(&game, &history));
    return save_history_find_present(&game, &history, &present_index);
}

/** Power was lost while a copy was put back. */
static void test_unfinished (void) {
    char marker[700];

    // The start finishes it. No copy is made of the mix.
    stop_put_back(8, marker);
    mix(1, 8);
    CHECK(get_present() == SAVE_PRESENT_MIX);
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && find_marker(marker) == 0 && count_files(get_folder()) == 8);
    CHECK(get_present() == SAVE_PRESENT_GOOD && is_save(get_copy(1), 8, SIZE) && is_save(get_copy(7), 2, SIZE));

    // The player opens the list first and takes the same one, the one from before, or a third one.
    for (int seed = 1; seed <= 3; seed++) {
        stop_put_back(3, marker);
        mix(1, 3);
        CHECK(get_present() == SAVE_PRESENT_MIX);
        CHECK(save_history_restore(&game, &history.copies[3 - seed], NOW) == SAVE_HISTORY_OK && is_save(game.path, seed, SIZE));
        CHECK(find_marker(marker) == 0 && count_files(get_folder()) == 3);
    }

    // The marker stayed, but the save is a whole one.
    static const int seeds[] = { 1, 8, 5 };
    for (int i = 0; i < 3; i++) {
        stop_put_back(8, marker);
        play(seeds[i]);
        CHECK(get_present() == SAVE_PRESENT_GOOD);
        CHECK(keep(NOW) && is_save(game.path, seeds[i], SIZE) && find_marker(marker) == 0 && count_files(get_folder()) == 8);
        CHECK(get_present() == SAVE_PRESENT_GOOD && is_save(get_copy(0), seeds[i], SIZE));
    }
    // Somebody played on without this menu, or a part of the save is damaged. The player is told once, and it stays as it is.
    for (int part = 0; part < 3; part++) {
        stop_put_back(8, marker);
        if (part == 0) {
            play(50);
        } else {
            mix(1, part == 1 ? 50 : 8);
            damage(game.path);
        }
        uint32_t before = get_sum();
        CHECK(get_present() == SAVE_PRESENT_GOOD);
        CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED && find_marker(marker) == 0 && get_sum() == before);
        CHECK(keep(NOW) && get_sum() == before && get_present() == SAVE_PRESENT_GOOD && present_index == 0);
        CHECK(is_save(get_copy(1), 8, SIZE) && count_files(get_folder()) == 8);
    }

    // The save is gone.
    stop_put_back(3, marker);
    remove(game.path);
    CHECK(keep(NOW) && !exists(game.path) && find_marker(marker) == 0);

    // It can't be read, so nobody knows if it is complete.
    stop_put_back(3, marker);
    break_file(game.path);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED && file_is_broken(game.path) && find_marker(marker) == 1);

    // The card finds it, but reading it fails. With another size it was not the put-back.
    stop_put_back(3, marker);
    CHECK(chmod(game.path, 0) == 0);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED && find_marker(marker) == 1);
    CHECK(get_present() == SAVE_PRESENT_UNUSABLE);
    remove(game.path);
    write_save(game.path, 1, 100);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_FAILED && find_marker(marker) == 1);
}

/** The copies are for every file with the same name, but the save in the other folder is not the one that was stopped. */
static void test_unfinished_folders (void) {
    char marker[700];
    stop_put_back(3, marker);
    mix(1, 3);
    set_game("./games/other/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    play(60);
    CHECK(get_present() == SAVE_PRESENT_GOOD && keep(NOW) && is_save(game.path, 60, SIZE) && find_marker(marker) == 1);
    write_save(game.path, 0, 0);
    CHECK(ftruncate(fileno(fopen(game.path, "r+b")), SIZE) == 0);
    CHECK(get_present() == SAVE_PRESENT_BLANK && keep(NOW) && get_present() == SAVE_PRESENT_BLANK);
    play(61);
    CHECK(get_present() == SAVE_PRESENT_GOOD && save_history_restore(&game, &history.copies[1], NOW) == SAVE_HISTORY_OK);
    CHECK(is_save(game.path, 3, SIZE) && find_marker(marker) == 1);
    set_game("./games/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && find_marker(marker) == 0);

    // The other game is played a lot. The two copies stay, and 8 of the others.
    stop_put_back(3, marker);
    mix(1, 3);
    set_game("./games/other/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    for (int seed = 60; seed < 80; seed++) {
        play(seed);
        CHECK(keep(NOW));
    }
    CHECK(count_files(get_folder()) == 8 + 2 + 1 && save_history_list(&game, &history) && is_save(get_copy(7), 72, SIZE));
    set_game("./games/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && find_marker(marker) == 0);
    play(90);
    CHECK(keep(NOW) && count_files(get_folder()) == 8);

    // The game was moved after the power cut.
    stop_put_back(3, marker);
    mix(1, 3);
    CHECK(rename(game.path, "./games/other/Super Game (USA).sav") == 0);
    set_game("./games/other/Super Game (USA).sav", "NSGE-00-0123456789ABCDEF", SIZE);
    CHECK(get_present() == SAVE_PRESENT_MIX);
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && find_marker(marker) == 0);

    // Many markers of other folders don't get in the way.
    stop_put_back(3, marker);
    char *tag = strrchr(marker, ' ') + 1;
    for (int i = 0; i < 6; i++) {
        memcpy(tag, "00000", 5);
        tag[4] = '1' + i;
        write_save(marker, 0, 0);
    }
    mix(1, 3);
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && find_marker(marker) == 6);
    CHECK(save_history_restore(&game, &history.copies[1], NOW) == SAVE_HISTORY_OK && is_save(game.path, 2, SIZE) && find_marker(marker) == 6);
}

/** Each of the two saves is blank in one half, and the mix is blank in both. */
static void test_unfinished_blank (void) {
    char marker[700];
    for (int part = 0; part < 2; part++) {
        start_over();
        for (int half = 0; half < 2; half++) {
            play(1);
            FILE *f = fopen(game.path, "r+b");
            fseek(f, half * SIZE / 2, SEEK_SET);
            for (int i = 0; i < SIZE / 2; i++) {
                fputc(0, f);
            }
            fclose(f);
            CHECK(keep(NOW));
        }
        CHECK(save_history_list(&game, &history) && history.count == 2);
        save_copy_t wanted = history.copies[1];
        delete_fails = true;
        CHECK(save_history_restore(&game, &wanted, NOW) == SAVE_HISTORY_ERR_UNSURE);
        delete_fails = false;
        FILE *f = fopen(game.path, "wb");
        for (int i = 0; i < SIZE; i++) {
            fputc(part ? 0xFF : 0, f);
        }
        fclose(f);
        save_history_remove_unused(&game);
        CHECK(exists(game.path));
        CHECK(get_present() == SAVE_PRESENT_MIX && keep(NOW) && find_marker(marker) == 0);
        CHECK(get_present() == SAVE_PRESENT_GOOD && history.copies[present_index].checksum == wanted.checksum);
    }
}

/** One of the two copies is damaged or gone. The player is told once, and the save is kept like any other. */
static void test_unfinished_lost (void) {
    char marker[700];
    for (int part = 0; part < 4; part++) {
        stop_put_back(3, marker);
        mix(1, 3);
        const char *copy = get_copy(part < 2 ? 2 : 0);
        if (part % 2) {
            damage(copy);
        } else {
            remove(copy);
        }
        CHECK(get_present() == SAVE_PRESENT_GOOD);
        CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED && find_marker(marker) == 0);
        CHECK(get_present() == SAVE_PRESENT_GOOD && present_index == 0 && keep(NOW));
        play(4);
        CHECK(keep(NOW) && get_present() == SAVE_PRESENT_GOOD && present_index == 0 && is_save(get_copy(0), 4, SIZE));
    }
}

static void test_marker_stays (void) {
    char marker[700];
    // Two of them, and one says nothing that is of use.
    stop_put_back(3, marker);
    memcpy(strstr(marker, "/put ") + 5, "AAAAAA", 6);
    write_save(marker, 0, 0);
    mix(1, 3);
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && find_marker(marker) == 0);

    // It can't be deleted. It must never bring an old save back, but the player is told about each new save.
    stop_put_back(3, marker);
    delete_fails = true;
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE));
    for (int seed = 50; seed < 53; seed++) {
        play(seed);
        CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED && keep(NOW));
        CHECK(is_save(game.path, seed, SIZE) && find_marker(marker) == 1);
    }
    CHECK(get_present() == SAVE_PRESENT_GOOD);
    CHECK(save_history_restore(&game, &history.copies[1], NOW) == SAVE_HISTORY_ERR_WRITE && is_save(game.path, 52, SIZE));

    // Nothing may be changed in the folder. Only a save that is not complete keeps the game from starting.
    char leftover[600];
    snprintf(leftover, sizeof(leftover), "%s/not finished.tmp", get_folder());
    write_save(leftover, 1, 10);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_FAILED);
    play(1);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_FAILED);
    mix(1, 3);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED);
    delete_fails = false;
    CHECK(keep(NOW) && is_save(game.path, 1, SIZE) && count_files(get_folder()) == 6);
}

/** A mod can change the save type. */
static void test_sizes (void) {
    start_over();
    static const size_t sizes[] = { 512, 2 * KB, 32 * KB, 96 * KB, 128 * KB };
    for (int i = 0; i < 5; i++) {
        game.size = sizes[i];
        write_save(game.path, i, sizes[i]);
        CHECK(keep(NOW) && save_history_list(&game, &history) && history.count == 1);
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
    CHECK(keep(NOW));
    write_save(game.path, 2, 128 * KB);
    limit_file_size(100 * KB);
    CHECK(!keep(NOW));
    CHECK(save_history_list(&game, &history) && history.count == 1 && count_files(get_folder()) == 1);
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_ERR_KEEP && is_save(game.path, 2, 128 * KB));
    limit_file_size(RLIM_INFINITY);
    CHECK(keep(NOW));
    limit_file_size(100 * KB);
    // The end of the save can't be written. What was there comes back.
    CHECK(save_history_list(&game, &history) && save_history_restore(&game, &history.copies[1], NOW) == SAVE_HISTORY_ERR_WRITE);
    CHECK(is_save(game.path, 2, 128 * KB) && count_files(get_folder()) == 2);

    // Finishing a put-back fails too. The game doesn't start, and nothing is lost.
    limit_file_size(RLIM_INFINITY);
    delete_fails = true;
    CHECK(save_history_restore(&game, &history.copies[1], NOW) == SAVE_HISTORY_ERR_UNSURE);
    delete_fails = false;
    FILE *f = fopen(game.path, "r+b");
    fseek(f, 64 * KB, SEEK_SET);
    for (size_t i = 64 * KB; i < 128 * KB; i++) {
        fputc(get_byte(2, i), f);
    }
    fclose(f);
    limit_file_size(100 * KB);
    CHECK(save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED && save_history_keep(&game, NOW) == SAVE_KEEP_UNFINISHED);
    CHECK(get_present() == SAVE_PRESENT_MIX);
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_ERR_WRITE && get_present() == SAVE_PRESENT_MIX);
    limit_file_size(RLIM_INFINITY);
    CHECK(keep(NOW) && is_save(game.path, 1, 128 * KB) && count_files(get_folder()) == 2);
    remove(game.path);
    limit_file_size(100 * KB);
    CHECK(save_history_restore(&game, &history.copies[0], NOW) == SAVE_HISTORY_ERR_WRITE && count_files("./games") == 2);
    limit_file_size(RLIM_INFINITY);
}

static void test_read_errors (void) {
    start_over();
    play(1);
    CHECK(keep(NOW));
    CHECK(save_history_list(&game, &history));
    save_copy_t copy = history.copies[0];

    // The folder can't be read, so nothing is known about the copies in it.
    char folder[500], moved[520];
    snprintf(folder, sizeof(folder), "%s", get_folder());
    snprintf(moved, sizeof(moved), "%s.moved", folder);
    CHECK(rename(folder, moved) == 0);
    break_file(folder);
    play(2);
    CHECK(!keep(NOW) && !save_history_list(&game, &history) && file_is_broken(folder));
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
    CHECK(keep(NOW));
    play(2);
    CHECK(save_history_list(&game, &history));
    save_copy_t first = history.copies[0];
    // The copy of the present save didn't get its name.
    power_cut_before_rename = true;
    CHECK(save_history_restore(&game, &first, NOW) == SAVE_HISTORY_ERR_KEEP && is_save(game.path, 2, SIZE));
    CHECK(save_history_list(&game, &history) && history.count == 1);
    power_cut_before_rename = false;
    CHECK(keep(NOW) && is_save(game.path, 2, SIZE));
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
    CHECK(keep(NOW) && count_files(get_folder()) == 3);
}

/** Somebody takes the save of another player instead of one that was never used. */
static void test_keep_unused (void) {
    start_over();
    CHECK(!save_history_keep_unused(&game, NOW));
    play(1);
    CHECK(!save_history_keep_unused(&game, NOW) && keep(NOW));
    FILE *f = fopen(game.path, "wb");
    for (int i = 0; i < SIZE; i++) {
        fputc(0xFF, f);
    }
    fclose(f);
    CHECK(keep(NOW + DAY) && save_history_list(&game, &history) && history.count == 1);
    CHECK(save_history_keep_unused(&game, NOW + DAY) && save_history_keep_unused(&game, NOW + DAY));
    CHECK(save_history_list(&game, &history) && history.count == 2 && is_save(get_copy(1), 1, SIZE));

    // It can come back, and the save that took its place is kept.
    play(2);
    CHECK(save_history_restore(&game, &history.copies[0], NOW + (2 * DAY)) == SAVE_HISTORY_OK);
    f = fopen(game.path, "rb");
    CHECK(f && fgetc(f) == 0xFF);
    fclose(f);
    CHECK(save_history_list(&game, &history) && history.count == 3);
    int kept = 0;
    for (int i = 0; i < 3; i++) {
        kept += is_save(get_copy(i), 1, SIZE) + is_save(get_copy(i), 2, SIZE);
    }
    CHECK(kept == 2);

    // Eight real ones all stay.
    start_over();
    for (int i = 0; i < SAVE_HISTORY_COPIES; i++) {
        play(i);
        CHECK(keep(NOW + (i * DAY)));
    }
    f = fopen(game.path, "wb");
    for (int i = 0; i < SIZE; i++) {
        fputc(0xFF, f);
    }
    fclose(f);
    CHECK(save_history_keep_unused(&game, NOW + (20 * DAY)) && save_history_list(&game, &history) && history.count == SAVE_HISTORY_COPIES);
    for (int i = 0; i < SAVE_HISTORY_COPIES; i++) {
        CHECK(is_save(get_copy(i), SAVE_HISTORY_COPIES - 1 - i, SIZE));
    }
}

/** After an emulated game that never saved. */
static void test_remove_unused (void) {
    start_over();
    save_history_remove_unused(&game);
    CHECK(!exists(game.path));
    play(1);
    save_history_remove_unused(&game);
    CHECK(is_save(game.path, 1, SIZE));

    for (int blank = 0; blank < 2; blank++) {
        FILE *f = fopen(game.path, "wb");
        for (int i = 0; i < SIZE; i++) {
            fputc(blank ? 0xFF : 0, f);
        }
        fclose(f);
        save_history_remove_unused(&game);
        CHECK(!exists(game.path) && keep(NOW));
    }

    // One byte is a save, and other files are left alone.
    FILE *f = fopen(game.path, "wb");
    for (int i = 0; i < SIZE; i++) {
        fputc(i == SIZE - 1 ? 0 : 0xFF, f);
    }
    fclose(f);
    save_history_remove_unused(&game);
    CHECK(exists(game.path));
    f = fopen(game.path, "wb");
    for (int i = 0; i < SIZE - 1; i++) {
        fputc(0xFF, f);
    }
    fclose(f);
    save_history_remove_unused(&game);
    CHECK(exists(game.path));
}

int main (void) {
    setenv("TZ", "UTC", 1);
    save_history_use_folder("./menu/save_history");
    test_keep();
    test_bad_saves();
    test_which_game();
    test_restore();
    test_keep_unused();
    test_remove_unused();
    test_damaged_copy();
    test_present();
    test_unfinished();
    test_unfinished_folders();
    test_unfinished_blank();
    test_unfinished_lost();
    test_marker_stays();
    test_sizes();
    test_full_card();
    test_read_errors();
    test_power_cut();
    return 0;
}
