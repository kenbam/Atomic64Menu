#ifndef UTILS_FS_H__
#define UTILS_FS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

/**
 * @def FS_SECTOR_SIZE
 * @brief The size of a file system sector in bytes.
 */
#define FS_SECTOR_SIZE      (512)

/** @brief The longest name of a file on a card, counted as file_name_get_units() does. */
#define FILE_NAME_UNITS_MAX (255)

/** @brief Letters of a name as FAT counts them, in UTF-16. */
static inline int file_name_get_units (const char *name, size_t length) {
    int units = 0;
    for (size_t i = 0; i < length; i++) {
        uint8_t byte = name[i];
        units += ((byte & 0xC0) != 0x80) + (byte >= 0xF0);
    }
    return units;
}

/**
 * @file fs.h
 * @brief File system utility functions for file and directory operations.
 * @ingroup utils
 */

/**
 * @brief Strip the file system prefix from a path.
 *
 * Removes the file system prefix (such as ":/") from the provided path string.
 *
 * @param path The path from which to strip the prefix.
 * @return A pointer to the path without the prefix.
 */
char *strip_fs_prefix(char *path);

/**
 * @brief Get the basename of a path.
 *
 * Returns a pointer to the basename (the final component) of the provided path.
 *
 * @param path The path from which to get the basename.
 * @return A pointer to the basename of the path.
 */
char *file_basename(char *path);

/**
 * @brief Check if a file exists at the given path.
 *
 * Checks if a file exists at the specified path.
 *
 * @param path The path to the file.
 * @return true if the file exists, false otherwise.
 */
bool file_exists(char *path);

/** @brief The FATFS of the SD card, or NULL if it can't be read. */
void *fs_get_volume(void);

/**
 * @brief Check if a path is known not to exist, which file_exists() can't tell from a read error.
 */
bool file_is_missing(const char *path);

/**
 * @brief Get the size of a file at the given path.
 *
 * Returns the size of the file at the specified path in bytes.
 *
 * @param path The path to the file.
 * @return The size of the file in bytes, or -1 if the file does not exist or an error occurs.
 */
int64_t file_get_size(char *path);

/**
 * @brief Check if a file has one of the specified extensions.
 *
 * Checks if the file at the given path has one of the specified extensions.
 *
 * @param path The path to the file.
 * @param extensions An array of extensions to check (NULL-terminated).
 * @return true if the file has one of the specified extensions, false otherwise.
 */
bool file_has_extensions(char *path, const char *extensions[]);

/**
 * @brief Check if a directory exists at the given path.
 *
 * Checks if a directory exists at the specified path.
 *
 * @param path The path to the directory.
 * @return true if the directory exists, false otherwise.
 */
bool directory_exists(char *path);

/**
 * @brief Create a directory at the given path.
 *
 * Creates a directory at the specified path, including any necessary parent directories.
 *
 * @param path The path to the directory.
 * @return false if the directory was successfully created, true if there was an error.
 */
bool directory_create(char *path);

/**
 * @brief Atomically rename a file, replacing the destination if it exists.
 *
 * Uses FatFs f_rename under the hood. Removes the destination first
 * since FAT32 rename cannot overwrite.
 *
 * @param old_path Source path.
 * @param new_path Destination path.
 * @return true on success, false on error.
 */
bool file_rename(const char *old_path, const char *new_path);

/** @brief Result of file_get_state(). */
typedef enum {
    FILE_FOUND,
    FILE_MISSING,   /**< It is certain that there is no such file */
    FILE_ERROR,     /**< It can't be read now, or it is a directory */
} file_state_t;

/**
 * @brief Look for a file. Unlike stat(), this doesn't stop the console when the file system is damaged.
 *
 * @param size Gets the size of the file. Can be NULL.
 */
file_state_t file_get_state(const char *path, int64_t *size);

/**
 * @brief Read a whole file with one search of its folder, which takes 10 ms with hundreds of games.
 *
 * @param text Gets the contents with a 0 after them, or NULL if the file is missing, larger than max_size or can't be read. Free it.
 * @param size Gets the size of the file, or more than max_size.
 */
file_state_t file_load(const char *path, size_t max_size, char **text, size_t *size);

/** @brief As stat(), for the date and what else file_get_state() doesn't tell. Returns true on success. */
bool file_get_details(const char *path, struct stat *details);

/**
 * @brief Create an empty file, if there is none with this name. Returns true on success.
 *
 * Unlike fopen(), this doesn't stop the console when the directory is damaged. After it, the file can be opened with "wb".
 */
bool file_create(const char *path);

/**
 * @brief As file_create(), but an old file is deleted first.
 *
 * After a cut on exFAT or an error of the card, an old file can have clusters that count as free. fopen() with "wb" would stop the console.
 */
bool file_recreate(const char *path);

