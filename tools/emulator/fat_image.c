// fat_image IMAGE make exfat|fat16|fat32 MEGABYTES [SOURCE TARGET]...
// fat_image IMAGE get PATH OUT
// Cards with other file systems than mtools knows, made with the FatFs of the menu. suspend_test.py compiles it.
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#define SECTOR  (512)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "fat_image: %s failed\n", #x); exit(1); } } while (0)

static FILE *image;
static LBA_t sectors;
static char data[1024 * 1024];

DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_initialize (BYTE drive) { return 0; }
DSTATUS disk_status (BYTE drive) { return 0; }

DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == GET_SECTOR_COUNT) {
        *(LBA_t *)buffer = sectors;
    } else if (command == GET_BLOCK_SIZE) {
        *(DWORD *)buffer = 1;
    }
    return RES_OK;
}

DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    return fseek(image, (long)sector * SECTOR, SEEK_SET) == 0 && fread(buffer, SECTOR, count, image) == count ? RES_OK : RES_ERROR;
}

DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    return fseek(image, (long)sector * SECTOR, SEEK_SET) == 0 && fwrite(buffer, SECTOR, count, image) == count ? RES_OK : RES_ERROR;
}

static void copy_in (const char *source, char *target) {
    for (char *slash = strchr(target, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        FRESULT result = f_mkdir(target);
        CHECK(result == FR_OK || result == FR_EXIST);
        *slash = '/';
    }
    FIL file;
    UINT done;
    size_t size;
    FILE *in = fopen(source, "rb");
    CHECK(in && f_open(&file, target, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    while ((size = fread(data, 1, sizeof(data), in)) > 0) {
        CHECK(f_write(&file, data, size, &done) == FR_OK && done == size);
    }
    CHECK(f_close(&file) == FR_OK && fclose(in) == 0);
}

static void copy_out (const char *path, const char *target) {
    FIL file;
    UINT size;
    CHECK(f_open(&file, path, FA_READ) == FR_OK);
    FILE *out = fopen(target, "wb");
    CHECK(out);
    do {
        CHECK(f_read(&file, data, sizeof(data), &size) == FR_OK && fwrite(data, 1, size, out) == size);
    } while (size > 0);
    CHECK(fclose(out) == 0);
}

int main (int count, char **arguments) {
    static FATFS fs;
    CHECK(count >= 5);
    bool make = strcmp(arguments[2], "make") == 0;
    image = fopen(arguments[1], make ? "w+b" : "rb");
    CHECK(image);
    if (make) {
        bool is_exfat = strcmp(arguments[3], "exfat") == 0, is_fat16 = strcmp(arguments[3], "fat16") == 0;
        static uint8_t work[64 * 1024];
        sectors = (LBA_t)atoi(arguments[4]) * 2048;
        CHECK(fseek(image, (long)sectors * SECTOR - 1, SEEK_SET) == 0 && fputc(0, image) == 0);
        // As cards are formatted, except for FAT32, which can't be this small then
        MKFS_PARM options = { .fmt = (is_exfat ? FM_EXFAT : is_fat16 ? FM_FAT : FM_FAT32) | FM_SFD, .au_size = is_exfat || is_fat16 ? 32768 : 4096, .n_fat = 2 };
        CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    }
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    if (!make) {
        copy_out(arguments[3], arguments[4]);
        return 0;
    }
    for (int i = 5; i + 1 < count; i += 2) {
        copy_in(arguments[i], arguments[i + 1]);
    }
    CHECK(f_unmount("") == FR_OK && fclose(image) == 0);
    return 0;
}
