// Counts the free clusters of cards of all types, and compares with what FatFs counts.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "menu/card_space.c"

#define SECTOR      (512)
#define CARD_SIZE   (80ull << 30)   // Only what is written takes memory
#define MB          (1ull << 20)

static uint8_t *card;
static LBA_t card_sectors;
static int reads, writes;
static bool broken;

DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_status (BYTE drive) { return 0; }
DSTATUS disk_initialize (BYTE drive) { return 0; }
DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == GET_SECTOR_COUNT) *(LBA_t *)buffer = card_sectors;
    if (command == GET_BLOCK_SIZE) *(DWORD *)buffer = 1;
    return RES_OK;
}
DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    assert(sector + count <= card_sectors);
    reads++;
    memcpy(buffer, card + sector * SECTOR, (size_t)count * SECTOR);
    return broken ? RES_ERROR : RES_OK;
}
DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    assert(sector + count <= card_sectors);
    writes++;
    memcpy(card + sector * SECTOR, buffer, (size_t)count * SECTOR);
    return RES_OK;
}

static FATFS volume;

void *fs_get_volume (void) {
    return &volume;
}

static void mount (void) {
    f_mount(NULL, "", 0);
    memset(&volume, 0, sizeof(volume));
    assert(f_mount(&volume, "", 1) == FR_OK);
    assert(buffer == NULL);
    card_space_start_again();
    is_low = false;
}

