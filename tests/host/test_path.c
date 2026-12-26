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

static void expect(const char *raw, const char *want) {
    char *got = path_resolve("sd:/", "sd:/playlists/rpg", raw);
    if (want == NULL) {
        assert(got == NULL);
    } else {
        assert(got != NULL && strcmp(got, want) == 0);
    }
    free(got);
}

static void test_resolve(void) {
    expect("a.z64", "sd:/playlists/rpg/a.z64");
    expect("./sub//a.z64", "sd:/playlists/rpg/sub/a.z64");
    expect("../../roms/a.z64", "sd:/roms/a.z64");
    expect("../../../../../a.z64", "sd:/a.z64");
    expect("/roms/./b/../a.z64", "sd:/roms/a.z64");
    expect("/", "sd:/");
    expect("sd:/roms//a.z64", "sd:/roms/a.z64");
    expect("sd:/a/b/", "sd:/a/b");
    expect("...", "sd:/playlists/rpg/...");
    expect(".hidden/..x", "sd:/playlists/rpg/.hidden/..x");
    expect("", NULL);

    char *long_path = malloc(70000);
    memset(long_path, 'a', 69999);
    long_path[69999] = '\0';
    expect(long_path, NULL);
    free(long_path);
}

static void test_resolve_random(void) {
    const char alphabet[] = "/.a:";
    srand(1);
    for (int i = 0; i < 200000; i++) {
        char raw[16];
        int length = rand() % 15 + 1;
        for (int j = 0; j < length; j++) {
            raw[j] = alphabet[rand() % 4];
        }
        raw[length] = '\0';
        char *once = path_resolve("sd:/", "sd:/x/y", raw);
        assert(once != NULL && strlen(once) <= strlen("sd:/x/y/") + (size_t)length);
        // Anything up to ":/" counts as a storage prefix and is kept as is.
        assert(strstr(raw, ":/") != NULL || strstr(once, "/../") == NULL);
        free(once);
    }
}

static void test_create_knows_root(void) {
    path_t *path = path_create("sd:/roms/a.z64");
    path_t *copy = path_clone(path);
    path_pop(copy);
    assert(strcmp(path_get(copy), "sd:/roms") == 0 && !path_is_root(copy));
    path_pop(copy);
    assert(strcmp(path_get(copy), "sd:/") == 0 && path_is_root(copy));
    path_pop(copy);
    assert(strcmp(path_get(copy), "sd:/") == 0);
    path_push(copy, "roms");
    assert(strcmp(path_get(copy), "sd:/roms") == 0);
    path_free(copy);
    path_free(path);
}

int main(void) {
    test_resolve();
    test_resolve_random();
    test_long_path_keeps_root();
    test_push_onto_empty();
    test_create_knows_root();
    return 0;
}
