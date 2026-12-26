#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "libdragon.h"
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

bool file_is_missing (const char *path) {
    struct stat st;
    return stat(path, &st) != 0 && errno == ENOENT;
}

void break_file (const char *path) {
    remove(path);
    CHECK(symlink(path, path) == 0);
}

bool file_is_broken (const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
}

int64_t file_get_size (char *path) {
    struct stat st;
    return stat(path, &st) ? -1 : st.st_size;
}

bool file_rename (const char *old_path, const char *new_path) {
    remove(new_path);
    return !power_cut_before_rename && rename(old_path, new_path) == 0;
}

int dir_findnext (const char *path, dir_t *dir) {
    struct dirent *entry;
    do {
        entry = readdir(dir->d_cookie);
    } while (entry && entry->d_name[0] == '.');
    if (!entry) {
        closedir(dir->d_cookie);
        dir->d_cookie = NULL;
        return -1;
    }
    snprintf(dir->d_name, sizeof(dir->d_name), "%s", entry->d_name);
    dir->d_type = entry->d_type;
    return 0;
}

int dir_findfirst (const char *path, dir_t *dir) {
    dir->d_cookie = opendir(path);
    return dir->d_cookie ? dir_findnext(path, dir) : -2;
}
