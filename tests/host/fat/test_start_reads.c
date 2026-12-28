// How often a game start reads the card without an Expansion Pak. The second level of the cache is off then, so the lines in
// memory have to hold the folder of the games, or each file that is opened reads all of it again.
#define _GNU_SOURCE
#include <fatfs/ff.h>
#include <fatfs/diskio.h>
#include "sim_card.h"
#include <malloc.h>
#define FLASHCART_UTILS_H__
#define BACKGROUND_LOAD_H__
#define BACKGROUND_READ_H__
#define FILE_SEEK_H__
#define PhysicalAddr(p) (0u)
static void pi_dma_read_data_start (void *from, void *to, size_t size) { memcpy(to, from, size); }
static void pi_dma_read_data (void *from, void *to, size_t size) { memcpy(to, from, size); }
static void background_read_make_way (void) {}
static void file_seek_forget_all (void) {}
static void file_seek_card_read (LBA_t sector) {}
static void file_seek_card_written (LBA_t sector, UINT count) {}
static void background_load_forget_all (void) {}
static void background_load_card_written (LBA_t sector, UINT count) {}
static bool is_memory_expanded (void) { return false; }
static bool has_memory = true;
static void *cache_malloc (size_t size) { return has_memory ? malloc(size) : NULL; }
#define malloc cache_malloc
#include "flashcart/sector_cache.c"
#undef malloc
void sound_poll_if_low (void) {}
#include "menu/path.c"
#include "utils/fs.c"
#include "utils/date_text.c"
#include "utils/text_scan.c"
#include "utils/safe_file.c"
#include "menu/save_history.c"

#define GAMES       (343)
#define SAVES       (100)
#define READS_MAX   (50)        // It was 30 and 34, and 150 and 175 with half the lines.
#define FOLDER      "/N64 - USA"
#define NAME        "%03d A Game With a Usual Name (USA)"

static uint8_t second_level[SECTOR_CACHE_CART_MEMORY_SIZE];
static uint8_t data[32 * 1024];

static void put (const char *path, int size) {
    FIL file;
    UINT written;
    CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK && f_write(&file, data, size, &written) == FR_OK && f_close(&file) == FR_OK);
}

/** The files that cart_load.c opens. Returns how often the card was read. */
static int start (game_save_t *save, const char *path) {
    sector_cache_use_cart_memory(NULL);
    reads = 0;
    FIL file;
    UINT size;
    char game[200];
    snprintf(game, sizeof(game), FOLDER "/" NAME ".z64", GAMES - 1);
    CHECK(f_open(&file, game, FA_READ) == FR_OK && f_close(&file) == FR_OK);
    directory_create("sd:" FOLDER "/saves");
    CHECK(save_history_keep(save, 1782660380) == SAVE_KEEP_OK);
    int64_t checked;
    CHECK(safe_file_check_in_place(path, &checked, sizeof(data)) == FILE_FOUND);
    CHECK(f_open(&file, path + 3, FA_READ) == FR_OK && f_read(&file, data, sizeof(data), &size) == FR_OK && f_close(&file) == FR_OK);
    return reads;
}

int main (void) {
    static uint8_t work[65536];
    card_sectors = CARD_SECTORS;
    CHECK(f_mount(&fs, "", 0) == FR_OK);
    CHECK(f_mkfs("", &(MKFS_PARM) { .fmt = FM_FAT32 | FM_SFD, .au_size = 4096, .n_fat = 2 }, work, sizeof(work)) == FR_OK);
    turn_on();
    sector_cache_use_cart_memory(second_level);
    CHECK(f_mkdir("/menu") == FR_OK && f_mkdir(FOLDER) == FR_OK);
    char path[200];
    for (int i = 0; i < GAMES; i++) {
        snprintf(path, sizeof(path), FOLDER "/" NAME ".z64", i);
        put(path, 1);
    }
    // After the games, so that each search for it goes through all of them
    CHECK(f_mkdir(FOLDER "/saves") == FR_OK);
    for (int i = 0; i < SAVES; i++) {
        snprintf(path, sizeof(path), FOLDER "/saves/" NAME ".sav", i);
        put(path, i == SAVES - 1 ? sizeof(data) : 1);
    }
    snprintf(path, sizeof(path), "sd:" FOLDER "/saves/" NAME ".sav", SAVES - 1);
    game_save_t save = { .size = sizeof(data) };
    CHECK(save_history_set_path(&save, path));
    snprintf(save.game, sizeof(save.game), "NTEST-1234");
    for (int i = 0; i < 9; i++) {
        memset(data, i + 1, sizeof(data));
        data[7] = 99;
        put(path + 3, sizeof(data));
        CHECK(save_history_keep(&save, 1782655380 + (i * 60)) == SAVE_KEEP_OK);
    }

    turn_on();
    int same = start(&save, path);
    CHECK(line_count == LINE_COUNT_START);
    printf("reads for a start: %d with the same save", same);
    CHECK(same <= READS_MAX);

    // The start fails: the menu goes on with the second level.
    sector_cache_use_cart_memory(second_level);
    CHECK(line_count == LINE_COUNT_4MB);
    CHECK(f_stat(path + 3, &(FILINFO) { 0 }) == FR_OK);

    memset(data, 77, sizeof(data));
    data[5] = 3;
    put(path + 3, sizeof(data));
    turn_on();
    int new = start(&save, path);
    printf(", %d with a new one\n", new);
    CHECK(new <= READS_MAX && data[0] == 77);

    // Without memory a start is slower, but works.
    sector_cache_use_cart_memory(second_level);
    has_memory = false;
    start(&save, path);
    CHECK(line_count == LINE_COUNT_4MB && data[0] == 77);
    return 0;
}
