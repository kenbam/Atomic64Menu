// Reads all over large files on cards with small clusters, while the card is busy now and then. Every part has to arrive,
// and no frame may read more than a small piece of the FAT.
#include <stdio.h>
#include <sys/mman.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#define SECTOR      (512)
#define CARD_SIZE   (5ull << 30)    // Only what is written takes memory

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #x, situation); exit(1); } } while (0)

static char situation[128];

#define FLASHCART_UTILS_H__
#define BACKGROUND_LOAD_H__
#define CachedAddr(p) (p)
static uint8_t cartridge[6 << 20] __attribute__((aligned(16)));
#define PhysicalAddr(p) ((uint8_t *)(p) >= cartridge && (uint8_t *)(p) < cartridge + sizeof(cartridge) ? 0x10000000u : 0u)
static int lines_copied, card_commands, fat_reads;
static FATFS fs;

// The time that the console needed for a sector of the FAT that was in cartridge memory, and nothing for the rest
#define SECTOR_US           (700)
static uint32_t now_us;
#define TICKS_READ()        (now_us)
#define TICKS_SINCE(t)      (now_us - (t))
#define TICKS_FROM_US(us)   (us)

static void pi_dma_read_data (void *src, void *dst, size_t length) { lines_copied++; memcpy(dst, src, length); }
static void pi_dma_read_data_start (void *src, void *dst, size_t length) { pi_dma_read_data(src, dst, length); }
static void background_load_forget_all (void) {}
static void background_load_card_written (LBA_t sector, UINT count) {}
static bool is_memory_expanded (void) { return true; }

#include "flashcart/sector_cache.c"
#undef FLASHCART_UTILS_H__
#define pi_dma_read_data utils_read_data
#define pi_dma_read_data_start utils_read_data_start
#include "flashcart/cart_memory.c"
#include "flashcart/flashcart_utils.c"

/* The card */

static uint8_t *card;

DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_status (BYTE drive) { return 0; }
DSTATUS __real_disk_initialize (BYTE drive) { return 0; }

DRESULT __real_disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == GET_SECTOR_COUNT) {
        *(LBA_t *)buffer = CARD_SIZE / SECTOR;
    } else if (command == GET_BLOCK_SIZE) {
        *(DWORD *)buffer = 1;
    }
    return RES_OK;
}

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    card_commands++;
    memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    memcpy(card + sector * SECTOR, buffer, count * SECTOR);
    return RES_OK;
}

DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    fat_reads += sector >= fs.fatbase && sector < fs.fatbase + fs.fsize;
    now_us += SECTOR_US;
    return __wrap_disk_read(drive, buffer, sector, count);
}

DSTATUS disk_initialize (BYTE drive) { return __wrap_disk_initialize(drive); }
DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_write(drive, buffer, sector, count); }
DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) { return __wrap_disk_ioctl(drive, command, buffer); }

/* The background read. It is not free in some frames. */

static int busy_frames;
static bool available = true;

static bool background_read_is_free (void) {
    return busy_frames == 0 || busy_frames-- == 0;
}

bool background_read_is_available (void) { return available; }

bool background_read_copy (background_read_t *read, uint32_t sector, uint32_t skip, uint32_t size, void *out) {
    background_read_cancel(read);
    if (!background_read_is_free()) {
        return false;
    }
    memcpy(out, card + (uint64_t)sector * SECTOR + skip, size);
    read->state = BACKGROUND_READ_RUNNING;
    return true;
}

background_read_state_t background_read_poll (background_read_t *read) {
    if (read->state == BACKGROUND_READ_RUNNING) {
        read->state = BACKGROUND_READ_DONE;
    }
    return read->state;
}

void background_read_cancel (background_read_t *read) { read->state = BACKGROUND_READ_IDLE; }
void background_read_make_way (void) {}

char *strip_fs_prefix (char *path) { return strchr(path, ':') + 1; }

#include "flashcart/file_seek.c"
#include "flashcart/async_file.c"
#include "menu/pack_ahead.c"

/* The tests */

#define PART    (128 * 1024)

static uint8_t work[128 * 1024];
static uint8_t part[PART] __attribute__((aligned(16)));

