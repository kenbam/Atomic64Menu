// Reads files with FatFs itself from a card in memory, and compares every byte and the number of commands.
#include <stdio.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "flashcart/cart_memory.c"
#include "flashcart/flashcart_utils.c"

#define SECTOR          (512)
#define CARD_SECTORS    (48000)
#define CLUSTER_SECTORS (8)
#define CLUSTER         (CLUSTER_SECTORS * SECTOR)
#define FILE_SIZE       (700 * 1024 + 300)

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static uint8_t card[CARD_SECTORS * SECTOR];
static uint8_t cartridge[1024 * 1024];
static uint8_t contents[2][FILE_SIZE];
static int commands;
static UINT largest;
static LBA_t bad_sector;

char *strip_fs_prefix (char *path) { return path; }
DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_initialize (BYTE drive) { return 0; }
DSTATUS disk_status (BYTE drive) { return 0; }
DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) { return RES_OK; }

DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(sector + count <= CARD_SECTORS);
    if (bad_sector && sector <= bad_sector && bad_sector < sector + count) {
        return RES_ERROR;
    }
    if (buffer >= cartridge && buffer < cartridge + sizeof(cartridge)) {
        commands++;
        largest = MAX(largest, count);
    }
    memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    memcpy(card + sector * SECTOR, buffer, count * SECTOR);
    return RES_OK;
}

static void format_card (void) {
    static const uint8_t boot[] = {
        0xEB, 0x3C, 0x90, 'M', 'S', 'D', 'O', 'S', '5', '.', '0',
        0x00, 0x02, CLUSTER_SECTORS, 0x01, 0x00, 0x02, 0x00, 0x02,
        CARD_SECTORS & 0xFF, CARD_SECTORS >> 8, 0xF8, 0x20, 0x00,
    };
    memcpy(card, boot, sizeof(boot));
    memcpy(card + 0x36, "FAT16   ", 8);
    card[510] = 0x55;
    card[511] = 0xAA;
    for (int fat = 0; fat < 2; fat++) {
        memcpy(card + (1 + fat * 32) * SECTOR, "\xF8\xFF\xFF\xFF", 4);
    }
}

// Two files written in turns end up in pieces of `piece` clusters.
static void write_files (const char *a, const char *b, UINT piece) {
    FIL files[2];
    CHECK(f_open(&files[0], a, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    CHECK(f_open(&files[1], b, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    for (UINT done = 0; done < FILE_SIZE; done += piece * CLUSTER) {
        for (int i = 0; i < 2; i++) {
            UINT bw, size = MIN(piece * CLUSTER, FILE_SIZE - done);
            CHECK(f_write(&files[i], contents[i] + done, size, &bw) == FR_OK && bw == size);
        }
    }
    CHECK(f_close(&files[0]) == FR_OK && f_close(&files[1]) == FR_OK);
}

static void check_file (const char *path, const uint8_t *expected, UINT offset, UINT chunk) {
    FIL fil;
    CHECK(f_open(&fil, path, FA_READ) == FR_OK);
    fatfs_fix_file_size(&fil);
    UINT size = f_size(&fil) - offset;
    CHECK(f_lseek(&fil, offset) == FR_OK);
    memset(cartridge, 0xEE, sizeof(cartridge));
    commands = 0;
    largest = 0;
    UINT total = 0, br;
    do {
        CHECK(fatfs_read_to_cart(&fil, cartridge + total, chunk, &br) == FR_OK);
        total += br;
        CHECK(f_tell(&fil) == offset + total);
    } while (br == chunk);
    CHECK(total == size);
    CHECK(memcmp(cartridge, expected + offset, FILE_SIZE - offset) == 0);
    CHECK(cartridge[total] == 0xEE);
    CHECK(largest <= 256);
    CHECK(f_close(&fil) == FR_OK);
}

int main (void) {
    static FATFS fs;
    for (int i = 0; i < FILE_SIZE; i++) {
        contents[0][i] = rand();
        contents[1][i] = rand();
    }
    format_card();
    CHECK(f_mount(&fs, "", 1) == FR_OK);

    // A suspended game may wait there
    FIL waiting;
    UINT got = 1;
    write_files("a.bin", "b.bin", 1);
    CHECK(f_open(&waiting, "a.bin", FA_READ) == FR_OK);
    commands = 0;
    CHECK(fatfs_read_to_cart(&waiting, (void *) (uintptr_t) (STATE_CART_ADDRESS - SECTOR), CLUSTER, &got) == FR_DENIED);
    CHECK(got == 0 && commands == 0);
    CHECK(f_close(&waiting) == FR_OK);
    cart_memory_release();

    for (UINT piece = 1; piece <= 256; piece = piece * 3 + 1) {
        write_files("a.bin", "b.bin", piece);
        for (UINT offset = 0; offset <= 3 * CLUSTER; offset += SECTOR) {
            check_file("a.bin", contents[0], offset, 128 * 1024);
            check_file("b.bin", contents[1], offset, 1024 * 1024 - 4 * CLUSTER);
        }
        check_file("a.bin", contents[0], 0, 5 * SECTOR);
        CHECK(f_unlink("a.bin") == FR_OK && f_unlink("b.bin") == FR_OK);
    }

    // In one piece it takes a command per 128 KB, and one for the last part of a cluster.
    write_files("a.bin", "b.bin", 256);
    check_file("a.bin", contents[0], 0, 128 * 1024);
    CHECK(commands <= 7);

    // A read error is reported.
    FIL fil;
    UINT br;
    CHECK(f_open(&fil, "a.bin", FA_READ) == FR_OK);
    LBA_t first;
    CHECK(cluster_sector(&fil, 40 * CLUSTER, &first) == FR_OK && f_lseek(&fil, 0) == FR_OK);
    bad_sector = first + 3;
    CHECK(fatfs_read_to_cart(&fil, cartridge, FILE_SIZE, &br) == FR_DISK_ERR);
    CHECK(br <= 40 * CLUSTER);
    return 0;
}
