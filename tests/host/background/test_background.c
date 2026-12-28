// Background reads with FatFs, the sector cache, and a simulated SC64 that is slow, fails, and loses its card.
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "flashcart/async_file.c"
#include "flashcart/background_load.c"
#include "flashcart/cart_memory.c"
#define TICKS_READ()        (0u)
#define TICKS_SINCE(start)  ((void)(start), 0u)
#define TICKS_FROM_US(us)   (us)
#include "flashcart/file_seek.c"
#undef FILES
#undef STEP_SIZE
#include "flashcart/background_read.c"
#undef SECTOR_SIZE
#include "flashcart/flashcart_utils.c"
#include "flashcart/rom_preload.c"
#include "flashcart/sc64/sc64_ll.c"
#include "flashcart/sector_cache.c"

#define SECTOR          (512)
#define CARD_SECTORS    (48000)
#define CLUSTER_SECTORS (8)
#define CLUSTER         (CLUSTER_SECTORS * SECTOR)
#define FILE_SIZE       (5 * 1024 * 1024 + 300)
#define PACK_SIZE       (900 * 1024 + 100)

#define CARTRIDGE       (0x10000000)
#define CARTRIDGE_SIZE  (64 * 1024 * 1024)

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)

static uint8_t card[CARD_SECTORS * SECTOR];
static bool card_present = true;
static int fail_every = 0;
static int fail_write_every = 0;
static int foreground_reads = 0;
static int background_reads = 0;
static uint32_t sectors_to_cartridge = 0;
static uint32_t reset_time = 0;

// The command that runs, and the DMA that runs. Their data arrives at the end.
static struct { int left; bool fail; uint32_t address, sector, size; } command;
static struct { int left; uint8_t *ram; uint32_t pi; size_t size; } dma;
static uint32_t data[2], sector_register;
static bool command_failed;
static bool swap_bytes = false;
static bool launching = false;
static bool launch_swaps = false;   // As libcart does it

static uint8_t *cartridge (uint32_t address, size_t size) {
    CHECK(address >= CARTRIDGE + (launching ? 0 : 4 * 1024 * 1024) && address + size <= CARTRIDGE + 0x3800000);
    return (uint8_t *)(uintptr_t)address;
}

static void pass_time (void) {
    if (command.left > 0 && --command.left == 0) {
        command_failed = command.fail || !card_present;
        if (!command_failed) {
            uint8_t *out = cartridge(command.address, command.size);
            for (uint32_t i = 0; i < command.size; i++) {
                out[i] = card[command.sector * SECTOR + (i ^ (swap_bytes ? 1 : 0))];
            }
        }
    }
    if (dma.left > 0 && --dma.left == 0) {
        memcpy(dma.ram, cartridge(dma.pi, dma.size), dma.size);
    }
}

uint32_t exception_reset_time (void) { return reset_time; }

int dma_busy (void) {
    pass_time();
    return dma.left > 0;
}

void dma_wait (void) {
    while (dma.left > 0) {
        pass_time();
    }
}

void dma_read_raw_async (void *ram, uint32_t pi, size_t size) {
    dma_wait();
    memset(ram, 0xDD, size);
    dma.ram = ram;
    dma.pi = pi;
    dma.size = size;
    dma.left = 1 + rand() % 5;
}

void dma_read_async (void *ram, uint32_t pi, size_t size) { dma_read_raw_async(ram, pi, size); }
void dma_write_raw_async (void *ram, uint32_t pi, size_t size) { CHECK(false); }

uint32_t io_read (uint32_t address) {
    CHECK(dma.left == 0);       // It would wait
    pass_time();
    switch (address - SC64_REGS_BASE) {
        case 0:
            return (command.left > 0 ? SC64_SR_CPU_BUSY : 0) | (command_failed ? SC64_SR_CMD_ERROR : 0);
        case 4:
        case 8:
            return data[(address - SC64_REGS_BASE) / 4 - 1];
    }
    CHECK(false);
}

