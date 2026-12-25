// The few FatFS calls the menu makes directly, on top of the host file system.
#pragma once
#include <errno.h>
#include <stdio.h>
#include <unistd.h>

typedef enum { FR_OK = 0, FR_DISK_ERR, FR_NO_FILE, FR_EXIST } FRESULT;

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
