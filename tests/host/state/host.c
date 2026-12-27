#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "libdragon.h"
#include "utils/fs.h"

bool power_cut_before_rename;
bool delete_fails;
void (*rename_hook) (void);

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

file_state_t file_get_state (const char *path, int64_t *size) {
    struct stat st;
    int result = stat(path, &st);
    if (size) {
        *size = result ? 0 : st.st_size;
    }
    if (result) {
        return errno == ENOENT ? FILE_MISSING : FILE_ERROR;
    }
    // See fill_card
    return S_ISREG(st.st_mode) || S_ISCHR(st.st_mode) ? FILE_FOUND : FILE_ERROR;
}

char *strip_fs_prefix (char *path) {
    char *found = strstr(path, ":/");
    return found ? found + 1 : path;
}

bool file_has_extensions (char *path, const char *extensions[]) {
    char *ext = strrchr(path, '.');
    for (int i = 0; ext && extensions[i]; i++) {
        if (strcasecmp(ext + 1, extensions[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool file_exists (char *path) {
    return file_get_state(path, NULL) == FILE_FOUND;
}

bool file_is_missing (const char *path) {
    return file_get_state(path, NULL) == FILE_MISSING;
}

void break_file (const char *path) {
    remove(path);
    const char *slash = strrchr(path, '/');
    CHECK(symlink(slash ? slash + 1 : path, path) == 0);
}

bool file_is_broken (const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
}

int64_t file_get_size (char *path) {
    struct stat st;
    return stat(path, &st) ? -1 : st.st_size;
}

char *file_basename (char *path) {
    char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

bool directory_create (char *path) {
    char command[600];
    snprintf(command, sizeof(command), "mkdir -p \"%s\"", path);
    return system(command) != 0;
}

bool file_create (const char *path) {
    FILE *f = fopen(path, "wbx");
    return f && fclose(f) == 0;
}

bool file_recreate (const char *path) {
    // fill_card() made a link, and the write has to end there.
    struct stat st;
    if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
        return true;
    }
    file_delete(path);
    return file_create(path);
}

bool file_delete (const char *path) {
    return !delete_fails && remove(path) == 0;
}

directory_result_t directory_read (const char *path, directory_entry_t *entry, void *arg) {
    DIR *dir = opendir(path);
    if (!dir) {
        return errno == ENOENT ? DIRECTORY_MISSING : DIRECTORY_ERROR;
    }
    struct dirent *found;
    while ((found = readdir(dir))) {
        char file[1024];
        struct stat st;
        snprintf(file, sizeof(file), "%s/%s", path, found->d_name);
        if (found->d_name[0] != '.' && stat(file, &st) == 0) {
            entry(arg, found->d_name, st.st_size, S_ISDIR(st.st_mode));
        }
    }
    closedir(dir);
    return DIRECTORY_COMPLETE;
}

bool file_drop_second_name (const char *name, const char *keep) { return true; }

bool file_overwrite (const char *path, size_t offset, const void *data, size_t length) {
    FILE *f = fopen(path, "r+b");
    bool ok = f && fseek(f, offset, SEEK_SET) == 0 && fwrite(data, 1, length, f) == length;
    if (f) {
        ok = fclose(f) == 0 && ok;
    }
    return ok;
}

bool file_rename (const char *old_path, const char *new_path) {
    if (rename_hook) {
        rename_hook();
    }
    remove(new_path);
    if (rename_hook) {
        rename_hook();
    }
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

void sound_poll_if_low (void) {}