void io_write (uint32_t address, uint32_t value) {
    CHECK(dma.left == 0 && command.left == 0);  // It would wait, or be ignored
    address -= SC64_REGS_BASE;
    if (address == 4 || address == 8) {
        data[address / 4 - 1] = value;
        return;
    }
    CHECK(address == 0);
    command_failed = false;
    if (value == 'I') {
        sector_register = data[0];
        return;
    }
    if (value == 'i') {
        CHECK(data[1] == 4 || data[1] == 5);
        command_failed = !card_present;
        swap_bytes = card_present && data[1] == 4;
        return;
    }
    CHECK(value == 's' && data[1] >= 1 && data[1] <= 256 && sector_register + data[1] <= CARD_SECTORS);
    background_reads++;
    command.address = data[0];
    command.sector = sector_register;
    command.size = data[1] * SECTOR;
    command.fail = fail_every && rand() % fail_every == 0;
    command.left = 1 + rand() % 30;
    memset(cartridge(command.address, command.size), 0xDB, command.size);
}

DSTATUS __real_disk_initialize (BYTE drive) {
    CHECK(command.left == 0 && dma.left == 0 && !swap_bytes);
    return card_present ? 0 : STA_NOINIT;
}

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(command.left == 0 && dma.left == 0 && !swap_bytes);
    CHECK(sector + count <= CARD_SECTORS + 128);
    foreground_reads++;
    command_failed = !card_present;
    if (!card_present || sector + count > CARD_SECTORS) {
        return RES_ERROR;
    }
    sectors_to_cartridge += PhysicalAddr(buffer) ? count : 0;
    if (launch_swaps && PhysicalAddr(buffer)) {
        swab(card + sector * SECTOR, buffer, count * SECTOR);
    } else {
        memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    }
    return RES_OK;
}

DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(command.left == 0 && dma.left == 0 && !swap_bytes);
    if (!card_present) {
        return RES_ERROR;
    }
    bool fail = fail_write_every && rand() % fail_write_every == 0;
    memcpy(card + sector * SECTOR, buffer, (fail ? rand() % count : count) * SECTOR);
    return fail ? RES_ERROR : RES_OK;
}

DRESULT __real_disk_ioctl (BYTE drive, BYTE command, void *buffer) { return RES_OK; }
DWORD get_fattime (void) { return 0x5A210000; }
char *strip_fs_prefix (char *path) { return path + 4; }
DSTATUS disk_status (BYTE drive) { return 0; }
DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) { return __wrap_disk_ioctl(drive, command, buffer); }
DSTATUS disk_initialize (BYTE drive) { return __wrap_disk_initialize(drive); }
DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_read(drive, buffer, sector, count); }
DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_write(drive, buffer, sector, count); }

enum { GAME, MOD, PACK, FILES };
static const char *const PATHS[FILES] = { "sd:/game.z64", "sd:/mod.z64", "sd:/pack" };
static const uint32_t SIZES[FILES] = { FILE_SIZE, FILE_SIZE, PACK_SIZE };
static uint8_t *contents[FILES];
static FATFS fs;

static void format_card (void) {
    static const uint8_t boot[] = {
        0xEB, 0x3C, 0x90, 'M', 'S', 'D', 'O', 'S', '5', '.', '0',
        0x00, 0x02, CLUSTER_SECTORS, 0x01, 0x00, 0x02, 0x00, 0x02,
        CARD_SECTORS & 0xFF, CARD_SECTORS >> 8, 0xF8, 0x20, 0x00,
    };
    memset(card, 0, sizeof(card));
    memcpy(card, boot, sizeof(boot));
    memcpy(card + 0x36, "FAT16   ", 8);
    card[510] = 0x55;
    card[511] = 0xAA;
    for (int fat = 0; fat < 2; fat++) {
        memcpy(card + (1 + fat * 32) * SECTOR, "\xF8\xFF\xFF\xFF", 4);
    }
}

