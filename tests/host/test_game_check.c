#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fatfs/ff.h>

static unsigned long long fake_time;
static bool open_fails, read_fails;
static FRESULT error = FR_DISK_ERR;

static FRESULT test_opendir (DIR *dir, const char *path) {
    return open_fails ? error : f_opendir(dir, path);
}

static FRESULT test_readdir (DIR *dir, FILINFO *info) {
    return read_fails ? error : f_readdir(dir, info);
}

#define get_ticks_us()  (fake_time += 100)
#define f_opendir       test_opendir
#define f_readdir       test_readdir

#include "menu/path.c"
#include "utils/fs.c"

void sound_poll_if_low (void) {}
bool sector_cache_make_directory (const char *path) { return false; }

static int allocations = 0;
#define malloc(size)        (allocations++, malloc(size))
#define realloc(old, size)  (allocations++, realloc(old, size))
#define strdup(text)        (allocations++, strdup(text))

bool game_type_is_emulated (const char *path) { return strstr(path, ".nes"); }

#include "name_blocks.c"
#include "game_check.c"

static void check_all (void) {
    for (int i = 0; i < 10000 && !game_check_poll(); i++) {}
    assert(game_check_poll());
}

static void create (const char *path) {
    FILE *f = fopen(path, "w");
    assert(f);
    fclose(f);
}

int main (void) {
    char folder[] = "/tmp/game_check_XXXXXX";
    assert(mkdtemp(folder) && chdir(folder) == 0);
    mkdir("card", 0777);
    mkdir("card/USA", 0777);
    mkdir("card/USA/Folder.z64", 0777);
    create("card/top.z64");
    create("card/USA/Kart.z64");
    create("card/USA/Mario.nes");
    for (int i = 0; i < 100; i++) {
        char path[64];
        snprintf(path, sizeof(path), "card/USA/%d.z64", i);
        create(path);
    }

    // Nothing is missing while the card can't be read.
    int kart = game_check_add("sd:/USA/kart.Z64"), gone = game_check_add("sd:/USA/Gone.z64");
    open_fails = true;
    check_all();
    assert(!game_check_is_missing(gone) && game_check_is_failing());
    open_fails = false;
    read_fails = true;
    fake_time += RETRY_US;
    check_all();
    assert(!game_check_is_missing(gone) && !directory.state);
    read_fails = false;
    check_all();        // Not again at once
    assert(!game_check_is_missing(gone));
    fake_time += RETRY_US;

    // In the middle of the folder, another game of it comes.
    assert(!game_check_poll() && directory.state);
    int mario = game_check_add("/USA/Mario.nes");
    int top = game_check_add("sd:/top.z64"), top_gone = game_check_add("sd:/other.z64");
    int no_folder = game_check_add("sd:/EU/Kart.z64"), is_folder = game_check_add("sd:/USA/Folder.z64");
    int strange = game_check_add("no slash.z64");
    assert(game_check_add("sd:/usa/Kart.z64") == kart);
    check_all();
    assert(!game_check_is_missing(kart) && !game_check_is_missing(mario) && !game_check_is_missing(top) && !game_check_is_missing(strange));
    assert(game_check_is_missing(gone) && game_check_is_missing(top_gone) && game_check_is_missing(no_folder) && game_check_is_missing(is_folder));
    assert(!game_check_is_missing(-1) && !game_check_is_failing());

    // A picture next to an emulated game, also for one that comes after the folder was read
    assert(game_check_get_picture(mario) == PICTURE_NONE && game_check_get_picture(-1) == PICTURE_POSSIBLE);
    create("card/USA/zelda.PNG");
    create("card/USA/Metroid.png.nimg");
    int zelda = game_check_add("sd:/USA/Zelda.nes"), metroid = game_check_add("sd:/USA/Metroid.nes"), contra = game_check_add("sd:/USA/Contra.nes");
    int no_card_folder = game_check_add("sd:/EU/Contra.nes");
    assert(game_check_get_picture(zelda) == PICTURE_LATER);
    check_all();
    assert(game_check_get_picture(zelda) == PICTURE_POSSIBLE && game_check_get_picture(metroid) == PICTURE_POSSIBLE);
    assert(game_check_get_picture(contra) == PICTURE_NONE && game_check_get_picture(no_card_folder) == PICTURE_NONE);

    // FAT knows upper and lower case of all letters, also of those that have several bytes.
    create("card/USA/POKÉMON.png");
    create("card/USA/Œuvre я.nes");
    int pokemon = game_check_add("sd:/USA/Pokémon.nes"), accents = game_check_add("sd:/USA/œuvre Я.nes"), other = game_check_add("sd:/USA/Pokèmon.nes");
    check_all();
    assert(game_check_get_picture(pokemon) == PICTURE_POSSIBLE && !game_check_is_missing(accents));
    assert(game_check_get_picture(other) == PICTURE_NONE);

    // Another game stops reading the folder after the game was found, and before its picture was.
    create("card/NES1.nes");
    create("card/NES1.png");
    int nes = game_check_add("sd:/NES1.nes");
    while (games[nes].state == GAME_UNKNOWN) {
        if (directory.state) {
            read_entry();
        } else {
            next_game = nes;
            open_folder();
        }
    }
    game_check_add("sd:/NES2.nes");
    check_all();
    assert(game_check_get_picture(nes) == PICTURE_POSSIBLE && next_game == count);

    create("card/USA/Gone.z64");
    unlink("card/USA/Kart.z64");
    game_check_forget();
    assert(!game_check_is_missing(gone) && !game_check_is_missing(kart));
    check_all();
    assert(!game_check_is_missing(gone) && game_check_is_missing(kart));

    // Behind damage nothing is known, and reading it again doesn't help.
    error = FR_INT_ERR;
    read_fails = true;
    game_check_forget();
    check_all();
    assert(!game_check_is_missing(kart) && game_check_is_missing(no_folder) && next_game == count);
    assert(game_check_get_picture(contra) == PICTURE_POSSIBLE);
    assert(strcmp(directory_take_damaged(), "/USA") == 0);
    read_fails = false;
    game_check_forget();
    check_all();
    assert(game_check_is_missing(kart) && !directory_take_damaged());

    // The pictures of a long playlist leave all places for the marks of history and playtime.
    int before = count;
    for (int i = 0; i < 1000; i++) {
        char path[64];
        snprintf(path, sizeof(path), "sd:/NES/Game %d.nes", i);
        assert(game_check_add_picture(path) == (i < PICTURES_MAX ? before + i : -1));
    }
    assert(game_check_add_picture("sd:/USA/kart.z64") == kart);

    // They stay between the covers that load at the same time, and keep the memory in small pieces.
    allocations = 0;
    for (int i = 0; count < GAMES_MAX + PICTURES_MAX; i++) {
        char path[64];
        snprintf(path, sizeof(path), "sd:/N64 - USA/Game %d (USA).z64", i);
        assert(game_check_add(path) == count - 1);
    }
    assert(allocations <= 14);
    assert(game_check_add("sd:/USA/One more.z64") == -1);
    assert(strcmp(games[before + PICTURES_MAX].path, "/N64 - USA/Game 0 (USA).z64") == 0);

    name_blocks_free(&paths);
    free(games);
    return system("rm -rf card") != 0;
}
