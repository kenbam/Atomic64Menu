#define _GNU_SOURCE
#include <assert.h>
#include <stdlib.h>
#include <strings.h>

#include "menu/own_background.c"
#include "menu/path.c"
#include "utils/fs.c"
#include "utils/text_scan.c"

void sound_poll_if_low(void) {}

bool sector_cache_make_directory(const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void expect(const char *path, const char *text) {
    char buffer[16] = {0};
    FILE *f = fopen(path, "r");
    assert(f);
    fread(buffer, 1, sizeof(buffer) - 1, f);
    fclose(f);
    assert(strcmp(buffer, text) == 0);
}

int main(void) {
    char dir[] = "/tmp/own_background_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0);
    mkdir("pictures", 0777);

    assert(own_background_move("in_use", "pictures"));

    write_file("in_use", "one");
    assert(own_background_move("in_use", "pictures"));
    assert(!file_exists("in_use"));
    expect("pictures/Your own.background", "one");

    write_file("in_use", "two");
    assert(own_background_move("in_use", "pictures"));
    expect("pictures/Your own.background", "one");
    expect("pictures/Your own 2.background", "two");

    // Without the folder, the picture stays in its place.
    write_file("in_use", "three");
    assert(!own_background_move("in_use", "in_use/x"));
    expect("in_use", "three");

    return system("rm -r in_use pictures") != 0;
}