/** Another card with files of the same names and sizes at the same place. Only the contents differ. */
static void change_card (UINT piece) {
    format_card();
    card_present = true;
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    FIL files[FILES];
    for (int i = 0; i < FILES; i++) {
        for (uint32_t j = 0; j < SIZES[i]; j += 4) {
            uint32_t value = rand();
            memcpy(contents[i] + j, &value, 4);
        }
        CHECK(f_open(&files[i], PATHS[i] + 4, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    }
    for (UINT done = 0; done < FILE_SIZE; done += piece * CLUSTER) {
        for (int i = 0; i < FILES; i++) {
            if (done < SIZES[i]) {
                UINT bw, size = MIN(piece * CLUSTER, SIZES[i] - done);
                CHECK(f_write(&files[i], contents[i] + done, size, &bw) == FR_OK && bw == size);
            }
        }
    }
    for (int i = 0; i < FILES; i++) {
        CHECK(f_close(&files[i]) == FR_OK);
    }
}

static void write_to_file (int file) {
    FIL fil;
    UINT bw;
    uint8_t bytes[3000];
    uint32_t offset = rand() % (SIZES[file] - sizeof(bytes));
    for (size_t i = 0; i < sizeof(bytes); i++) {
        bytes[i] = rand();
    }
    CHECK(f_open(&fil, PATHS[file] + 4, FA_WRITE) == FR_OK && f_lseek(&fil, offset) == FR_OK);
    CHECK(f_write(&fil, bytes, sizeof(bytes), &bw) == FR_OK && bw == sizeof(bytes) && f_close(&fil) == FR_OK);
    memcpy(contents[file] + offset, bytes, sizeof(bytes));
}

static float shown_progress;

static void show_progress (float progress) {
    CHECK(progress > shown_progress && progress <= 1.0f);
    shown_progress = progress;
}

static int accesses = 0;

/** Here the loading screen draws a frame. */
static void card_accessed (void) {
    CHECK(command.left == 0 && dma.left == 0);
    accesses++;
}

/** As the launch does it. Returns how much was already loaded. */
static uint32_t launch (int file, bool byte_swap) {
    FIL fil;
    uint8_t *loaded = (void *)(uintptr_t)CARTRIDGE;
    background_read_use_cart_memory(NULL);
    sector_cache_use_cart_memory(NULL);
    CHECK(!background_read_is_available());
    if (f_open(&fil, PATHS[file] + 4, FA_READ) != FR_OK) {
        CHECK(!card_present);
        return 0;
    }
    fatfs_fix_file_size(&fil);
    uint32_t done = load.done - load.start;
    memset(loaded, 0xEE, 4 * 1024 * 1024);
    launching = true;
    launch_swaps = byte_swap;
    sectors_to_cartridge = 0;
    shown_progress = 0.0f;
    FRESULT result = rom_preload_finish(PATHS[file], byte_swap, &fil, f_size(&fil), show_progress);
    launching = launch_swaps = false;
    CHECK(load.done == 0);
    if (result != FR_OK) {
        CHECK(!card_present);
        return 0;
    }
    CHECK(shown_progress == 1.0f);
    FIL save;
    UINT br;
    static uint8_t bytes[4096];
    accesses = 0;
    sector_cache_on_access(card_accessed);
    CHECK(f_open(&save, PATHS[PACK] + 4, FA_READ) == FR_OK && f_read(&save, bytes, sizeof(bytes), &br) == FR_OK);
    CHECK(accesses > 0 && memcmp(bytes, contents[PACK], br) == 0);
    sector_cache_on_access(NULL);
    CHECK(f_tell(&fil) == f_size(&fil));
    if (byte_swap) {
        static uint8_t swapped[FILE_SIZE];
        swab(loaded, swapped, SIZES[file]);
        loaded = swapped;
    }
    CHECK(memcmp(loaded, contents[file], SIZES[file]) == 0);
    uint32_t saved = f_size(&fil) - sectors_to_cartridge * SECTOR;
    CHECK(saved == 0 || saved == done);
    return saved;
}

static void back_to_menu (void) {
    background_read_use_cart_memory((void *)0x13610000);
    sector_cache_use_cart_memory((void *)0x13400000);
}

static void launch_failed (void) {
    background_load_restart_all();
    back_to_menu();
}

static background_load_t pack;
static uint32_t pack_address;

static void open_pack (void) {
    background_load_open(&pack, PATHS[PACK], pack_address, 0, ALIGN(PACK_SIZE, SECTOR), false);
}

static void check_pack (void) {
    uint32_t offset = rand() % PACK_SIZE;
    uint32_t size = 1 + rand() % MIN(20000, PACK_SIZE - offset);
    if (background_load_has(&pack, offset, size)) {
        CHECK(memcmp((void *)(uintptr_t)(pack_address + offset), contents[PACK] + offset, size) == 0);
    }
}

/** As save_history.c does it, while the game and the covers load. What is read back has to be what the card has. */
static void put_save_back (uint32_t size) {
    static uint8_t bytes[128 * 1024], read[128 * 1024];
    FIL fil;
    UINT count;
    uint32_t start = SECTOR * (rand() % ((FILE_SIZE - size) / SECTOR));
    uint32_t chunk = MIN(size, 16 * 1024);
    for (uint32_t i = 0; i < size; i++) {
        bytes[i] = rand();
    }
    // It is in both caches
    CHECK(f_open(&fil, PATHS[MOD] + 4, FA_READ) == FR_OK && f_lseek(&fil, start) == FR_OK);
    CHECK(f_read(&fil, read, 512, &count) == FR_OK && f_close(&fil) == FR_OK);

    for (uint32_t done = 0; done < size; done += chunk) {
        rom_preload_poll();
        background_load_poll(&pack);
        CHECK(f_open(&fil, PATHS[MOD] + 4, FA_READ | FA_WRITE) == FR_OK && f_lseek(&fil, start + done) == FR_OK);
        FRESULT result = f_write(&fil, bytes + done, chunk, &count);
        CHECK(result == FR_OK || fail_write_every);
        rom_preload_poll();
        fil.flag &= ~0x40;     // Like file_overwrite(), nothing in the directory changes
        f_close(&fil);
    }
    CHECK(f_open(&fil, PATHS[MOD] + 4, FA_READ) == FR_OK && f_lseek(&fil, start) == FR_OK);
    for (uint32_t done = 0; done < size; done += chunk) {
        LBA_t sector;
        UINT found;
        CHECK(f_lseek(&fil, start + done) == FR_OK && f_read(&fil, read + done, chunk, &count) == FR_OK && count == chunk);
        for (uint32_t i = 0; i < chunk; i += found) {
            CHECK(fatfs_find_sectors(&fil, start + done + i, chunk - i, &sector, &found) == FR_OK);
            CHECK(memcmp(read + done + i, card + sector * SECTOR, found) == 0);
        }
    }
    CHECK(fail_write_every || memcmp(read, bytes, size) == 0);
    memcpy(contents[MOD] + start, read, size);
    f_close(&fil);
}

/** Like a folder, in a part of the card without files, while the game and the covers load. */
static void read_in_order (void) {
    static uint8_t bytes[SECTOR];
    LBA_t sector = 40000 + rand() % 2000;
    for (int i = rand() % 200; i > 0; i--, sector++) {
        if (rand() % 4 == 0) {
            rom_preload_poll();
            background_load_poll(&pack);
        }
        if (rand() % 10 == 0) {
            memset(bytes, rand(), SECTOR);
            disk_write(0, bytes, sector + rand() % 5, 1);
        }
        CHECK(disk_read(0, bytes, sector, 1) == RES_OK && memcmp(bytes, card + sector * SECTOR, SECTOR) == 0);
    }
}

static void finish_preload (void) {
    for (int i = 0; i < 20000 && load.active; i++) {
        rom_preload_poll();
    }
    CHECK(!load.active);
}

static void test_random (int rounds) {
    async_file_t async = { 0 };
    uint8_t *out = NULL;
    uint32_t offset = 0, size = 0;
    int async_file = 0, async_done = 0, async_failed = 0, async_waited = 0, launches = 0;
    bool stopped = false;
    FILE *none = fopen("/dev/null", "rb");      // The blocking way is not in use here

    for (int i = 0; i < rounds; i++) {
        switch (rand() % 60) {
            case 8:
            case 9:
                read_in_order();
                break;
            case 0:
                // What is read at that moment can be the old or the new content.
                async_file_cancel(&async);
                free(out);
                out = NULL;
                write_to_file(rand() % FILES);
                break;
            case 1:
                rom_preload_start(PATHS[rand() % 2], rand() % 2);
                break;
            case 2:
                rom_preload_cancel();
                break;
            case 3:
                launches += launch(rand() % 2, rand() % 2) > 0;
                stopped = true;
                back_to_menu();
                break;
            case 4: {
                FIL fil;
                UINT br;
                int file = rand() % FILES;
                static uint8_t bytes[40000];
                CHECK(f_open(&fil, PATHS[file] + 4, FA_READ) == FR_OK);
                CHECK(f_read(&fil, bytes, sizeof(bytes), &br) == FR_OK && br == sizeof(bytes));
                CHECK(memcmp(bytes, contents[file], br) == 0);
                break;
            }
            case 5:
                async_file_cancel(&async);
                free(out);
                out = NULL;
                break;
            case 6:
                open_pack();
                break;
            case 7:
                if (rand() % 20 == 0) {
                    // Pulled out while a read runs, then a different one
                    card_present = false;
                    for (int j = rand() % 60; j > 0; j--) {
                        rom_preload_poll();
                        background_load_poll(&pack);
                    }
                    async_file_cancel(&async);
                    free(out);
                    out = NULL;
                    change_card(1 + rand() % 300);
                }
                break;
        }

        if (!out) {
            async_file = rand() % FILES;
            async_file_open(&async, none, PATHS[async_file]);
            CHECK(async.has_fil);
            size = 16 * (1 + rand() % 2048);
            offset = 2 * (rand() % ((SIZES[async_file] - size) / 2));
            out = aligned_alloc(16, size);
            FIL fil = async.fil;
            LBA_t sector;
            UINT length;
            uint32_t skip = offset % SECTOR;
            CHECK(fatfs_find_sectors(&fil, offset - skip, skip + size, &sector, &length) == FR_OK);
            if (length != skip + size) {
                free(out);      // In pieces, so it would be read at once
                out = NULL;
            } else {
                async_waited = 0;
                stopped = false;
                while (!async_file_read(&async, offset, out, size)) {
                    CHECK(++async_waited < 1000);
                }
            }
        }
        if (out) {
            background_read_state_t state = async_file_poll(&async);
            CHECK(state != BACKGROUND_READ_IDLE);
            CHECK(state != BACKGROUND_READ_FAILED || fail_every || stopped);
            if (state == BACKGROUND_READ_DONE) {
                CHECK(memcmp(out, contents[async_file] + offset, size) == 0);
                async_done++;
            }
            async_failed += state == BACKGROUND_READ_FAILED;
            if (state != BACKGROUND_READ_RUNNING) {
                free(out);
                out = NULL;
            }
        }
        rom_preload_poll();
        background_load_poll(&pack);
        check_pack();
    }
    async_file_cancel(&async);
    free(out);
    fclose(none);
    CHECK(async_done > rounds / 300 && launches > rounds / 4000);
    CHECK(fail_every == 0 || async_failed > 0);
    printf("%d reads, %d failed, %d launches with a preload\n", async_done, async_failed, launches);
}

int main (void) {
    CHECK(mmap((void *)CARTRIDGE, CARTRIDGE_SIZE, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0) == (void *)CARTRIDGE);
    for (int i = 0; i < FILES; i++) {
        contents[i] = malloc(SIZES[i] + 4);
    }
    change_card(512);
    cart_memory_release();

    // Not every flashcart can do it.
    rom_preload_start(PATHS[GAME], false);
    rom_preload_poll();
    CHECK(background_reads == 0 && launch(GAME, false) == 0);

    back_to_menu();
    pack_address = rom_preload_reserve(PACK_SIZE);
    CHECK(pack_address == BACKGROUND_LOAD_MEMORY_END - 0xF0000 && rom_preload_reserve(64 * 1024 * 1024) == 0);

    // Nothing, as long as a suspended game may wait there.
    is_kept = true;
    int reads_before = background_reads;
    rom_preload_start(PATHS[GAME], false);
    rom_preload_poll();
    CHECK(!load.active && background_reads == reads_before);
    cart_memory_release();

    // All of a game, and only that game.
    rom_preload_start(PATHS[GAME], false);
    finish_preload();
    CHECK(launch(GAME, false) == ALIGN(FILE_SIZE, SECTOR) - 4 * 1024 * 1024);
    back_to_menu();
    rom_preload_start(PATHS[GAME], false);
    finish_preload();
    CHECK(launch(MOD, false) == 0);
    back_to_menu();

    // With swapped bytes, and only for a launch that swaps them.
    rom_preload_start(PATHS[GAME], true);
    finish_preload();
    CHECK(launch(GAME, true) == ALIGN(FILE_SIZE, SECTOR) - 4 * 1024 * 1024);
    back_to_menu();
    rom_preload_start(PATHS[GAME], true);
    finish_preload();
    CHECK(launch(GAME, false) == 0);
    back_to_menu();

    // Without a card access of the menu there is a read in every frame, and the one that runs at the launch doesn't count.
    rom_preload_start(PATHS[GAME], false);
    while (load.done == load.start || load.read.state != BACKGROUND_READ_RUNNING) {
        rom_preload_poll();
    }
    uint32_t loaded = load.done - load.start;
    CHECK(command.left > 0 && launch(GAME, false) == loaded);
    back_to_menu();

    // A write to the game.
    rom_preload_start(PATHS[GAME], false);
    finish_preload();
    write_to_file(MOD);
    CHECK(load.done > load.start);
    FIL fil;
    UINT bw;
    CHECK(f_open(&fil, PATHS[GAME] + 4, FA_WRITE) == FR_OK && f_lseek(&fil, FILE_SIZE - 1) == FR_OK);
    CHECK(f_write(&fil, "x", 1, &bw) == FR_OK && f_close(&fil) == FR_OK);
    contents[GAME][FILE_SIZE - 1] = 'x';
    CHECK(launch(GAME, false) == 0);
    back_to_menu();

    // Another card with the same file system, and only the game is different.
    rom_preload_start(PATHS[GAME], false);
    finish_preload();
    uint8_t *byte = card + load.runs[0].sector * SECTOR;
    CHECK(*byte == contents[GAME][load.start]);
    *byte = ++contents[GAME][load.start];
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    CHECK(launch(GAME, false) == 0);
    back_to_menu();

    // Another file under the same name. None of the sectors is written.
    change_card(512);
    rom_preload_start(PATHS[GAME], false);
    finish_preload();
    CHECK(f_unlink(PATHS[GAME] + 4) == FR_OK && f_rename(PATHS[MOD] + 4, PATHS[GAME] + 4) == FR_OK);
    memcpy(contents[GAME], contents[MOD], FILE_SIZE);
    CHECK(load.done > load.start && launch(GAME, false) == 0);
    back_to_menu();
    change_card(512);

    // Any other command waits for a read, and its result isn't lost.
    rom_preload_start(PATHS[GAME], false);
    while (command.left < 5) {
        rom_preload_poll();
    }
    CHECK(sc64_ll_sd_byte_swap_off() == SC64_OK);
    finish_preload();
    CHECK(launch(GAME, false) == ALIGN(FILE_SIZE, SECTOR) - 4 * 1024 * 1024);
    back_to_menu();

    // The card is gone while a read runs.
    rom_preload_start(PATHS[GAME], false);
    rom_preload_poll();
    card_present = false;
    finish_preload();
    CHECK(load.done == load.start && launch(GAME, false) == 0);
    back_to_menu();
    change_card(512);

    // Nothing starts once the reset button is pressed.
    rom_preload_start(PATHS[GAME], false);
    reset_time = 1;
    background_reads = 0;
    for (int i = 0; i < 100; i++) {
        rom_preload_poll();
    }
    CHECK(background_reads == 0);
    reset_time = 0;

    // A launch while the menu reads, and it fails. The read is done anyway, with and without the memory.
    async_file_t async;
    static uint8_t out[64 * 1024] __attribute__((aligned(16)));
    FILE *art = fmemopen(contents[PACK], PACK_SIZE, "rb");
    setbuf(art, NULL);
    for (int again = 0; again < 2; again++) {
        open_pack();
        while (pack.done < CLUSTER) {
            background_load_poll(&pack);
        }
        async_file_open(&async, art, PATHS[PACK]);
        CHECK(async.has_fil);
        while (!async_file_read(&async, 6000, out, sizeof(out))) {}
        CHECK(async_file_poll(&async) == BACKGROUND_READ_RUNNING);
        launch(GAME, false);
        memset((void *)(uintptr_t)pack_address, 0xEE, PACK_SIZE);
        CHECK(!background_load_has(&pack, 0, 16));
        if (again) {
            launch_failed();
            CHECK(!background_load_has(&pack, 0, 16));
        }
        int polls = 0;
        while (async_file_poll(&async) == BACKGROUND_READ_RUNNING) {
            CHECK(++polls < 1000);
        }
        CHECK(async_file_poll(&async) == BACKGROUND_READ_DONE && (polls > 0) == again);
        CHECK(memcmp(out, contents[PACK] + 6000, sizeof(out)) == 0);
        memset(out, 0, sizeof(out));
        polls = 0;
        while (!async_file_read(&async, 512, out, sizeof(out)) && ++polls < 1000) {}
        while (async_file_poll(&async) == BACKGROUND_READ_RUNNING && ++polls < 1000) {}
        CHECK(async_file_poll(&async) == BACKGROUND_READ_DONE);
        CHECK(memcmp(out, contents[PACK] + 512, sizeof(out)) == 0);
        async_file_cancel(&async);
        if (again) {
            while (pack.active) {
                background_load_poll(&pack);
            }
            CHECK(background_load_has(&pack, 0, PACK_SIZE));
            CHECK(memcmp((void *)(uintptr_t)pack_address, contents[PACK], PACK_SIZE) == 0);
        }
        back_to_menu();
    }
    fclose(art);

    // A file in too many pieces is loaded in part.
    change_card(1);
    rom_preload_start(PATHS[GAME], false);
    finish_preload();
    CHECK(launch(GAME, false) == BACKGROUND_LOAD_RUNS * CLUSTER);
    back_to_menu();

    change_card(40);
    for (int i = 0; i < 400; i++) {
        static const uint32_t sizes[] = { 512, 2048, 32 * 1024, 128 * 1024 };
        if (!load.active) {
            rom_preload_start(PATHS[rand() % 2], false);
            open_pack();
        }
        fail_write_every = i < 200 ? 0 : 3;
        put_save_back(sizes[rand() % 4]);
        read_in_order();
        check_pack();
    }
    fail_write_every = 0;
    finish_preload();
    launch(MOD, false);
    back_to_menu();
    test_random(50000);
    fail_every = 20;
    test_random(50000);

    background_read_use_cart_memory(NULL);
    for (int i = 0; i < FILES; i++) {
        free(contents[i]);
    }
    free(rom_path);
    return 0;
}
