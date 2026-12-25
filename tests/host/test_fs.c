#define _GNU_SOURCE
#include <assert.h>
#include <signal.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/resource.h>

#include "libs/mini.c/src/mini.c"
#include "menu/path.c"
#include "utils/fs.c"

static void save(const char *path, const char *value) {
    mini_t *ini = mini_try_load_safe(path);
    mini_set_string(ini, "menu", "key", value);
    mini_save_safe(ini, MINI_FLAGS_NONE);
    mini_free(ini);
}

static void expect(const char *path, const char *value) {
    mini_t *ini = mini_try_load_safe(path);
    assert(strcmp(mini_get_string(ini, "menu", "key", ""), value) == 0);
    mini_free(ini);
}

int main(void) {
    char dir[] = "/tmp/menu_fs_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0);

    save("config.ini", "one");
    save("config.ini", "two");
    expect("config.ini", "two");
    assert(!file_exists("config.ini.tmp"));

    // Power lost between deleting the old file and renaming the new one.
    assert(rename("config.ini", "config.ini.tmp") == 0);
    expect("config.ini", "two");
    assert(file_exists("config.ini"));

    // Renaming a file that is not there must not delete the target.
    assert(!file_rename("missing", "config.ini"));
    expect("config.ini", "two");

    // Full card: the write is cut short, the old file stays.
    char *big = malloc(64 * 1024);
    memset(big, 'x', 64 * 1024 - 1);
    big[64 * 1024 - 1] = '\0';
    signal(SIGXFSZ, SIG_IGN);
    struct rlimit limit;
    getrlimit(RLIMIT_FSIZE, &limit);
    rlim_t old = limit.rlim_cur;
    limit.rlim_cur = 4096;
    setrlimit(RLIMIT_FSIZE, &limit);
    save("config.ini", big);
    limit.rlim_cur = old;
    setrlimit(RLIMIT_FSIZE, &limit);
    free(big);
    assert(!file_exists("config.ini.tmp"));
    expect("config.ini", "two");

    unlink("config.ini");
    assert(rmdir(dir) == 0);
    return 0;
}