/** Each sector of the file begins with its number, as far as the test looks at it. */
static void write_numbers (FIL *file, uint32_t offset, uint32_t size) {
    UINT done;
    for (uint32_t at = offset - offset % SECTOR; at < offset + size; at += SECTOR) {
        uint32_t data[SECTOR / 4];
        for (int i = 0; i < SECTOR / 4; i++) {
            data[i] = at + i * 4;
        }
        CHECK(f_lseek(file, at) == FR_OK && f_write(file, data, SECTOR, &done) == FR_OK && done == SECTOR);
    }
}

static int longest_fat, longest_lines, longest_commands, frames;
static uint32_t started_at, longest_us;

/** What one call may cost counts, because the menu stands still for so long. */
static void start_count (void) {
    fat_reads = lines_copied = card_commands = 0;
    started_at = now_us;
}

static void end_count (void) {
    longest_us = MAX(longest_us, now_us - started_at);
    longest_fat = MAX(longest_fat, fat_reads);
    longest_lines = MAX(longest_lines, lines_copied);
    longest_commands = MAX(longest_commands, card_commands);
}

static void read_part (async_file_t *async, uint32_t offset, uint32_t size, int busy) {
    snprintf(situation + strlen(situation), 40, " at %u", offset);
    memset(part, 0xDD, sizeof(part));
    busy_frames = busy;
    start_count();
    bool started = async_file_read(async, offset, part, size);
    end_count();
    int left = 400;
    for (;; left--) {
        CHECK(left > 0);
        frames++;
        start_count();
        if (!started) {
            started = async_file_read(async, offset, part, size);
        } else {
            background_read_state_t state = async_file_poll(async);
            CHECK(state != BACKGROUND_READ_FAILED);
            if (state == BACKGROUND_READ_DONE) {
                break;
            }
        }
        end_count();
    }
    for (uint32_t i = 0; i < size; i += 4) {
        CHECK(*(uint32_t *)(part + i) == offset + i);
    }
}

