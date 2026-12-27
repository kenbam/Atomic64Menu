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
    assert(!game_check_is_missing(gone));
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
    assert(!game_check_is_missing(-1));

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
    assert(strcmp(directory_take_damaged(), "/USA") == 0);
    read_fails = false;
    game_check_forget();
    check_all();
    assert(game_check_is_missing(kart) && !directory_take_damaged());

    // They stay between the covers that load at the same time, and keep the memory in small pieces.
    allocations = 0;
    for (int i = 0; count < GAMES_MAX; i++) {
        char path[64];
        snprintf(path, sizeof(path), "sd:/N64 - USA/Game %d (USA).z64", i);
        assert(game_check_add(path) == count - 1);
    }
    assert(allocations <= 14);
    assert(game_check_add("sd:/USA/One more.z64") == -1);
    assert(strcmp(games[GAMES_STEP].path, "/N64 - USA/Game 56 (USA).z64") == 0);

    name_blocks_free(&paths);
    free(games);
    return system("rm -rf card") != 0;
}
