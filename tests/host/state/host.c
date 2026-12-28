#include <dirent.h>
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

file_state_t file_load (const char *path, size_t max_size, char **text, size_t *size) {
    int64_t found;
    file_state_t state = file_get_state(path, &found);
    *size = found;
    *text = state == FILE_FOUND && *size <= max_size ? read_file(path) : NULL;
    return state;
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
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        return false;
    }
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

directory_result_t directory_open (directory_t *directory, const char *path) {
    *directory = (directory_t) { .state = opendir(path) };
    return directory->state ? DIRECTORY_MORE : errno == ENOENT ? DIRECTORY_MISSING : DIRECTORY_ERROR;
}

directory_result_t directory_next (directory_t *directory) {
    struct dirent *found;
    do {
        found = readdir(directory->state);
    } while (found && found->d_name[0] == '.');
    if (!found) {
        directory_close(directory);
        return DIRECTORY_COMPLETE;
    }
    struct stat st = {0};
    fstatat(dirfd(directory->state), found->d_name, &st, 0);
    directory->name = found->d_name;
    directory->is_directory = S_ISDIR(st.st_mode);
    directory->size = directory->is_directory ? 0 : st.st_size;
    return DIRECTORY_MORE;
}

directory_result_t directory_first (directory_t *directory, const char *path) {
    directory_result_t result = directory_open(directory, path);
    return result == DIRECTORY_MORE ? directory_next(directory) : result;
}

void directory_close (directory_t *directory) {
    if (directory->state) {
        closedir(directory->state);
    }
    directory->state = NULL;
}

directory_result_t directory_read (const char *path, directory_entry_t *entry, void *arg) {
    directory_t directory;
    directory_result_t result = directory_first(&directory, path);
    for (; result == DIRECTORY_MORE; result = directory_next(&directory)) {
        entry(arg, directory.name, directory.size, directory.is_directory);
    }
    return result;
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

void sound_poll_if_low (void) {}
