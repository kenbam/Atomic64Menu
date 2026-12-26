
/**
 * @file fs.c
 * @brief Implementation of file system utility functions.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fatfs/ff.h>
#include <libdragon.h>

#include "fs.h"
#include "../menu/path.h"
#include "../menu/sound.h"
#include "utils.h"

#define FILE_MODIFIED   (0x40)  // FA_MODIFIED, which FatFs keeps to itself

/**
 * @brief Strip the file system prefix from a path.
 *
 * Removes the file system prefix (such as ":/") from the provided path string.
 *
 * @param path The path from which to strip the prefix.
 * @return A pointer to the path without the prefix.
 */
char *strip_fs_prefix(char *path) {
    const char *prefix = ":/";
    char *found = strstr(path, prefix);
    if (found) {
        return (found + strlen(prefix) - 1);
    }
    return path;
}

/**
 * @brief Get the basename of a path.
 *
 * Returns a pointer to the basename (the final component) of the provided path.
 *
 * @param path The path from which to get the basename.
 * @return A pointer to the basename of the path.
 */
char *file_basename(char *path) {
    char *base = strrchr(path, '/');
    return base ? base + 1 : path;
}

/**
 * @brief Check if a file exists at the given path.
 *
 * Checks if a file exists at the specified path.
 *
 * @param path The path to the file.
 * @return true if the file exists, false otherwise.
 */
bool file_exists(char *path) {
    return file_get_state(path, NULL) == FILE_FOUND;
}

file_state_t file_get_state(const char *path, int64_t *size) {
    if (size) {
        *size = 0;
    }
    if (strncmp(path, "rom:", 4) == 0) {
        struct stat st;
        if (stat(path, &st)) {
            return errno == ENOENT ? FILE_MISSING : FILE_ERROR;
        }
        if (size) {
            *size = st.st_size;
        }
        return S_ISREG(st.st_mode) ? FILE_FOUND : FILE_ERROR;
    }
    // stat() stops the console when it finds an error in the file system.
    FILINFO info;
    FRESULT result = f_stat(strip_fs_prefix((char *)path), &info);
    if (result != FR_OK) {
        return (result == FR_NO_FILE || result == FR_NO_PATH) ? FILE_MISSING : FILE_ERROR;
    }
    if (size) {
        *size = info.fsize;
    }
    return (info.fattrib & AM_DIR) ? FILE_ERROR : FILE_FOUND;
}

bool file_is_missing(const char *path) {
    return file_get_state(path, NULL) == FILE_MISSING;
}

/**
 * @brief Get the size of a file at the given path.
 *
 * Returns the size of the file at the specified path in bytes.
 *
 * @param path The path to the file.
 * @return The size of the file in bytes, or -1 if the file does not exist or an error occurs.
 */
int64_t file_get_size(char *path) {
    int64_t size;
    return file_get_state(path, &size) == FILE_FOUND ? size : -1;
}

/**
 * @brief Allocate a file of the specified size at the given path.
 *
 * Creates a file of the specified size at the provided path. The file is filled with zeros.
 *
 * @param path The path to the file.
 * @param size The size of the file to create in bytes.
 * @return true on error, false on success.
 */
bool file_allocate(char *path, size_t size) {
    FILE *f;
    if ((f = fopen(path, "wb")) == NULL) {
        return true;
    }
    if (fseek(f, size, SEEK_SET)) {
        fclose(f);
        return true;
    }
    if ((size_t)(ftell(f)) != size) {
        fclose(f);
        return true;
    }
    if (fclose(f)) {
        return true;
    }
    return false;
}

/**
 * @brief Fill a file with the specified value.
 *
 * Fills the file at the given path with the specified byte value.
 *
 * @param path The path to the file.
 * @param value The value to fill the file with (byte).
 * @return true on error, false on success.
 */
bool file_fill(char *path, uint8_t value) {
    FILE *f;
    bool error = false;
    uint8_t buffer[FS_SECTOR_SIZE * 8];
    size_t bytes_to_write;

    for (size_t i = 0; i < sizeof(buffer); i++) {
        buffer[i] = value;
    }

    if ((f = fopen(path, "rb+")) == NULL) {
        return true;
    }

    setbuf(f, NULL);

    fseek(f, 0, SEEK_END);
    long end = ftell(f);
    size_t size = (end > 0) ? (size_t)end : 0;
    error = (end < 0);
    fseek(f, 0, SEEK_SET);

    for (size_t i = 0; i < size; i += sizeof(buffer)) {
        bytes_to_write = MIN(size - ftell(f), sizeof(buffer));
        if (fwrite(buffer, 1, bytes_to_write, f) != bytes_to_write) {
            error = true;
            break;
        }
    }

    if (fclose(f)) {
        error = true;
    }

    return error;
}

/**
 * @brief Check if a file has one of the specified extensions.
 *
 * Checks if the file at the given path has one of the specified extensions.
 *
 * @param path The path to the file.
 * @param extensions An array of extensions to check (NULL-terminated).
 * @return true if the file has one of the specified extensions, false otherwise.
 */
bool file_has_extensions(char *path, const char *extensions[]) {
    char *ext = strrchr(path, '.');

    if (ext == NULL) {
        return false;
    }

    while (*extensions != NULL) {
        if (strcasecmp(ext + 1, *extensions) == 0) {
            return true;
        }
        extensions++;
    }

    return false;
}

/**
 * @brief Check if a directory exists at the given path.
 *
 * Checks if a directory exists at the specified path.
 *
 * @param path The path to the directory.
 * @return true if the directory exists, false otherwise.
 */
