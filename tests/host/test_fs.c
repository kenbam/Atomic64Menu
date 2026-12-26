#define _GNU_SOURCE
#include <assert.h>
#include <stdlib.h>
#include <strings.h>

#include "menu/path.c"
#include "utils/fs.c"

void sound_fill(void) {}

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
    char dir[] = "/tmp/menu_fs_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0);

    write_file("a", "one");
    assert(file_rename("a", "b"));
    write_file("a", "two");
    assert(file_rename("a", "b"));
    assert(!file_exists("a"));
    expect("b", "two");

    // Renaming a file that is not there must not delete the target.
    assert(!file_rename("missing", "b"));
    expect("b", "two");

    unlink("b");
    assert(rmdir(dir) == 0);
    return 0;
}
