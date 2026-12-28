// The card is pulled while the menu looks for games. Whoever reads first, the page about the card has to come. With FatFs, the
// cache of the card and the search as in the menu, on a card in memory.
#define disk_read       __real_disk_read
#define disk_write      __real_disk_write
#define disk_ioctl      __real_disk_ioctl
#define disk_initialize __real_disk_initialize
#include <sys/wait.h>
#include "sim_card.h"
#undef disk_read
#undef disk_write
#undef disk_ioctl
#undef disk_initialize
#define disk_read       __wrap_disk_read
#define disk_write      __wrap_disk_write
#define disk_ioctl      __wrap_disk_ioctl
#define disk_initialize __wrap_disk_initialize

/* What the cache needs of the console */

#define FLASHCART_UTILS_H__
#define BACKGROUND_LOAD_H__
#define BACKGROUND_READ_H__
#define FILE_SEEK_H__
#define PhysicalAddr(p) (0u)
static void pi_dma_read_data (void *source, void *target, size_t length) { memcpy(target, source, length); }
static void pi_dma_read_data_start (void *source, void *target, size_t length) { memcpy(target, source, length); }
void dma_wait (void) {}
void wait_ms (unsigned long ms) {}
static void background_read_make_way (void) {}
static bool background_read_is_busy (void) { return false; }
static void background_load_forget_all (void) {}
static void background_load_card_written (LBA_t sector, UINT count) {}
static void file_seek_forget_all (void) {}
static void file_seek_card_read (LBA_t sector) {}
static void file_seek_card_written (LBA_t sector, UINT count) {}
static bool has_expansion = true;
bool is_memory_expanded (void) { return has_expansion; }
bool memory_is_free (size_t bytes) { return true; }
size_t memory_left (void) { return 1 << 30; }
static unsigned long long fake_time;
#define get_ticks_us() (fake_time += 200)
#include "flashcart/sector_cache.c"

/* And the search */

#define VIEWS_H__
#include "menu/menu_state.h"
bool menu_is_tab (menu_mode_t mode);
void ui_components_actions_bar_set_note (const char *text);
void ui_components_actions_bar_set_warning (const char *text);
bool ui_components_actions_bar_has_note (void);
bool ui_components_actions_bar_has_warning (void);

void sound_poll_if_low (void) {}
bool sound_allows_card_work (int *waited) { return true; }
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "menu/path.c"
#include "menu/game_name.c"
#include "menu/game_type.c"
#include "menu/rom_byte_order.c"
#include "menu/card_walk.c"
#include "menu/library_index.c"
#include "menu/library_check.c"
#include "menu/library_maker.c"
#define mixer_ch_playing(channel) (false)
void pack_ahead_poll (const char *storage_prefix) {}
#include "menu/card_tasks.c"

/* The rest of the menu */

static menu_t menu;
static bool saver_is_on;
static uint32_t clock_ticks;
static int error_sounds;
bool menu_is_tab (menu_mode_t mode) { return mode == MENU_MODE_BROWSER; }
bool menu_state_is_unreadable (void) { return false; }
bool actions_any (const menu_t *menu) { return false; }
bool screensaver_is_active (void) { return saver_is_on; }
bool browser_search_is_active (void) { return false; }
bool sound_is_low (void) { return false; }
void sound_play_effect (sound_effect_t effect) { error_sounds += effect == SFX_ERROR; }
uint32_t ui_clock_ticks (void) { return clock_ticks; }
uint32_t flashcart_get_voltage (void) { return 0; }
bool discover_has_suggestion (int players) { return true; }
bool card_space_take_low (void) { return false; }
bool card_space_is_looking (void) { return false; }
card_space_t card_space_get (uint64_t *free_size, uint64_t *total_size) { return CARD_SPACE_FAILED; }
void ui_components_actions_bar_set_note (const char *text) {}
void ui_components_actions_bar_set_warning (const char *text) {}
bool ui_components_actions_bar_has_note (void) { return false; }
bool ui_components_actions_bar_has_warning (void) { return false; }

typedef enum { READS_NOTHING, READS_PICTURE } reads_t;