bool directory_exists(char *path) {
    struct stat st;
    int error = stat(path, &st);
    return ((error == 0) && S_ISDIR(st.st_mode));
}

/**
 * @brief Create a directory at the given path.
 *
 * Creates a directory at the specified path, including any necessary parent directories.
 *
 * @param path The path to the directory.
 * @return false if the directory was successfully created, true if there was an error.
 */
bool directory_create(char *path) {
    bool error = false;

    if (directory_exists(path)) {
        return false;
    }

    char *directory = strdup(path);
    if (!directory) {
        return true;
    }
    char *separator = strip_fs_prefix(directory);

    if (separator != directory) {
        separator++;
    }

    do {
        separator = strchr(separator, '/');

        if (separator != NULL) {
            *separator++ = '\0';
        }

        if (directory[0] != '\0') {
            // FatFs clears the cluster of a new folder one sector at a time, which takes 0.7 s with a slow card.
            sound_fill();
            FRESULT result = f_mkdir(strip_fs_prefix(directory));
            if (result != FR_OK && result != FR_EXIST) {
                error = true;
                break;
            }
        }

        if (separator != NULL) {
            *(separator - 1) = '/';
        }
    } while (separator != NULL);
    sound_fill();       // The caller goes on with the card

    free(directory);

    return error;
}

bool file_rename(const char *old_path, const char *new_path) {
    const char *old_fat = strip_fs_prefix((char *)old_path);
    const char *new_fat = strip_fs_prefix((char *)new_path);
    FRESULT result = f_rename(old_fat, new_fat);
    if (result == FR_EXIST) {
        // Only now is the old file known to exist, so the target can go.
        f_unlink(new_fat);
        result = f_rename(old_fat, new_fat);
    }
    return (result == FR_OK);
}

bool file_create(const char *path) {
    FIL file;
    return f_open(&file, strip_fs_prefix((char *)path), FA_WRITE | FA_CREATE_NEW) == FR_OK && f_close(&file) == FR_OK;
}

bool file_clear(const char *path) {
    FIL file;
    const char *path_fat = strip_fs_prefix((char *)path);
    if (f_open(&file, path_fat, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        return f_close(&file) == FR_OK;
    }
    f_unlink(path_fat);
    return file_create(path);
}

bool file_delete(const char *path) {
    return f_unlink(strip_fs_prefix((char *)path)) == FR_OK;
}

directory_result_t directory_read(const char *path, directory_entry_t *entry, void *arg) {
    DIR dir;
    FILINFO info;
    FRESULT result = f_opendir(&dir, strip_fs_prefix((char *)path));
    if (result != FR_OK) {
        return (result == FR_NO_FILE || result == FR_NO_PATH) ? DIRECTORY_MISSING : DIRECTORY_ERROR;
    }
    while ((result = f_readdir(&dir, &info)) == FR_OK && info.fname[0]) {
        entry(arg, info.fname, info.fsize, (info.fattrib & AM_DIR) != 0);
    }
    f_closedir(&dir);
    return result == FR_OK ? DIRECTORY_COMPLETE : DIRECTORY_ERROR;
}

bool file_drop_second_name(const char *name, const char *keep) {
    const char *name_fat = strip_fs_prefix((char *)name);
    FIL file;
    FRESULT result = f_open(&file, name_fat, FA_READ | FA_WRITE);
    if (result != FR_OK) {
        return result == FR_NO_FILE || result == FR_NO_PATH;
    }
    FIL other;
    bool same = false;
    result = f_open(&other, strip_fs_prefix((char *)keep), FA_READ);
    if (result == FR_OK) {
        same = file.obj.sclust != 0 && file.obj.sclust == other.obj.sclust;
        f_close(&other);
    } else if (result != FR_NO_FILE && result != FR_NO_PATH) {
        f_close(&file);
        return false;
    }
    if (same) {
        // An empty file has no data that f_unlink could free.
        file.obj.sclust = 0;
        file.obj.objsize = 0;
        file.obj.stat = 0;
        file.flag |= FILE_MODIFIED;
    }
    if (f_close(&file) != FR_OK) {
        return !same;
    }
    if (same) {
        f_unlink(name_fat);
    }
    return true;
}

bool file_overwrite(const char *path, size_t offset, const void *data, size_t length) {
    FIL file;
    UINT written = 0;
    if ((offset | length) % FS_SECTOR_SIZE || f_open(&file, strip_fs_prefix((char *)path), FA_READ | FA_WRITE) != FR_OK) {
        return false;
    }
    bool ok = offset + length <= f_size(&file) && f_lseek(&file, offset) == FR_OK
        && f_write(&file, data, length, &written) == FR_OK && written == length;
    // Nothing in the directory changed but the date, and writing that could damage the entry if power is lost.
    file.flag &= ~FILE_MODIFIED;
    return f_close(&file) == FR_OK && ok;
}

bool resolve_existing_rom_path(const char *storage_prefix, const char *current_path, char *out, size_t out_len) {
    if (!current_path || current_path[0] == '\0' || !out || out_len == 0) {
        return false;
    }
    if (file_exists((char *)current_path)) {
        snprintf(out, out_len, "%s", current_path);
        return true;
    }
    if (storage_prefix && current_path[0] == '/') {
        path_t *prefixed = path_init((char *)storage_prefix, (char *)current_path);
        if (prefixed && file_exists(path_get(prefixed))) {
            snprintf(out, out_len, "%s", path_get(prefixed));
            path_free(prefixed);
            return true;
        }
        path_free(prefixed);
    }
    return false;
}

// libdragon has no function for this. It does the same at the end of a directory.
void directory_close (void *cookie) {
    f_closedir(cookie);
    free(cookie);
}