/** Makes a file by moving its end, without writing what is in it. With `other`, its clusters are not in a row. */
static void make_file (FIL *file, const char *path, uint32_t size, FIL *other) {
    CHECK(f_open(file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    for (uint32_t at = 0; other && at < size; at += size / 97) {
        CHECK(f_lseek(file, at) == FR_OK && f_lseek(other, f_size(other) + 1) == FR_OK);
        CHECK(f_lseek(other, f_size(other) + fs.csize * SECTOR) == FR_OK);
    }
    CHECK(f_lseek(file, size) == FR_OK && f_tell(file) == size);
}

#define PLACES_READ (40)

static void test_card (int type, int cluster, uint32_t size, bool in_pieces) {
    char name[64];
    snprintf(name, sizeof(name), "%s, clusters of %d KB%s", type == FM_EXFAT ? "exFAT" : "FAT32", cluster / 1024, in_pieces ? ", in pieces" : "");
    snprintf(situation, sizeof(situation), "%s", name);
    __wrap_disk_initialize(0);
    MKFS_PARM format = { .fmt = type, .au_size = cluster };
    CHECK(f_mkfs("", &format, work, sizeof(work)) == FR_OK);
    CHECK(f_mount(&fs, "", 1) == FR_OK && fs.csize * SECTOR == cluster);
    FIL file, other;
    CHECK(f_open(&other, "/other", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    make_file(&file, "/large", size, in_pieces ? &other : NULL);

    // The first ones are the worst jumps, the others anywhere.
    uint32_t places[PLACES_READ] = { 4096, size - PART, size / 2, size / 2 + PART, size - 3 * PART };
    srand(cluster);
    for (int i = 0; i < PLACES_READ; i++) {
        places[i] = i < 5 ? places[i] : (uint32_t)rand() % (size / SECTOR - PART / SECTOR) * SECTOR;
        write_numbers(&file, places[i], PART);
    }
    CHECK(f_close(&file) == FR_OK);

    async_file_t async;
    async_file_open(&async, NULL, "sd:/large");
    CHECK(async.has_fil);
    for (int busy = 0; busy < 6; busy++) {
        longest_fat = longest_lines = longest_commands = frames = 0;
        for (int i = 0; i < PLACES_READ; i++) {
            snprintf(situation, sizeof(situation), "%s, busy for %d frames", name, busy);
            read_part(&async, places[i], PART, busy);
            // Another file changes the FAT, and the places are found again.
            if (busy == 5 && i % 8 == 0) {
                CHECK(f_lseek(&other, f_size(&other) + cluster) == FR_OK && f_sync(&other) == FR_OK);
            }
        }
        if (busy == 0 || busy == 4) {
            printf("%s, busy for %d frames: %d FAT sectors, %d lines and %d commands in a call, %d frames for %d parts\n", name, busy,
                longest_fat, longest_lines, longest_commands, frames, PLACES_READ);
        }
        // Two steps, and the clusters of the part itself.
        CHECK(longest_fat <= 2 * 17 + 2);
    }

    // A file with the same size and the same start, but other clusters behind it.
    CHECK(f_close(&async.fil) == FR_OK && f_unlink("/large") == FR_OK);
    make_file(&file, "/large", size, &other);
    for (int i = 0; i < PLACES_READ; i++) {
        write_numbers(&file, places[i], PART);
    }
    CHECK(f_close(&file) == FR_OK && f_close(&other) == FR_OK);
    async_file_open(&async, NULL, "sd:/large");
    for (int i = 0; i < PLACES_READ; i++) {
        snprintf(situation, sizeof(situation), "%s, another file", name);
        read_part(&async, places[i], PART, 0);
    }
    f_close(&async.fil);
    f_mount(NULL, "", 0);
    memset(card, 0, 64 << 20);
}

static void go_to (FIL *file, FSIZE_t offset) {
    file_seek_t state;
    while ((state = file_seek(file, offset)) == FILE_SEEK_GOES_ON) {}
    CHECK(state == FILE_SEEK_DONE);
}

/** The file goes on by itself between two jumps. A change on that part of the way counts too. */
static void test_read_between (void) {
    snprintf(situation, sizeof(situation), "read between two jumps");
    const uint32_t cluster = 4096, size = 160 << 20;     // 640 clusters between two places
    __wrap_disk_initialize(0);
    MKFS_PARM format = { .fmt = FM_FAT32, .au_size = cluster };
    CHECK(f_mkfs("", &format, work, sizeof(work)) == FR_OK && f_mount(&fs, "", 1) == FR_OK);
    for (int reads = 0; reads < 2; reads++) {
        FIL file;
        make_file(&file, "/large", size, NULL);
        CHECK(f_close(&file) == FR_OK && f_open(&file, "/large", FA_READ) == FR_OK);
        file_seek_forget_all();
        go_to(&file, 10 * cluster);
        for (uint32_t i = 0; reads && i < 600; i++) {
            UINT done;
            CHECK(f_read(&file, part, cluster, &done) == FR_OK && done == cluster);
        }
        go_to(&file, 700 * cluster);
        CHECK(files[0].count > 1);
        LBA_t changed = fs.fatbase + ((file.obj.sclust + 300) / (SECTOR / 4));
        LBA_t behind = fs.fatbase + ((file.obj.sclust + 3000) / (SECTOR / 4));
        uint32_t losses_before = file_seek_get_losses();
        if (!reads) {
            CHECK(disk_write(0, card + (behind * SECTOR), behind, 1) == RES_OK && file_seek_get_losses() == losses_before);
        }
        CHECK(disk_write(0, card + (changed * SECTOR), changed, 1) == RES_OK && file_seek_get_losses() == losses_before + 1);
        CHECK(files[0].fs == NULL);
        CHECK(f_close(&file) == FR_OK && f_unlink("/large") == FR_OK);
    }
    f_mount(NULL, "", 0);
    memset(card, 0, 64 << 20);
}

/** Every 8 clusters, the file goes on in another part of the FAT. On a real card, the boxes were in many pieces and stopped the menu for 60 ms. */
static void test_scattered (void) {
    snprintf(situation, sizeof(situation), "scattered");
    const uint32_t cluster = 32768, size = 160 << 20, count = size / cluster;
    __wrap_disk_initialize(0);
    MKFS_PARM format = { .fmt = FM_FAT32, .au_size = cluster };
    CHECK(f_mkfs("", &format, work, sizeof(work)) == FR_OK && f_mount(&fs, "", 1) == FR_OK);
    FIL file;
    CHECK(f_mkdir("/menu") == FR_OK);
    make_file(&file, "/menu/boxes.pack", size, NULL);
    uint32_t first = file.obj.sclust;
    CHECK(f_close(&file) == FR_OK);
    uint32_t *fat = (uint32_t *)(card + (uint64_t)fs.fatbase * SECTOR);
    for (uint32_t i = 0; i < count; i++) {
        CHECK(fat[first + i] == (i == count - 1 ? 0x0FFFFFFF : first + i + 1));
    }
    #define PLACE(i) (first + ((i) / 16 * 8) + ((i) / 8 % 2) * (count / 2) + ((i) % 8))
    for (uint32_t i = 0; i < count; i++) {
        fat[PLACE(i)] = i == count - 1 ? 0x0FFFFFFF : PLACE(i + 1);
    }
    CHECK(f_mount(&fs, "", 1) == FR_OK && f_open(&file, "/menu/boxes.pack", FA_READ | FA_WRITE) == FR_OK);
    uint32_t places[] = { size - PART, 4096, size / 2, size - 3 * PART };
    for (int i = 0; i < 4; i++) {
        write_numbers(&file, places[i], PART);
    }
    CHECK(f_close(&file) == FR_OK);

    async_file_t async;
    async_file_open(&async, NULL, "sd:/menu/boxes.pack");
    longest_us = frames = 0;
    read_part(&async, places[0], PART, 0);
    CHECK(frames > 20);
    for (int i = 1; i < 4; i++) {
        read_part(&async, places[i], PART, 0);
    }
    printf("Scattered: %u us in a call, %d frames\n", longest_us, frames);
    // A look at the time comes after some clusters, and then the clusters of the part itself, which is not in one piece.
    CHECK(longest_us <= STEP_US + (LOOK_CLUSTERS + 16) * SECTOR_US);
    f_close(&async.fil);

    // While the menu is idle, it finds the places for all jumps. A change in their part of the FAT makes it start again.
    for (int time = 0; time < 2; time++) {
        LBA_t changed = fs.fatbase + (PLACE(count / 2) / (SECTOR / 4));
        CHECK(disk_write(0, card + (changed * SECTOR), changed, 1) == RES_OK);
        int polls = 0;
        do {
            CHECK(++polls < 1000);
            start_count();
            pack_ahead_poll("sd:/");
            CHECK(now_us - started_at <= STEP_US + (LOOK_CLUSTERS * SECTOR_US) + 1000);
        } while (next < PACK_COUNT);
        CHECK(polls > 20 && !is_open);
        start_count();
        pack_ahead_poll("sd:/");
        CHECK(now_us == started_at);
        // Settings and play time are written all the time, somewhere else.
        FIL other;
        uint32_t losses_before = file_seek_get_losses();
        fs.last_clst = first + (4 * count);
        CHECK(f_open(&other, "/settings", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK && f_lseek(&other, cluster) == FR_OK && f_close(&other) == FR_OK);
        CHECK(other.obj.sclust == 0 || other.obj.sclust > first + (4 * count));
        CHECK(file_seek_get_losses() == losses_before);
        async_file_open(&async, NULL, "sd:/menu/boxes.pack");
        for (int i = 0; i < 4; i++) {
            frames = 0;
            snprintf(situation, sizeof(situation), "after the packs, time %d", time);
            read_part(&async, places[i], PART, 0);
            CHECK(frames <= 5);
        }
        f_close(&async.fil);
    }
    f_mount(NULL, "", 0);
    memset(card, 0, 64 << 20);
}

int main (void) {
    card = mmap(NULL, CARD_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    CHECK(card != MAP_FAILED);
    cart_memory_release();
    CHECK(sizeof(cartridge) >= SECTOR_CACHE_CART_MEMORY_SIZE);
    sector_cache_use_cart_memory(cartridge);
    int clusters[] = { 2048, 4096, 32768 };
    for (int i = 0; i < 6; i++) {
        for (int type = 0; type < 2; type++) {
            test_card(type ? FM_EXFAT : FM_FAT32, clusters[i / 2], 160 << 20, i % 2);
        }
    }
    test_scattered();
    test_read_between();
}
