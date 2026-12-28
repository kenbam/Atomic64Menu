// FatFs writes a file from cartridge memory, through the sector cache. The clusters it gets may have belonged to a file that was
// read and replaced a moment ago, so the cache still has them. It must not copy the new contents with the CPU, which can't read there.
#define disk_initialize     __real_disk_initialize
#define disk_read           __real_disk_read
#define disk_write          __real_disk_write
#define disk_ioctl          __real_disk_ioctl
#include "sim_card.h"
#undef disk_initialize
#undef disk_read
#undef disk_write
#undef disk_ioctl
#include <sanitizer/asan_interface.h>

#define CART_ADDRESS        (0x12BE0000u)
static uint8_t cart[256 * 1024];
#define PhysicalAddr(p)     ((const uint8_t *)(p) >= cart && (const uint8_t *)(p) < cart + sizeof(cart) ? \
    CART_ADDRESS + (uint32_t)((const uint8_t *)(p) - cart) : 0u)

#define MOCK_LIBCART_H
#define CART_SC 3
static int cart_type = CART_SC;
static int sc_card_wr_cart (uint32_t address, uint32_t sector, uint32_t count) {
    ASAN_UNPOISON_MEMORY_REGION(cart, sizeof(cart));
    DRESULT result = __real_disk_write(0, cart + (address - CART_ADDRESS), sector, count);
    ASAN_POISON_MEMORY_REGION(cart, sizeof(cart));
    return result == RES_OK ? 0 : -1;
}

static void background_read_make_way (void) {}
static void background_step (void) {}
static bool is_memory_expanded (void) { return true; }
#define BACKGROUND_READ_H__
#define BACKGROUND_LOAD_H__
#define FILE_SEEK_H__
static void background_load_forget_all (void) {}
static void background_load_card_written (LBA_t sector, UINT count) {}
static void file_seek_forget_all (void) {}
static void file_seek_card_read (LBA_t sector) {}
static void file_seek_card_written (LBA_t sector, UINT count) {}
#include "flashcart/flashcart_utils.h"
void pi_dma_read_data (void *src, void *dst, size_t length) { memcpy(dst, src, length); }
void pi_dma_read_data_start (void *src, void *dst, size_t length) { memcpy(dst, src, length); }

#include "flashcart/sector_cache.c"

DSTATUS disk_initialize (BYTE drive) { return __wrap_disk_initialize(drive); }
DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_read(drive, buffer, sector, count); }
DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_write(drive, buffer, sector, count); }
DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) { return __wrap_disk_ioctl(drive, command, buffer); }

static uint8_t bytes[sizeof(cart)];

static void write_file (const char *path, const void *data, UINT size) {
    FIL file;
    UINT done;
    CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    CHECK(f_write(&file, data, size, &done) == FR_OK && done == size && f_close(&file) == FR_OK);
}

static void read_file (const char *path, UINT size) {
    FIL file;
    UINT done;
    CHECK(f_open(&file, path, FA_READ) == FR_OK && f_read(&file, bytes, size, &done) == FR_OK && done == size && f_close(&file) == FR_OK);
}

/** As the playtime at a start of the menu: it is read, and another file takes its place. */
static void replace_small_file (UINT size) {
    read_file("playtime.ini", size);
    write_file("playtime.ini.tmp", bytes, size);
    CHECK(f_unlink("playtime.ini") == FR_OK && f_rename("playtime.ini.tmp", "playtime.ini") == FR_OK);
}

int main (void) {
    static const struct { const char *name; BYTE format; int cluster, sectors; } formats[] = {
        { "FAT16", FM_FAT, 4096, 60000 }, { "exFAT", FM_EXFAT, 4096, 60000 }, { "exFAT", FM_EXFAT, 32768, 60000 }, { "FAT32", FM_FAT32, 512, 80000 },
    };
    static uint8_t work[64 * 1024];
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        for (int files = 0; files < 20; files++) {
            snprintf(situation, sizeof(situation), "%s, clusters of %d, %d files", formats[i].name, formats[i].cluster, files);
            card_sectors = formats[i].sectors;
            memset(card, 0, (size_t)card_sectors * SECTOR);
            remember_card();
            MKFS_PARM options = { .fmt = formats[i].format | FM_SFD, .au_size = formats[i].cluster, .n_fat = 2 };
            CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK && f_mount(&fs, "", 1) == FR_OK);
            CHECK((fs.fs_type == FS_EXFAT) == (formats[i].format == FM_EXFAT) && (fs.fs_type == FS_FAT16) == (formats[i].format == FM_FAT));
            for (int file = 0; file < files; file++) {
                char name[16];
                snprintf(name, sizeof(name), "%d", file);
                write_file(name, work, 1000 * file + 1);
            }
            write_file("playtime.ini", work, 1500);
            // The console was turned off and on
            __wrap_disk_initialize(0);
            CHECK(f_mount(&fs, "", 1) == FR_OK);
            replace_small_file(1500);

            for (size_t j = 0; j < sizeof(cart); j++) {
                cart[j] = (j * 31 + j / 512) ^ files;
            }
            ASAN_POISON_MEMORY_REGION(cart, sizeof(cart));
            write_file("place", cart, sizeof(cart));
            ASAN_UNPOISON_MEMORY_REGION(cart, sizeof(cart));
            read_file("place", sizeof(cart));
            CHECK(memcmp(bytes, cart, sizeof(cart)) == 0);
        }
    }
    return 0;
}
