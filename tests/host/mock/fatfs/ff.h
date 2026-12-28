// The few FatFS calls the menu makes directly, on top of the host file system.
#pragma once
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef uint8_t BYTE;
typedef uint32_t DWORD;
DWORD ff_wtoupper(DWORD uni);     // In ffunicode.c of FatFs
typedef enum { FR_OK = 0, FR_DISK_ERR, FR_INT_ERR, FR_NO_FILE, FR_NO_PATH, FR_EXIST, FR_INVALID_NAME, FR_DENIED } FRESULT;

static inline FRESULT f_unlink(const char *path) {
    return unlink(path) == 0 ? FR_OK : FR_NO_FILE;
}

static inline FRESULT f_rename(const char *from, const char *to) {
    if (access(from, F_OK) != 0) {
        return FR_NO_FILE;
    }
    if (access(to, F_OK) == 0) {
        return FR_EXIST;
    }
    return rename(from, to) == 0 ? FR_OK : FR_DISK_ERR;
}

static inline FRESULT f_mkdir(const char *path) {
    return mkdir(path, 0777) == 0 ? FR_OK : errno == EEXIST ? FR_EXIST : FR_DISK_ERR;
}

// Two names never lead to the same data here.
#define FA_READ     0x01
#define FA_WRITE    0x02
#define FA_CREATE_NEW   0x04
#define FA_CREATE_ALWAYS 0x08
typedef struct {
    struct { uint64_t objsize; uint32_t sclust; BYTE stat; } obj;
    BYTE flag;
} FIL;
static inline FRESULT f_open(FIL *file, const char *path, BYTE mode) {
    FILE *f = mode & FA_CREATE_NEW ? fopen(path, "wbx") : NULL;
    return f && fclose(f) == 0 ? FR_OK : FR_NO_FILE;
}
static inline FRESULT f_close(FIL *file) { return FR_OK; }
typedef unsigned int UINT;
typedef uint64_t FSIZE_t;
typedef uint32_t LBA_t;
static inline uint64_t f_size(FIL *file) { return 0; }
static inline FRESULT f_lseek(FIL *file, uint64_t offset) { return FR_DISK_ERR; }
static inline FRESULT f_read(FIL *file, void *data, UINT length, UINT *read) { return FR_DISK_ERR; }
static inline FRESULT f_write(FIL *file, const void *data, UINT length, UINT *written) { return FR_DISK_ERR; }

// Folders are read from "card" in the current one.
#define AM_HID  0x02
#define AM_SYS  0x04
#define AM_DIR  0x10

typedef struct {
    uint64_t fsize;
    uint16_t fdate, ftime;
    uint8_t fattrib;
    char fname[256];
} FILINFO;

static inline FRESULT f_stat(const char *path, FILINFO *info) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return errno == ENOENT ? FR_NO_FILE : FR_DISK_ERR;
    }
    *info = (FILINFO) { .fsize = st.st_size, .fattrib = S_ISDIR(st.st_mode) ? AM_DIR : 0 };
    return FR_OK;
}

// No test here reads sectors.
#define FS_FAT32    3
#define FS_EXFAT    4
typedef struct {
    BYTE fs_type, pdrv, *dirbuf, win[512];
    uint32_t winsect, n_fatent, database, csize;
} FATFS;

typedef struct {
    struct { FATFS *fs; uint32_t sclust; } obj;
    uint32_t dptr, sect;
    DIR *handle;
    char path[4096];
} fat_dir_t;
#define DIR fat_dir_t

static inline FRESULT f_opendir(DIR *dir, const char *path) {
    snprintf(dir->path, sizeof(dir->path), "card%s", path);
    dir->obj.fs = NULL;
    dir->handle = opendir(dir->path);
    return dir->handle ? FR_OK : errno == ENOENT ? FR_NO_PATH : FR_DISK_ERR;
}

static inline FRESULT f_readdir(DIR *dir, FILINFO *info) {
    struct dirent *entry;
    do {
        entry = readdir(dir->handle);
    } while (entry && (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0));
    *info = (FILINFO) {0};
    if (entry) {
        char path[8192];
        struct stat st = {0};
        snprintf(path, sizeof(path), "%s/%s", dir->path, entry->d_name);
        stat(path, &st);
        info->fsize = st.st_size;
        info->fattrib = S_ISDIR(st.st_mode) ? AM_DIR : 0;
        snprintf(info->fname, sizeof(info->fname), "%s", entry->d_name);
    }
    return FR_OK;
}

static inline FRESULT f_closedir(DIR *dir) {
    closedir(dir->handle);
    return FR_OK;
}
