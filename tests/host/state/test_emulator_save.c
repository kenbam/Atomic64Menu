#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>

#include "host.h"
#include "menu/emulator_save.h"

#define KB 1024

static long size_of (const char *path) {
    struct stat st;
    return stat(path, &st) ? -1 : (long)st.st_size;
}

static void make_save (const char *path, int seed, size_t size) {
    FILE *f = fopen(path, "wb");
    for (size_t i = 0; i < size; i++) {
        fputc((i * 31 + (i >> 8) + seed) & 0xFF, f);
    }
    fclose(f);
}

// The first old_size bytes are unchanged and the rest is 0xFF.
static bool is_save (const char *path, int seed, size_t old_size, size_t size) {
    if (size_of(path) != (long)size) {
        return false;
    }
    FILE *f = fopen(path, "rb");
    bool ok = true;
    for (size_t i = 0; i < size; i++) {
        int expected = (i < old_size) ? (int)((i * 31 + (i >> 8) + seed) & 0xFF) : 0xFF;
        ok &= fgetc(f) == expected;
    }
    fclose(f);
    return ok;
}

static void limit_file_size (rlim_t size) {
    struct rlimit limit = { size, RLIM_INFINITY };
    CHECK(setrlimit(RLIMIT_FSIZE, &limit) == 0);
}

int main (void) {
    signal(SIGXFSZ, SIG_IGN);

    CHECK(emulator_save_grow("missing.sav", 128 * KB));
    CHECK(size_of("missing.sav") == -1 && size_of("missing.sav.bak") == -1);

    // One without contents is left to blank_save_make_if_missing(), without a copy.
    for (int length = 0; length < 3; length++) {
        FILE *f = fopen("blank.sav", "wb");
        fwrite("\xFF\xFF", 1, length, f);
        fclose(f);
        CHECK(emulator_save_grow("blank.sav", 128 * KB));
        CHECK(size_of("blank.sav") == length && size_of("blank.sav.bak") == -1);
    }

    static const size_t sizes[] = { 32 * KB, 64 * KB, 96 * KB };
    for (int i = 0; i < 3; i++) {
        make_save("a.sav", i, sizes[i]);
        CHECK(emulator_save_grow("a.sav", 128 * KB));
        CHECK(is_save("a.sav", i, sizes[i], 128 * KB));
        char backup[16];
        snprintf(backup, sizeof(backup), i ? "a.sav.bak%d" : "a.sav.bak", i + 1);
        CHECK(is_save(backup, i, sizes[i], sizes[i]));
        CHECK(is_save("a.sav.bak", 0, sizes[0], sizes[0]));
    }
    CHECK(size_of("a.sav.tmp") == -1);

    // Matching and larger files are left alone.
    CHECK(emulator_save_grow("a.sav", 128 * KB) && emulator_save_grow("a.sav", 32 * KB));
    CHECK(is_save("a.sav", 2, 96 * KB, 128 * KB) && size_of("a.sav.bak4") == -1);

    // The card fills up during the backup.
    make_save("b.sav", 7, 96 * KB);
    limit_file_size(50 * KB);
    CHECK(!emulator_save_grow("b.sav", 128 * KB));
    CHECK(is_save("b.sav", 7, 96 * KB, 96 * KB) && size_of("b.sav.bak") == -1);

    // The card fills up while writing the larger file.
    limit_file_size(100 * KB);
    CHECK(!emulator_save_grow("b.sav", 128 * KB));
    CHECK(is_save("b.sav", 7, 96 * KB, 96 * KB) && is_save("b.sav.bak", 7, 96 * KB, 96 * KB));
    CHECK(size_of("b.sav.tmp") == -1);
    limit_file_size(RLIM_INFINITY);

    // Power is lost during the swap. The next launch finishes it and doesn't start a blank save.
    power_cut_before_rename = true;
    CHECK(!emulator_save_grow("b.sav", 128 * KB));
    power_cut_before_rename = false;
    CHECK(size_of("b.sav") == -1);
    CHECK(emulator_save_grow("b.sav", 128 * KB));
    CHECK(is_save("b.sav", 7, 96 * KB, 128 * KB));
    CHECK(is_save("b.sav.bak", 7, 96 * KB, 96 * KB) && size_of("b.sav.bak2") == -1);
    return 0;
}
