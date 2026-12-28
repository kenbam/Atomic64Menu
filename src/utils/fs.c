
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
#include <fatfs/diskio.h>     // Needs the types of ff.h
#include <libdragon.h>

#include "fs.h"
#include "../menu/path.h"
#include "../flashcart/sector_cache.h"
#include "../menu/sound.h"
#include "hash.h"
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

bool file_get_details(const char *path, struct stat *details) {
    return stat(path, details) == 0;
}

file_state_t file_load(const char *path, size_t max_size, char **text, size_t *size) {
    FIL file;
    UINT done;
    *text = NULL;
    *size = 0;
    FRESULT result = f_open(&file, strip_fs_prefix((char *)path), FA_READ);
    if (result != FR_OK) {
        return (result == FR_NO_FILE || result == FR_NO_PATH) ? FILE_MISSING : FILE_ERROR;
    }
    *size = f_size(&file) > max_size ? max_size + 1 : f_size(&file);
    if (*size <= max_size && (*text = malloc(*size + 1))) {
        if (f_read(&file, *text, *size, &done) == FR_OK && done == *size) {
            (*text)[*size] = '\0';
        } else {
            free(*text);
            *text = NULL;
        }
    }
    f_close(&file);
    return FILE_FOUND;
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
    if (strncmp(path, "rom:", 4) == 0) {
        struct stat st;
        return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
    }
    // f_stat() doesn't know the root.
    directory_t directory;
    bool exists = directory_open(&directory, path) == DIRECTORY_MORE;
    directory_close(&directory);
    return exists;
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
            sound_poll_if_low();
            if (!sector_cache_make_directory(strip_fs_prefix(directory))) {
                error = true;
                break;
            }
        }

        if (separator != NULL) {
            *(separator - 1) = '/';
        }
    } while (separator != NULL);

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

bool file_recreate(const char *path) {
    // If it can't be deleted, it can't be created either.
    file_delete(path);
    return file_create(path);
}

bool file_delete(const char *path) {
    return f_unlink(strip_fs_prefix((char *)path)) == FR_OK;
}

typedef struct {
    DIR dir;
    FILINFO info;
    char path[];
} listing_t;

static directory_result_t get_directory_error(directory_t *directory, FRESULT result) {
    directory->is_damaged = result == FR_INT_ERR;
    directory->has_bad_name = result == FR_INVALID_NAME;
    return DIRECTORY_ERROR;
}

void *fs_get_volume(void) {
    DIR directory;
    if (f_opendir(&directory, "/") != FR_OK) {
        return NULL;
    }
    void *volume = directory.obj.fs;    // Closing clears it
    f_closedir(&directory);
    return volume;
}

directory_result_t directory_open(directory_t *directory, const char *path) {
    return directory_open_at(directory, path, 0);
}

directory_result_t directory_open_at(directory_t *directory, const char *path, uint32_t cluster) {
    *directory = (directory_t) {0};
    path = strip_fs_prefix((char *)path);
    size_t length = strlen(path);
    listing_t *listing = malloc(sizeof(listing_t) + length + 1);
    if (!listing) {
        errno = ENOMEM;
        return DIRECTORY_ERROR;
    }
    memcpy(listing->path, path, length + 1);
    FRESULT result = f_opendir(&listing->dir, cluster ? "/" : path);
    if (result == FR_OK && cluster) {
        // As f_opendir() does after it has found the folder
        listing->dir.obj.sclust = cluster;
        result = f_readdir(&listing->dir, NULL);
    }
    if (result == FR_OK) {
        directory->state = listing;
        return DIRECTORY_MORE;
    }
    free(listing);
    if (result == FR_NO_FILE || result == FR_NO_PATH) {
        return DIRECTORY_MISSING;
    }
    if (result == FR_INT_ERR) {
        directory_add_damaged(path, length);
    }
    return get_directory_error(directory, result);
}

directory_result_t directory_next(directory_t *directory) {
    listing_t *listing = directory->state;
    if (!listing) {
        return DIRECTORY_COMPLETE;
    }
    FRESULT result = f_readdir(&listing->dir, &listing->info);
    if (result == FR_OK && listing->info.fname[0]) {
        directory->name = listing->info.fname;
        directory->is_directory = listing->info.fattrib & AM_DIR;
        directory->is_hidden = listing->info.fattrib & (AM_HID | AM_SYS);
        directory->size = directory->is_directory ? 0 : listing->info.fsize;
        directory->time = ((uint32_t)listing->info.fdate << 16) | listing->info.ftime;
        return DIRECTORY_MORE;
    }
    if (result == FR_INT_ERR) {
        directory_add_damaged(listing->path, strlen(listing->path));
    }
    directory_close(directory);
    return result == FR_OK ? DIRECTORY_COMPLETE : get_directory_error(directory, result);
}

#define ENTRY_SIZE      (32)
#define EXFAT_CLUSTER   (52)    // In the entries of a file, which FatFs keeps together
#define EXFAT_SIZE      (56)