static void write_file (const char *path, uint32_t size) {
    static uint8_t data[1 << 20];
    FIL file;
    UINT written;
    assert(size <= sizeof(data) && f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    assert(f_write(&file, data, size, &written) == FR_OK && written == size && f_close(&file) == FR_OK);
}

/** What the menu finds. Returns the number of steps. */
static int find (uint64_t *free_size) {
    uint64_t total;
    int steps = 0;
    for (; card_space_get(free_size, &total) == CARD_SPACE_COUNTING; steps++) {
        int before = reads;
        card_space_poll();
        if (steps == 2) card_space_pause();     // It goes on where it was
        assert(buffer == NULL || reads - before <= 2);
    }
    return steps;
}

static uint64_t count_with_fatfs (void) {
    DWORD clusters;
    FATFS *found;
    volume.free_clst = 0xFFFFFFFF;
    assert(f_getfree("", &clusters, &found) == FR_OK);
    return (uint64_t)clusters * found->csize * SECTOR;
}

/** Writing a file finds room at once, because the next clusters are free. */
static void check_room (BYTE type) {
    if (type == FS_FAT16) {
        return;
    }
    assert(volume.last_clst >= 2 && !looks_for_room && buffer == NULL);
    for (uint32_t i = 0; i < 32; i++) {
        uint32_t cluster = volume.last_clst + i, entry = 0;
        if (type == FS_FAT32) {
            memcpy(&entry, &card[volume.fatbase * SECTOR + cluster * 4], sizeof(entry));
        } else {
            entry = card[volume.bitbase * SECTOR + (cluster - 2) / 8] >> ((cluster - 2) % 8) & 1;
        }
        assert(entry == 0);
    }
}

static void test_card (const char *name, BYTE format, uint64_t size, uint32_t cluster_size, BYTE type) {
    static uint8_t work[1 << 20];
    if (card) munmap(card, CARD_SIZE);
    card = mmap(NULL, CARD_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    assert(card != MAP_FAILED);
    madvise(card, CARD_SIZE, MADV_DONTDUMP);    // A crash dump would write the whole card
    card_sectors = size / SECTOR;
    MKFS_PARM options = { .fmt = format, .au_size = cluster_size };
    assert(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    f_mount(&volume, "", 1);
    assert(volume.fs_type == type);

    // Files with holes between them
    FIL file;
    char path[16];
    for (int i = 0; i < 60; i++) {
        sprintf(path, "%d", i);
        assert(f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
        assert(f_lseek(&file, (i * 37 % 11 + 1) * 40000) == FR_OK && f_close(&file) == FR_OK);
    }
    for (int i = 0; i < 60; i += 3) {
        sprintf(path, "%d", i);
        assert(f_unlink(path) == FR_OK);
    }

    // With the number on the card, if it has one, and without
    uint64_t found, right = count_with_fatfs();
    mount();
    volume.free_clst = right / cluster_size;
    find(&found);
    assert(found == right && card_space_take_low() == (right < 100 * MB) && !card_space_take_low());
    if (type == FS_FAT32) {
        // From the start, where the files are
        volume.last_clst = 2;
        card_space_start_again();
        while (card_space_poll() || looks_for_room || state == CARD_SPACE_COUNTING);
        check_room(type);
        // The end of the card is full, or nearly. The room is at the front.
        volume.last_clst = volume.n_fatent - 10;
        card_space_start_again();
        while (card_space_poll() || looks_for_room || state == CARD_SPACE_COUNTING);
        check_room(type);
        assert(longest_run.count >= ROOM_CLUSTERS && volume.last_clst < volume.n_fatent - ROOM_CLUSTERS);
    }
    mount();
    volume.free_clst = 0xFFFFFFFF;
    int steps = find(&found);
    assert(found == right);
    check_room(type);
    // Too low a number is counted again before anybody is told
    mount();
    volume.free_clst = 5;
    find(&found);
    assert(found == right && card_space_take_low() == (right < 100 * MB));

    // With too low a number, FatFs would stop writing although there is room
    for (int test = 0; test < 3; test++) {
        write_file("small", 3 * cluster_size);
        mount();
        volume.free_clst = test == 0 ? 5 : 0;
        if (test == 2) {
            card_space_poll();
            card_space_poll();
            assert(f_unlink("small") == FR_OK);
        }
        int before = writes;
        find(&found);
        assert(writes == before && volume.free_clst == 0xFFFFFFFF);
        for (int start = 0; start < 2; start++) {
            write_file("new", 1 * MB);
            assert(f_unlink("new") == FR_OK);
            mount();
            assert(volume.free_clst == 0xFFFFFFFF || volume.free_clst == count_with_fatfs() / cluster_size);
        }
        f_unlink("small");
    }

    // Nearly full
    mount();
    volume.free_clst = 0xFFFFFFFF;
    uint64_t left = right - 50 * MB;
    for (int i = 0; left > 0; i++) {
        uint64_t part = left < 4000 * MB ? left : 4000 * MB;
        sprintf(path, "large%d", i);
        assert(f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
        assert(f_lseek(&file, part) == FR_OK && f_tell(&file) == part && f_close(&file) == FR_OK);
        left -= part;
    }
    right = count_with_fatfs();
    assert(right < 51 * MB);
    mount();
    volume.free_clst = 0xFFFFFFFF;
    find(&found);
    assert(found == right && card_space_take_low() && !card_space_take_low());

    // A file written during the count costs another count at most, and never leaves a wrong number
    mount();
    volume.free_clst = right / cluster_size;
    card_space_poll();
    card_space_poll();
    write_file("during", 1 * MB);
    find(&found);
    write_file("after", 1 * MB);
    uint32_t number = volume.free_clst;
    right = count_with_fatfs();
    assert(number == 0xFFFFFFFF || number == right / cluster_size);
    mount();
    assert(volume.free_clst == 0xFFFFFFFF || volume.free_clst == right / cluster_size);

    // The card stops
    mount();
    volume.free_clst = 0xFFFFFFFF;
    card_space_poll();
    broken = true;
    find(&found);
    broken = false;
    assert(state == CARD_SPACE_FAILED && !card_space_take_low());
    printf("%s: %d steps, right\n", name, steps);
}

int main (void) {
    test_card("FAT16, 90 MB", FM_FAT, 90 * MB, 4096, FS_FAT16);
    test_card("FAT32, 3 GB", FM_FAT32, 3072 * MB, 4096, FS_FAT32);
    test_card("FAT32, 32 GB", FM_FAT32, 32768 * MB, 32768, FS_FAT32);
    test_card("exFAT, 64 GB", FM_EXFAT, 65536 * MB + 7 * SECTOR, 131072, FS_EXFAT);
    test_card("exFAT, 1 GB", FM_EXFAT, 1000 * MB, 4096, FS_EXFAT);
    return 0;
}
