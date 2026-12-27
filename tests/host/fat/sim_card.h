// A card in memory with FatFs on it, for tests that include the C files they test. A power cut or an error can come at every sector.
#pragma once
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#define SECTOR          (512)
#ifndef CARD_SECTORS
#define CARD_SECTORS    (540000)
#endif

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #x, situation); exit(1); } } while (0)

static char situation[128];

static int card_sectors;
static uint8_t card[CARD_SECTORS * SECTOR];
static uint8_t original[CARD_SECTORS * SECTOR];     // only of the sectors that changed
static bool changed[CARD_SECTORS];
static int changed_list[CARD_SECTORS];
static int changed_count;
static int writes, reads;
static int writes_until_cut = -1;   // then nothing works any more
static int fail_write = -1, fail_read = -1;
static bool fail_stays;             // Each later read of that sector fails, too
static LBA_t failed_sector;
static int bad_write = -1;          // The card says that it worked. Only of what is in files, not folders.
static bool bad_write_is_lost;      // or some bytes are wrong
static int commands, outage_start = -1, outage_end;     // in between everything fails
static bool power = true;
static FATFS fs;

DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_initialize (BYTE drive) { return 0; }
DSTATUS disk_status (BYTE drive) { return 0; }

DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == GET_SECTOR_COUNT) {
        *(LBA_t *)buffer = card_sectors;
    } else if (command == GET_BLOCK_SIZE) {
        *(DWORD *)buffer = 1;
    }
    return RES_OK;
}

static bool in_outage (void) {
    int command = commands++;
    return outage_start >= 0 && command >= outage_start && command < outage_end;
}

DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    if (reads++ == fail_read) {
        failed_sector = sector;
    }
    if (!power || in_outage() || reads - 1 == fail_read || (fail_stays && failed_sector >= sector && failed_sector < sector + count)) {
        return RES_ERROR;
    }
    CHECK(sector + count <= (LBA_t)card_sectors);
    memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(sector + count <= (LBA_t)card_sectors);
    if (in_outage()) {
        return RES_ERROR;
    }
    for (UINT i = 0; i < count; i++) {
        if (!power || writes == writes_until_cut) {
            power = false;
            return RES_ERROR;
        }
        if (writes++ == fail_write) {
            return RES_ERROR;
        }
        if (!changed[sector + i]) {
            changed[sector + i] = true;
            changed_list[changed_count++] = sector + i;
            memcpy(original + (sector + i) * SECTOR, card + (sector + i) * SECTOR, SECTOR);
        }
        bool is_bad = writes - 1 == bad_write && buffer != fs.win;
        if (!is_bad || !bad_write_is_lost) {
            memcpy(card + (sector + i) * SECTOR, buffer + i * SECTOR, SECTOR);
        }
        card[(sector + i) * SECTOR + 100] ^= is_bad && !bad_write_is_lost;
    }
    return RES_OK;
}

static void remember_card (void) {
    while (changed_count > 0) {
        changed[changed_list[--changed_count]] = false;
    }
}

static void restore_card (void) {
    while (changed_count > 0) {
        int sector = changed_list[--changed_count];
        memcpy(card + sector * SECTOR, original + sector * SECTOR, SECTOR);
        changed[sector] = false;
    }
}

static void turn_on (void) {
    power = true;
    writes = reads = 0;
    writes_until_cut = fail_write = fail_read = outage_start = bad_write = -1;
    fail_stays = false;
    failed_sector = -1;
    CHECK(f_mount(&fs, "", 1) == FR_OK);
}

/* What libdragon's fat.c does */

static int set_errno (FRESULT result) {
    CHECK(result != FR_INT_ERR);    // libdragon stops the console
    errno = result == FR_NO_FILE || result == FR_NO_PATH ? ENOENT : result == FR_EXIST ? EEXIST : EIO;
    return result == FR_OK ? 0 : -1;
}

static const char *fat_path (const char *path) {
    return strncmp(path, "sd:", 3) == 0 ? path + 3 : path;
}

static ssize_t cookie_read (void *file, char *data, size_t size) {
    UINT done;
    return set_errno(f_read(file, data, size, &done)) ? -1 : (ssize_t)done;
}

static ssize_t cookie_write (void *file, const char *data, size_t size) {
    UINT done;
    return set_errno(f_write(file, data, size, &done)) ? 0 : (ssize_t)done;
}

static int cookie_seek (void *file, off64_t *offset, int whence) {
    FIL *f = file;
    off64_t from = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (off64_t)f_tell(f) : (off64_t)f_size(f);
    if (set_errno(f_lseek(f, from + *offset))) {
        return -1;
    }
    *offset = f_tell(f);
    return 0;
}

static int cookie_close (void *file) {
    int result = set_errno(f_close(file));
    free(file);
    return result;
}

static FILE *sim_fopen (const char *path, const char *mode) {
    BYTE flags = strcmp(mode, "r+b") == 0 ? FA_READ | FA_WRITE : mode[0] == 'r' ? FA_READ : strcmp(mode, "wb") == 0 ? FA_WRITE | FA_CREATE_ALWAYS
        : strcmp(mode, "w+b") == 0 ? FA_READ | FA_WRITE | FA_CREATE_ALWAYS : FA_WRITE | FA_CREATE_NEW;
    FIL *file = calloc(1, sizeof(FIL));
    if (set_errno(f_open(file, fat_path(path), flags))) {
        free(file);
        return NULL;
    }
    return fopencookie(file, mode[0] == 'r' || mode[1] == '+' ? mode : "wb", (cookie_io_functions_t) { cookie_read, cookie_write, cookie_seek, cookie_close });
}

static int sim_stat (const char *path, struct stat *st) {
    FILINFO info;
    if (set_errno(f_stat(fat_path(path), &info))) {
        return -1;
    }
    *st = (struct stat) { .st_size = info.fsize, .st_mode = info.fattrib & AM_DIR ? S_IFDIR : S_IFREG };
    return 0;
}

#define fopen(path, mode)   sim_fopen(path, mode)
#define stat(path, st)      sim_stat(path, st)
#define remove(path)        set_errno(f_unlink(fat_path(path)))
#define mkdir(path, mode)   set_errno(f_mkdir(fat_path(path)))