/** One turn of the main loop: it draws the view, or the screensaver, and then comes the search. */
static void frame (reads_t view) {
    clock_ticks++;
    card_tasks_watch(&menu);
    menu.mode = menu.next_mode;
    if (view == READS_PICTURE) {
        // Something that the cache doesn't have
        static uint8_t picture[8 * SECTOR];
        disk_read(0, picture, card_sectors - 8, 8);
    }
    card_tasks_look_for_games(&menu, true, true);
}

static void pull_card (void) {
    outage_start = commands;
    outage_end = 1 << 30;
    writes = 0;
}

static void check_page (void) {
    CHECK(menu.fault == FLASHCART_ERR_SD_CARD && menu.mode == MENU_MODE_FAULT && error_sounds == 1);
    CHECK(writes == 0 && missing_count == 0 && check >= CHECK_DONE);
}

/** The card is pulled after so many frames of the search. */
static void test_view_reads (int frames) {
    for (int i = 0; i < frames; i++) {
        frame(READS_NOTHING);
    }
    if (check == CHECK_DONE) {
        exit(2);
    }
    pull_card();
    frame(READS_PICTURE);
    frame(READS_NOTHING);
    check_page();
}

static void test_search_reads (int frames) {
    for (int i = 0; i < frames; i++) {
        frame(READS_NOTHING);
    }
    pull_card();
    for (int i = 0; i < 1000 && menu.mode != MENU_MODE_FAULT; i++) {
        frame(READS_NOTHING);
    }
    check_page();
}

static void test_screensaver (int frames) {
    for (int i = 0; i < frames; i++) {
        frame(READS_NOTHING);
    }
    saver_is_on = true;
    pull_card();
    frame(READS_PICTURE);
    for (int i = 0; i < 100; i++) {
        frame(READS_NOTHING);
        CHECK(menu.mode == MENU_MODE_BROWSER && error_sounds == 0);
    }
    saver_is_on = false;
    frame(READS_NOTHING);
    check_page();
}

/** Only one read fails. The menu goes on, and the search doesn't write what it can't know. */
static void test_one_error (int frames) {
    for (int i = 0; i < frames; i++) {
        frame(READS_NOTHING);
    }
    outage_start = commands;
    outage_end = commands + READ_ATTEMPTS;
    frame(READS_PICTURE);
    for (int i = 0; i < 3000 && check != CHECK_DONE; i++) {
        frame(READS_NOTHING);
    }
    CHECK(menu.fault == FLASHCART_OK && menu.mode == MENU_MODE_BROWSER && error_sounds == 0 && check == CHECK_DONE);
}

/** Returns false if the search was over before the card was pulled. */
static bool run (const char *name, void (*test) (int), int frames) {
    fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        snprintf(situation, sizeof(situation), "%s after %d frames", name, frames);
        test(frames);
        exit(0);
    }
    int status;
    waitpid(child, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) == 1) {
        exit(1);
    }
    return WEXITSTATUS(status) == 0;
}

static void put (const char *path, uint8_t number) {
    static uint8_t rom[8192];
    FIL file;
    UINT done;
    rom[0x10] = rom[0x3B] = number;
    CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_NEW) == FR_OK && f_write(&file, rom, sizeof(rom), &done) == FR_OK && f_close(&file) == FR_OK);
}

int main (void) {
    static uint8_t work[1 << 20];
    card_sectors = CARD_SECTORS;
    MKFS_PARM options = { .fmt = FM_FAT32 | FM_SFD, .au_size = 512, .n_fat = 1 };
    CHECK(f_mount(&fs, "", 0) == FR_OK && f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/menu") == FR_OK && f_mkdir("/games") == FR_OK);
    for (int i = 0; i < 100; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/games/Game %d.z64", i);
        put(path, i);
    }
    turn_on();
    menu.mode = menu.next_mode = MENU_MODE_BROWSER;
    library_index_load("sd:/");
    library_check_init("sd:/");

    int first = 4 * UI_CLOCK_RATE - 10, count = 0;
    while (run("the view reads", test_view_reads, first + count)) {
        count++;
    }
    CHECK(count > 20);
    for (int i = 0; i < count; i += 3) {
        run("the search reads", test_search_reads, i < 15 ? first - i : first + i - 15);
        run("the screensaver is on", test_screensaver, first + i);
        run("one error", test_one_error, first + i);
    }
    printf("%d frames\n", count);
    return 0;
}
