/**
 * @file pak_backup.h
 * @brief Controller Pak backups on the SD card, and safe changes to a real pak
 * @ingroup menu
 */

#ifndef PAK_BACKUP_H__
#define PAK_BACKUP_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "pak_image.h"
#include "pak_io.h"

#define PAK_BACKUP_NAME_LENGTH  (128)
#define PAK_BACKUP_PATH_LENGTH  (256)

/** @brief Set the storage. Call once at startup. */
void pak_backup_init (const char *storage_prefix);

/**
 * @brief Get a folder with backups. Earlier versions of the menu had other ones, and their files stay there.
 *
 * @param index From 0.
 * @param of_notes Set if it has copies of single saves.
 * @return const char* NULL after the last folder.
 */
const char *pak_backup_get_folder (int index, bool *of_notes);

/**
 * @brief Write a file, read it back, and only then replace the old one.
 *
 * @return pak_err_t PAK_OK or PAK_ERR_FILE_WRITE.
 */
pak_err_t pak_file_save (const char *path, const uint8_t *data, size_t size);

/**
 * @brief Load the contents of a whole pak.
 *
 * @param path A dump of one or more banks. Of a file with four paks, as emulators make, this is the first.
 * @param data Set to the contents, to free after use.
 * @param banks Set to the number of banks.
 */
pak_err_t pak_file_load (const char *path, uint8_t **data, int *banks);

/** @brief List the saves in the same kind of file without loading it. */
pak_err_t pak_file_check (const char *path, pak_contents_t *contents, int *banks);

/** @brief The same as pak_file_load() for any file with full banks, even if a game would call the pak broken. */
pak_err_t pak_file_load_raw (const char *path, uint8_t **data, int *banks);

/**
 * @brief Load a copy of a single save.
 *
 * @param path File from this menu. In older ones, the name of the file says which save it is.
 * @param note Set to header and pages, to free after use.
 * @param size Set to the size of note.
 */
pak_err_t pak_note_file_load (const char *path, uint8_t **note, size_t *size);

/**
 * @brief Pick a file name that isn't used yet, from the date and what is on the pak.
 *
 * @param contents What is on the pak.
 * @param reason Added to the name, or NULL.
 * @param now Current time. If the clock isn't set, a number is used.
 * @param path Set to the full path.
 */
bool pak_backup_new_path (const pak_contents_t *contents, const char *reason, time_t now, char path[PAK_BACKUP_PATH_LENGTH]);

/**
 * @brief Read a whole pak.
 *
 * @param port Controller, from 0.
 * @param at_least Fail if the pak has fewer banks, and read at least these.
 * @param data Set to the contents, to free after use.
 * @param banks Set to the number of banks.
 */
pak_err_t pak_read_all (int port, int at_least, uint8_t **data, int *banks, pak_progress_t progress, const char *message);

/** @brief Copy a whole pak to a new file. The path of it goes to path. */
pak_err_t pak_backup_create (int port, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress);

/** @brief Copy one save to a new file. */
pak_err_t pak_backup_note (int port, const uint8_t *header, int index, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress);

/** @brief A change to a pak. */
typedef struct {
    enum {
        PAK_CHANGE_ERASE,
        PAK_CHANGE_REPLACE,         /**< Everything, with path and banks */
        PAK_CHANGE_ADD_NOTE,        /**< With data and size */
        PAK_CHANGE_DELETE_NOTE,     /**< With index */
    } type;
    const uint8_t *data;
    size_t size;
    const char *path;               /**< File that pak_file_check() accepts */
    int banks;
    int index;
    const uint8_t *header;          /**< First pages of the pak as the user saw them, or NULL */
    const char *reason;             /**< For the name of the backup, such as "before erase" */
} pak_change_t;

/**
 * @brief Change a pak. What was on it goes to a new backup first, unless it was empty.
 *
 * @param port Controller, from 0.
 * @param change What to do.
 * @param now Current time.
 * @param path Set to the path of the backup, or empty if none was needed.
 * @param progress Optional.
 */
pak_err_t pak_change_apply (int port, const pak_change_t *change, time_t now, char path[PAK_BACKUP_PATH_LENGTH], pak_progress_t progress);

/** @brief Fill in a new serial number. */
void pak_new_serial (uint8_t serial[24]);

#endif
