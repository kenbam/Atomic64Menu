// Counts the free clusters of cards of all types, and compares with what FatFs counts.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include <time.h>
static time_t now = 1800000000;
#define time(unused) now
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

file_state_t file_load (const char *path, size_t max_size, char **text, size_t *size) {
    FIL file;
    UINT done;
    *text = NULL;
    *size = 0;
    if (f_open(&file, path + 4, FA_READ) != FR_OK) return FILE_MISSING;
    *size = f_size(&file);
    if (*size <= max_size) {
        *text = malloc(*size + 1);
        assert(f_read(&file, *text, *size, &done) == FR_OK && done == *size);
    }
    f_close(&file);
    return FILE_FOUND;
}

bool file_save (const char *path, const void *data, size_t length) {
    FIL file;
    UINT written;
    if (f_open(&file, path + 4, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    bool ok = f_write(&file, data, length, &written) == FR_OK && written == length;
    return f_close(&file) == FR_OK && ok;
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

/** Writing a file finds room at once, because the clusters after the last one are free. */
static void check_room (BYTE type) {
    if (type == FS_FAT16) {
        return;
    }
    assert(volume.last_clst >= 2 && !looks_for_room && buffer == NULL);
    for (uint32_t i = 1; i <= 32; i++) {
        uint32_t cluster = volume.last_clst + i, entry = 0;
        if (type == FS_FAT32) {
            memcpy(&entry, &card[volume.fatbase * SECTOR + cluster * 4], sizeof(entry));
        } else {
            entry = card[volume.bitbase * SECTOR + (cluster - 2) / 8] >> ((cluster - 2) % 8) & 1;
        }
        assert(entry == 0);
    }
}

/** Until there is nothing left to do. Returns the number of reads. */
static int finish (void) {
    int before = reads;
    for (int i = 0; card_space_is_looking(); i++) {
        card_space_poll();
        if (i % 3 == 2) card_space_pause();
    }
    return reads - before;
}

/** The number is right and there is room for a list, with and without a record, and also with a number that is too high. */
static void test_number_and_room (uint32_t cluster_size, bool has_record, uint32_t wrong) {
    uint64_t found, total;
    uint32_t clusters = count_with_fatfs() / cluster_size;
    wrong = MIN(wrong, volume.n_fatent - 2 - clusters);
    volume.free_clst = clusters + wrong;
    assert(f_mkdir("menu") == FR_OK && f_mkdir("menu/cache") == FR_OK);
    uint32_t says = volume.free_clst;
    int count = 0;
    if (has_record) {
        mount();
        volume.free_clst = says;
        count = finish();
        says = volume.free_clst;
    }
    // From the start, where the files are, and from the end, where the card is full. Then the room is at the front.
    for (int from_end = 0; from_end < 2; from_end++) {
        mount();
        volume.free_clst = says;
        volume.last_clst = from_end ? volume.n_fatent - 10 : 2;
        int steps = finish();
        assert(!has_record || steps < count);
        check_room(FS_FAT32);
        assert(longest_run.count >= ROOM_CLUSTERS && volume.last_clst < volume.n_fatent - ROOM_CLUSTERS);
        assert(card_space_get(&found, &total) == CARD_SPACE_KNOWN);
        assert(found == (uint64_t)(says - wrong) * cluster_size || !has_record);

        // The menu writes its list under a new name, and the old one goes
        write_file("menu/list.new", 700 * 1024);
        f_unlink("menu/list");
        assert(f_rename("menu/list.new", "menu/list") == FR_OK);
        says = volume.free_clst;
        assert(count_with_fatfs() / cluster_size == says - wrong);

        // The next start has the right number without a count
        mount();
        volume.free_clst = says;
        card_space_poll();
        assert(card_space_get(&found, &total) == CARD_SPACE_KNOWN && found == (uint64_t)(says - wrong) * cluster_size);
        finish();
        assert(volume.free_clst == says);
    }

    // The menu writes its list while this looks for room, and while it counts
    for (int counts = 0; counts < 2; counts++) {
        mount();
        volume.free_clst = says;
        volume.last_clst = 2;
        if (counts) assert(f_unlink("menu/cache/card_space") == FR_OK);
        card_space_poll();
        card_space_poll();
        write_file("menu/list", 700 * 1024);
        finish();
        says = volume.free_clst;
        uint64_t right = count_with_fatfs();
        mount();
        volume.free_clst = says;
        card_space_poll();
        assert(card_space_get(&found, &total) == CARD_SPACE_KNOWN);
        assert(found <= right && right - found <= 1 * MB + 2 * cluster_size && (counts || found == right));
        says = right / cluster_size + wrong;
    }
    // No room for a whole list in one piece. Then the longest piece has to do.
    uint32_t *fat = (uint32_t *)&card[volume.fatbase * SECTOR];
    uint32_t *before = malloc(volume.n_fatent * 4);
    memcpy(before, fat, volume.n_fatent * 4);
    for (uint32_t i = 50; i < volume.n_fatent; i += 100) if (!fat[i]) fat[i] = 0x0FFFFFFF;
    mount();
    volume.free_clst = says;
    volume.last_clst = volume.n_fatent / 2;
    card_space_poll();
    assert(state == CARD_SPACE_KNOWN);
    finish();
    assert(longest_run.count == 99);
    check_room(FS_FAT32);
    memcpy(fat, before, volume.n_fatent * 4);
    free(before);

    // The card stops during the search and answers again. The number stays.
    mount();
    volume.free_clst = says;
    volume.last_clst = 2;
    card_space_poll();
    broken = true;
    card_space_poll();
    broken = false;
    assert(state == CARD_SPACE_KNOWN && !card_space_is_looking() && buffer == NULL);
    mount();
    volume.free_clst = says;
    finish();
    check_room(FS_FAT32);
    mount();
    assert(f_unlink("menu/list") == FR_OK && f_unlink("menu/cache/card_space") == FR_OK && f_unlink("menu/cache") == FR_OK && f_unlink("menu") == FR_OK);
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
        test_number_and_room(cluster_size, true, 0);
        test_number_and_room(cluster_size, true, 3000);
        test_number_and_room(cluster_size, false, 0);
        test_number_and_room(cluster_size, false, 3000);
        right = count_with_fatfs();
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

    // The number on the card is far too high, as after an incomplete copy
    if (type == FS_FAT32) {
        assert(f_mkdir("menu") == FR_OK && f_mkdir("menu/cache") == FR_OK);
        right = count_with_fatfs();
        uint32_t clusters = right / cluster_size, wrong = (volume.n_fatent - 2 - clusters) / 2;     // More than the card has would be ignored
        for (int start = 0; start < 9; start++) {
            mount();
            volume.free_clst = clusters + wrong;
            if (start == 3) write_file("more", 1 * MB);                     // Follows without a count
            if (start == 4) now += RECORD_DAYS * 24 * 60 * 60;              // Counts after a week
            if (start == 5) for (int i = 0; i < 65; i++) { sprintf(path, "copy%d", i); write_file(path, 1 * MB); }
            if (start == 7) now -= 24 * 60 * 60;                            // The clock was set back
            if (start == 8) assert(f_unlink("menu/cache/card_space") == FR_OK);
            uint32_t says = volume.free_clst;
            int steps = find(&found);
            assert((steps > 1) == (start == 0 || start == 4 || start == 5 || start == 7 || start == 8));
            assert(found == (uint64_t)(says - wrong) * cluster_size);
            write_file("sync", 1);
            assert(f_unlink("sync") == FR_OK);
            clusters = volume.free_clst - wrong;
            assert(count_with_fatfs() / cluster_size == clusters);
            volume.free_clst = clusters + wrong;
        }
        volume.free_clst = clusters;
        for (int i = 0; i < 65; i++) { sprintf(path, "copy%d", i); assert(f_unlink(path) == FR_OK); }
        assert(f_unlink("more") == FR_OK && f_unlink("menu/cache/card_space") == FR_OK && f_unlink("menu/cache") == FR_OK && f_unlink("menu") == FR_OK);
        right = count_with_fatfs();
    }

    // A file written at the end of a count doesn't make the next starts count, also if the number is wrong
    if (type == FS_FAT32) {
        assert(f_mkdir("menu") == FR_OK && f_mkdir("menu/cache") == FR_OK);
        for (uint32_t wrong = 0; wrong <= 2000; wrong += 2000) {
            uint32_t clusters = count_with_fatfs() / cluster_size;
            wrong = wrong ? MIN(wrong, volume.n_fatent - 2 - clusters) : 0;
            mount();
            volume.free_clst = clusters + wrong;
            f_unlink("menu/cache/card_space");
            do card_space_poll(); while (next_cluster < volume.n_fatent - STEP_SECTORS * SECTOR / 4);
            assert(state == CARD_SPACE_COUNTING && next_cluster > 0);
            write_file("late", 1 * MB);
            find(&found);
            assert(volume.free_clst <= volume.n_fatent - 2);
            for (int start = 0; start < 2; start++) {
                uint32_t says = volume.free_clst;
                mount();
                volume.free_clst = says;
                assert(find(&found) == 1);
                uint64_t shown = found;
                right = count_with_fatfs();
                assert(shown <= right && right - shown <= 1 * MB + 2 * cluster_size);
                volume.free_clst = says;
            }
            volume.free_clst = right / cluster_size;
            assert(f_unlink("late") == FR_OK);
            if (wrong) break;
        }
        assert(f_unlink("menu/cache/card_space") == FR_OK && f_unlink("menu/cache") == FR_OK && f_unlink("menu") == FR_OK);
        right = count_with_fatfs();
    }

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
