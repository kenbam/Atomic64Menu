#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "utils/fs.h"

bool power_cut_before_rename;

void write_file (const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(text, 1, strlen(text), f) == strlen(text));
    fclose(f);
}

char *read_file (const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    char *text = calloc(1, 1 << 20);
    CHECK(fread(text, 1, (1 << 20) - 1, f) < (1 << 20) - 1);
    fclose(f);
    return text;
}

bool file_is (const char *path, const char *text) {
    char *actual = read_file(path);
    bool same = actual && strcmp(actual, text) == 0;
    if (!same) {
        fprintf(stderr, "%s contains: %s\n", path, actual ? actual : "(missing)");
    }
    free(actual);
    return same;
}

void fill_card (const char *path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    remove(tmp);
    CHECK(symlink("/dev/full", tmp) == 0);
}

bool file_exists (char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool file_rename (const char *old_path, const char *new_path) {
    remove(new_path);
    return !power_cut_before_rename && rename(old_path, new_path) == 0;
}