static uint32_t read_little_endian(const uint8_t *bytes) {
    return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

/** The entry that f_readdir() just returned, on a FAT card. NULL if it isn't in memory any more. */
static const uint8_t *get_fat_entry(const DIR *dir) {
    // FatFs went on to the next entry. This one is right before it, unless that is in another cluster.
    const FATFS *fs = dir->obj.fs;
    uint32_t next = dir->dptr % FS_SECTOR_SIZE;
    uint32_t sector = next ? dir->sect : dir->sect - 1;
    return dir->sect != 0 && fs->winsect == sector ? &fs->win[(next ? next : FS_SECTOR_SIZE) - ENTRY_SIZE] : NULL;
}

static uint32_t get_cluster(const uint8_t *entry) {
    return (read_little_endian(&entry[20]) & 0xFFFF) << 16 | (read_little_endian(&entry[24]) >> 16);
}

uint32_t directory_folder_cluster(const directory_t *directory) {
    const listing_t *listing = directory->state;
    const FATFS *fs = listing && directory->is_directory ? listing->dir.obj.fs : NULL;
    const uint8_t *entry = fs && fs->fs_type == FS_FAT32 ? get_fat_entry(&listing->dir) : NULL;
    uint32_t cluster = entry && (entry[11] & AM_DIR) ? get_cluster(entry) : 0;
    return cluster >= 2 && cluster < fs->n_fatent ? cluster : 0;
}

uint32_t directory_first_sector(const directory_t *directory) {
    const listing_t *listing = directory->state;
    if (!listing || directory->is_directory || directory->size == 0) {
        return 0;
    }
    const DIR *dir = &listing->dir;
    const FATFS *fs = dir->obj.fs;
    uint32_t cluster, size;
    if (fs->fs_type == FS_EXFAT) {
        cluster = read_little_endian(&fs->dirbuf[EXFAT_CLUSTER]);
        size = read_little_endian(&fs->dirbuf[EXFAT_SIZE]);
    } else {
        const uint8_t *entry = get_fat_entry(dir);
        if (!entry) {
            return 0;
        }
        cluster = get_cluster(entry);
        size = read_little_endian(&entry[28]);
    }
    if (size != (uint32_t)directory->size || cluster < 2 || cluster >= fs->n_fatent) {
        return 0;
    }
    return fs->database + (cluster - 2) * fs->csize;
}

bool directory_read_start(const directory_t *directory, uint32_t sector, void *buffer, size_t size) {
    const listing_t *listing = directory->state;
    if (!listing) {
        return false;
    }
    const FATFS *fs = listing->dir.obj.fs;
    uint32_t count = size / FS_SECTOR_SIZE;
    uint32_t end = fs->database + (fs->n_fatent - 2) * fs->csize;
    return sector >= fs->database && sector + count <= end && disk_read(fs->pdrv, buffer, sector, count) == RES_OK;
}

directory_result_t directory_first(directory_t *directory, const char *path) {
    directory_result_t result = directory_open(directory, path);
    return result == DIRECTORY_MORE ? directory_next(directory) : result;
}

void directory_close(directory_t *directory) {
    listing_t *listing = directory->state;
    if (listing) {
        f_closedir(&listing->dir);
        free(listing);
    }
    directory->state = NULL;
    directory->name = NULL;
}

directory_result_t directory_read(const char *path, directory_entry_t *entry, void *arg) {
    directory_t directory;
    directory_result_t result = directory_first(&directory, path);
    for (; result == DIRECTORY_MORE; result = directory_next(&directory)) {
        entry(arg, directory.name, directory.size, directory.is_directory);
    }
    return result;
}

static bool can_be_found(const char *path) {
    DIR dir;
    FRESULT result = f_opendir(&dir, path);
    if (result == FR_OK) {
        f_closedir(&dir);
    }
    return result != FR_INT_ERR;
}

static char damaged[256];           // Empty when there is nothing to tell

void directory_add_damaged(const char *path, size_t length) {
    static uint64_t known[16];
    static int known_count = 0;

    char name[sizeof(damaged)];
    if (length >= 2 && path[1] == ':') {
        path += 2;      // FatFs also gets paths as "0:menu", without a slash
        length -= 2;
    }
    bool has_slash = length > 0 && path[0] == '/';
    if (damaged[0] || length + !has_slash >= sizeof(name)) {
        return;     // The next time that something looks into it
    }
    name[0] = '/';
    memcpy(name + !has_slash, path, length);
    length += !has_slash;
    name[length] = '\0';
    while (length > 1 && (name[length - 1] == '/' || !can_be_found(name))) {
        while (length > 1 && name[length - 1] != '/') {
            length--;
        }
        length -= length > 1;
        name[length] = '\0';
    }
    uint64_t key = fnv1a64_str(name);
    for (int i = 0; i < known_count; i++) {
        if (known[i] == key) {
            return;
        }
    }
    if (known_count == sizeof(known) / sizeof(known[0])) {
        return;
    }
    known[known_count++] = key;
    strcpy(damaged, name);
}

bool directory_has_damaged(void) {
    return damaged[0] != '\0';
}

const char *directory_take_damaged(void) {
    static char taken[sizeof(damaged)];
    if (!damaged[0]) {
        return NULL;
    }
    strcpy(taken, damaged);
    damaged[0] = '\0';
    return taken;
}

bool file_drop_second_name(const char *name, const char *keep) {
    const char *name_fat = strip_fs_prefix((char *)name);
    FIL file;
    FRESULT result = f_open(&file, name_fat, FA_READ | FA_WRITE);
    bool read_only = result == FR_DENIED;
    if (read_only) {
        result = f_open(&file, name_fat, FA_READ);
    }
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
    if (same && read_only) {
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

bool file_save(const char *path, const void *data, size_t length) {
    FIL file;
    UINT written = 0;
    if (f_open(&file, strip_fs_prefix((char *)path), FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        return false;
    }
    bool ok = f_write(&file, data, length, &written) == FR_OK && written == length;
    return f_close(&file) == FR_OK && ok;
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