/** @brief Write a small file at once, in place of an old one. Without power or room, less of it can be there. Returns true on success. */
bool file_save(const char *path, const void *data, size_t length);

/** @brief As remove(), which stops the console when it finds an error in the file system. Returns true on success. */
bool file_delete(const char *path);

/** @brief Result of the functions that list a directory. */
typedef enum {
    DIRECTORY_COMPLETE,
    DIRECTORY_MISSING,
    DIRECTORY_ERROR,    /**< There may be more entries */
    DIRECTORY_MORE,
} directory_result_t;

/** @brief A directory that is being listed. Set it to zero before anything else. */
typedef struct {
    const char *name;       /**< Of the current entry, until the next call */
    int64_t size;           /**< 0 for a directory */
    uint32_t time;          /**< Of the last change, as FatFs has it. Only good to compare. */
    bool is_directory;
    bool is_hidden;         /**< Marked as hidden or as part of a system */
    bool is_damaged;        /**< After DIRECTORY_ERROR: only a PC can repair it. The entries up to here can be used. */
    bool has_bad_name;      /**< After DIRECTORY_ERROR: FatFs doesn't allow this name */
    void *state;            /**< NULL when it is closed */
} directory_t;

/**
 * @brief Open a directory. Returns DIRECTORY_MORE if that worked, also for an empty one.
 *
 * After a power cut a directory can have an incomplete entry. This and directory_next() return an error there,
 * while dir_findfirst() and stat() stop the console.
 */
directory_result_t directory_open(directory_t *directory, const char *path);

/** @brief The same for a folder that directory_folder_cluster() knows. Opening it by its path reads all of the folder that it is in. */
directory_result_t directory_open_at(directory_t *directory, const char *path, uint32_t cluster);

/** @brief Find where the folder starts that directory_next() just found. Returns 0 if it isn't known. Only reads what is in memory. */
uint32_t directory_folder_cluster(const directory_t *directory);

/** @brief Go to the next entry. Anything else than DIRECTORY_MORE closes the directory. */
directory_result_t directory_next(directory_t *directory);

/** @brief Open a directory and go to its first entry. */
directory_result_t directory_first(directory_t *directory, const char *path);

/**
 * @brief Find where the file starts that directory_next() just found, which is far faster than opening it in a large directory.
 *
 * Call it before anything else uses the card. It only reads what is in memory.
 *
 * @return Number of the first sector, or 0 if it isn't known. Then open the file.
 */
uint32_t directory_first_sector(const directory_t *directory);

/** @brief Read the first `size` bytes of a file from the sector that directory_first_sector() found. Up to 4 KB, in whole sectors. */
bool directory_read_start(const directory_t *directory, uint32_t sector, void *buffer, size_t size);

/** @brief Close a directory that was not read to the end. Does nothing if it is closed. */
void directory_close(directory_t *directory);

/** @brief Called by directory_read() for each entry. The size of a directory is 0. */
typedef void directory_entry_t(void *arg, const char *name, int64_t size, bool is_directory);

/** @brief Read all entries of a directory. */
directory_result_t directory_read(const char *path, directory_entry_t *entry, void *arg);

/** @brief Remember for directory_take_damaged() that this directory is damaged, or one above it if it can't be found. */
void directory_add_damaged(const char *path, size_t length);

/** @brief The path of a damaged directory that was found since the last call, or NULL. Each one comes only once. */
const char *directory_take_damaged(void);

/** @brief Whether directory_take_damaged() has something to tell. */
bool directory_has_damaged(void);

/**
 * @brief Remove a name that leads to the same data as another one.
 *
 * Losing power during file_rename() can leave both names. Deleting or overwriting either of them
 * would then free the data of the other. Does nothing for files with data of their own.
 *
 * @param name The name to remove.
 * @param keep The file that has to stay.
 * @return false if they may still lead to the same data.
 */
bool file_drop_second_name(const char *name, const char *keep);

/**
 * @brief Write whole sectors into a file that is already there, without any change to its directory.
 *
 * @return true on success.
 */
bool file_overwrite(const char *path, size_t offset, const void *data, size_t length);

/**
 * @brief Resolve a ROM path, trying the raw path then with a storage prefix.
 *
 * @param storage_prefix  Optional SD mount prefix (e.g., "sd:/").
 * @param current_path    Path to check.
 * @param out             Output buffer for the resolved path.
 * @param out_len         Size of the output buffer.
 * @return true if a valid file was found, false otherwise.
 */
bool resolve_existing_rom_path(const char *storage_prefix, const char *current_path, char *out, size_t out_len);

/** @brief What macOS leaves next to each file. Opening one that is named like a ROM hangs the console. */
static inline bool is_macos_leftover (const char *name) {
    return name[0] == '.' && name[1] == '_';
}

#endif // UTILS_FS_H__
