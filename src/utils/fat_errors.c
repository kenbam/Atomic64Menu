/**
 * @file fat_errors.c
 * @brief Keeps libdragon from stopping the console on a damaged card
 *
 * FatFs returns FR_INT_ERR when the file system is damaged, and libdragon has an assert against that in all of its functions.
 * The linker puts these functions in front of the ones in FatFs, see --wrap in the Makefile. f_opendir and f_readdir are not here,
 * because only fs.c calls them.
 */

#include <string.h>

#include <fatfs/ff.h>

#include "fs.h"

FRESULT __real_f_open (FIL *file, const TCHAR *path, BYTE mode);
FRESULT __real_f_close (FIL *file);
FRESULT __real_f_read (FIL *file, void *buffer, UINT length, UINT *done);
FRESULT __real_f_write (FIL *file, const void *buffer, UINT length, UINT *done);
FRESULT __real_f_lseek (FIL *file, FSIZE_t offset);
FRESULT __real_f_stat (const TCHAR *path, FILINFO *info);
FRESULT __real_f_unlink (const TCHAR *path);
FRESULT __real_f_mkdir (const TCHAR *path);
FRESULT __real_f_rename (const TCHAR *old_path, const TCHAR *new_path);
FRESULT __real_f_utime (const TCHAR *path, const FILINFO *info);

static FRESULT check_file (FRESULT result) {
    return result == FR_INT_ERR ? FR_DISK_ERR : result;
}

static FRESULT check_path (FRESULT result, const TCHAR *path) {
    if (result == FR_INT_ERR) {
        path = strip_fs_prefix((char *)path);
        const char *slash = strrchr(path, '/');
        directory_add_damaged(path, slash ? slash - path + 1 : 0);
    }
    return check_file(result);
}

FRESULT __wrap_f_open (FIL *file, const TCHAR *path, BYTE mode) {
    return check_path(__real_f_open(file, path, mode), path);
}

FRESULT __wrap_f_close (FIL *file) {
    return check_file(__real_f_close(file));
}

FRESULT __wrap_f_read (FIL *file, void *buffer, UINT length, UINT *done) {
    return check_file(__real_f_read(file, buffer, length, done));
}

FRESULT __wrap_f_write (FIL *file, const void *buffer, UINT length, UINT *done) {
    return check_file(__real_f_write(file, buffer, length, done));
}

FRESULT __wrap_f_lseek (FIL *file, FSIZE_t offset) {
    return check_file(__real_f_lseek(file, offset));
}

FRESULT __wrap_f_stat (const TCHAR *path, FILINFO *info) {
    return check_path(__real_f_stat(path, info), path);
}

FRESULT __wrap_f_unlink (const TCHAR *path) {
    return check_path(__real_f_unlink(path), path);
}

FRESULT __wrap_f_mkdir (const TCHAR *path) {
    return check_path(__real_f_mkdir(path), path);
}

FRESULT __wrap_f_rename (const TCHAR *old_path, const TCHAR *new_path) {
    return check_path(__real_f_rename(old_path, new_path), new_path);
}

FRESULT __wrap_f_utime (const TCHAR *path, const FILINFO *info) {
    return check_path(__real_f_utime(path, info), path);
}
