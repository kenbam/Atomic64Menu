#include <assert.h>
#include <string.h>

#include "menu/path.c"

static void test_long_path_keeps_root(void) {
    char name[201];
    memset(name, 'a', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';

    path_t *path = path_init("sd:/", "/");
    for (int i = 0; i < 5; i++) {
        path_push(path, name);
    }
    assert(strcmp(path_last_get(path), name) == 0);
    for (int i = 0; i < 5; i++) {
        path_pop(path);
    }
    assert(path_is_root(path));
    assert(strcmp(path_get(path), "sd:/") == 0);
    path_free(path);
}

static void test_push_onto_empty(void) {
    path_t *path = path_create("");
    path_push(path, "roms");
    assert(strcmp(path_get(path), "/roms") == 0);
    path_free(path);
}

int main(void) {
    test_long_path_keeps_root();
    test_push_onto_empty();
    return 0;
}
