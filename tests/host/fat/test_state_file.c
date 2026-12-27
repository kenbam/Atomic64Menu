// Suspended games on FatFs itself, on a card in memory. Power goes off after every single sector that is written, reads and
// writes fail, and the card is full. Afterwards there is either the old state or the new one, and the menu never says that a
// state is on the card when it is not. The states are small here, the last test has the real size.
#include "sim_card.h"

static uint8_t *cart;       // What is at STATE_CART_ADDRESS
#define CART_POINTER(address)   ((void *) (cart + ((address) - STATE_CART_ADDRESS)))
#define memalign(alignment, size)   malloc(size)
#define MIN(a, b)               ((a) < (b) ? (a) : (b))

static uint32_t io_read (uint32_t address);
void sound_poll_if_low (void) {}
bool sector_cache_make_directory (const char *path) { return false; }

#include "menu/path.c"
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "flashcart/flashcart_utils.h"

void pi_dma_read_data (void *src, void *dst, size_t length) { memcpy(dst, src, length); }

FRESULT fatfs_read_to_cart (FIL *fil, void *address, UINT size, UINT *br) { return f_read(fil, address, size, br); }

#undef io_write
#define io_write state_write
static void state_write (uint32_t address, uint32_t value);
#include "suspend/state_file.c"

static uint32_t io_read (uint32_t address) {
    uint32_t value;
    memcpy(&value, CART_POINTER(address), sizeof(value));
    return value;
}

static void state_write (uint32_t address, uint32_t value) {
    memcpy(CART_POINTER(address), &value, sizeof(value));
}

#define PATH        "sd:/menu/suspended/NSME-00-635A2BFF8B022326.state"
#define NEW_PATH    "sd:/menu/suspended/NSME-00-635A2BFF8B022326.tmp"
#define NOW         (1782655380)

static const state_game_t game = { .rom = { 1, 2, 3, 4 }, .memory_size = STATE_MEMORY_SIZE };
static uint8_t *expected;
static int cases;

/** What the console leaves in cartridge memory. */
static void suspend_game (int number) {
    uint32_t value = number;
    uint32_t *words = (uint32_t *) (cart);
    memset(cart, 0, STATE_HEADER_SIZE);
    for (size_t i = STATE_HEADER_SIZE / 4; i < STATE_SIZE / 4; i++) {
        value = value * 1103515245 + 12345;
        words[i] = value;
    }
    state_header_t header = { .magic = STATE_MAGIC, .version = STATE_VERSION, .purpose = STATE_IS_NEW, .size = STATE_SIZE,
        .memory_size = STATE_MEMORY_SIZE, .rom = { 1, 2, 3, 4 }, .epc = number };
    state_checksum_add(&header.body, words + STATE_HEADER_SIZE / 4, STATE_SIZE - STATE_HEADER_SIZE);
    header.header = state_header_checksum(&header);
    memcpy(cart, &header, sizeof(header));
}

/** Returns the number of the state that the menu can go on with, or -1. Its contents have to be right. */
static int load_number (void) {
    state_header_t header;
    memset(cart, 0xAA, STATE_SIZE);
    if (state_file_load(PATH, &game, &header, NULL) != STATE_FILE_OK) {
        CHECK(*(uint32_t *) (cart) == 0);
        return -1;
    }
    memcpy(expected, cart, STATE_SIZE);
    suspend_game(header.epc);
    CHECK(memcmp(expected + STATE_HEADER_SIZE, cart + STATE_HEADER_SIZE, STATE_SIZE - STATE_HEADER_SIZE) == 0);
    CHECK(header.suspended_at == NOW && header.purpose == STATE_IS_KEPT);
    return header.epc;
}

static bool is_waiting (void) {
    state_header_t header;
    return state_file_is_waiting(&header);
}

static void prepare (BYTE format, int cluster) {
    static uint8_t work[64 * 1024];
    MKFS_PARM options = { .fmt = format | FM_SFD, .au_size = cluster, .n_fat = 2 };
    memset(card, 0, (size_t) card_sectors * SECTOR);
    remember_card();
    CHECK(f_mount(&fs, "", 0) == FR_OK);
    CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/menu") == FR_OK && f_mkdir("/menu/suspended") == FR_OK);
}

static uint32_t get_free_space (void) {
    DWORD clusters;
    FATFS *found;
    CHECK(f_getfree("", &clusters, &found) == FR_OK);
    return clusters * found->csize * SECTOR;
}

enum { CUT, FAILED_WRITE, FAILED_READ, FAULTS };

/** The new state, over an older one or none. */
static void test_faults (bool has_old, int stride) {
    int *when[] = { &writes_until_cut, &fail_write, &fail_read };
    if (has_old) {
        suspend_game(1);
        CHECK(state_file_keep(PATH, NOW, NULL) == STATE_FILE_OK && !is_waiting());
    }
    uint32_t free_space = get_free_space();
    remember_card();
    for (int fault = 0; fault < FAULTS; fault++) {
        bool happened = true;
        for (int step = 0; happened; step += stride) {
            snprintf(situation, sizeof(situation), "old %d, fault %d, step %d", has_old, fault, step);
            suspend_game(2);
            writes = reads = 0;
            *when[fault] = step;
            state_file_err_t err = state_file_keep(PATH, NOW, NULL);
            happened = fault == FAILED_READ ? reads > step : writes > step || !power;
            cases++;
            // Without the power, cartridge memory is lost as well. Otherwise the menu can try again.
            CHECK(!power || is_waiting() == (err != STATE_FILE_OK));
            turn_on();
            int number = load_number();
            CHECK(number == 2 || number == (has_old ? 1 : -1));
            CHECK(err != STATE_FILE_OK || number == 2);

            // The next one works, and nothing is left over
            suspend_game(3);
            CHECK(state_file_keep(PATH, NOW, NULL) == STATE_FILE_OK);
            CHECK(load_number() == 3);
            CHECK(file_is_missing(NEW_PATH));
            // A cut in the middle of FatFs can lose clusters for good, but not more than the file has
            CHECK(get_free_space() + 2 * (STATE_SIZE + 65536) >= free_space);
            restore_card();
            turn_on();
        }
    }
}

static void test_full_card (void) {
    suspend_game(1);
    CHECK(state_file_keep(PATH, NOW, NULL) == STATE_FILE_OK);
    FIL file;
    UINT done;
    static uint8_t noise[32 * 1024];
    CHECK(f_open(&file, "/noise", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    while (f_write(&file, noise, sizeof(noise), &done) == FR_OK && done == sizeof(noise)) {}
    for (uint32_t room = 0; room < STATE_SIZE + 3 * SECTOR; room += 7 * SECTOR) {
        snprintf(situation, sizeof(situation), "full card, %u bytes free", room);
        CHECK(f_lseek(&file, f_size(&file)) == FR_OK);
        while (get_free_space() < room) {
            CHECK(f_lseek(&file, f_size(&file) - SECTOR) == FR_OK && f_truncate(&file) == FR_OK && f_sync(&file) == FR_OK);
        }
        suspend_game(2);
        uint32_t free_space = get_free_space();
        bool kept = state_file_keep(PATH, NOW, NULL) == STATE_FILE_OK;
        CHECK(kept == !is_waiting() && file_is_missing(NEW_PATH));
        CHECK(kept == (free_space >= STATE_SIZE));
        cases++;
        CHECK(load_number() == (kept ? 2 : 1));
    }
}

static state_file_err_t load_changed (size_t offset, uint32_t value) {
    FIL file;
    UINT done;
    uint32_t old;
    CHECK(f_open(&file, PATH + 3, FA_READ | FA_WRITE) == FR_OK && f_lseek(&file, offset) == FR_OK);
    CHECK(f_read(&file, &old, 4, &done) == FR_OK && f_lseek(&file, offset) == FR_OK);
    CHECK(f_write(&file, &value, 4, &done) == FR_OK && f_close(&file) == FR_OK);
    state_header_t header;
    memset(cart, 0xAA, STATE_SIZE);
    state_file_err_t err = state_file_load(PATH, &game, &header, NULL);
    CHECK((err == STATE_FILE_OK) == (old == value));
    CHECK(err == STATE_FILE_OK || *(uint32_t *) (cart) == 0);
    cases++;
    CHECK(f_open(&file, PATH + 3, FA_WRITE) == FR_OK && f_lseek(&file, offset) == FR_OK);
    CHECK(f_write(&file, &old, 4, &done) == FR_OK && f_close(&file) == FR_OK);
    return err;
}

/** Puts another header into the file, with the right checksum. */
static state_file_err_t load_with (state_header_t header) {
    FIL file;
    UINT done;
    header.header = state_header_checksum(&header);
    CHECK(f_open(&file, PATH + 3, FA_WRITE) == FR_OK && f_write(&file, &header, sizeof(header), &done) == FR_OK && f_close(&file) == FR_OK);
    state_header_t found;
    memset(cart, 0xAA, STATE_SIZE);
    state_file_err_t err = state_file_load(PATH, &game, &found, NULL);
    CHECK(err == STATE_FILE_OK || *(uint32_t *) (cart) == 0);
    CHECK(state_file_look(PATH, &game, &found) == err || err == STATE_FILE_ERR_DAMAGED);
    cases++;
    return err;
}

/** Files that don't fit. None of them may get as far as the start of the game. */
static void test_foreign_files (void) {
    snprintf(situation, sizeof(situation), "foreign files");
    state_header_t header;
    CHECK(state_file_load(PATH, &game, &header, NULL) == STATE_FILE_MISSING);
    suspend_game(1);
    CHECK(state_file_keep(PATH, NOW, NULL) == STATE_FILE_OK);
    CHECK(state_file_look(PATH, &game, &header) == STATE_FILE_OK);

    for (size_t offset = 0; offset < STATE_SIZE; offset += offset < sizeof(header) ? 4 : 4 * 251) {
        if (offset < sizeof(header) || offset >= STATE_HEADER_SIZE) {
            snprintf(situation, sizeof(situation), "changed at %zu", offset);
            state_file_err_t err = load_changed(offset, 0x12345678);
            CHECK(err == (offset == offsetof(state_header_t, version) ? STATE_FILE_ERR_OTHER_VERSION : STATE_FILE_ERR_DAMAGED));
        }
    }
    snprintf(situation, sizeof(situation), "foreign files");
    state_header_t other = header;
    CHECK(load_with(other) == STATE_FILE_OK);
    other.version++;
    CHECK(load_with(other) == STATE_FILE_ERR_OTHER_VERSION);
    for (int i = 0; i < 4; i++) {
        other = header;
        other.rom[i]++;
        CHECK(load_with(other) == STATE_FILE_ERR_OTHER_GAME);
    }
    other = header;
    other.memory_size = 0x400000;
    CHECK(load_with(other) == STATE_FILE_ERR_OTHER_MEMORY);
    other = header;
    other.purpose = STATE_IS_NEW;
    CHECK(load_with(other) == STATE_FILE_ERR_DAMAGED);
    CHECK(load_with(header) == STATE_FILE_OK);

    // Cut short, and one byte too long
    FIL file;
    UINT done;
    for (uint32_t size = STATE_SIZE + 1; size > 0; size = size > STATE_SIZE ? STATE_SIZE - 1 : size / 2) {
        CHECK(f_open(&file, PATH + 3, FA_WRITE) == FR_OK && f_lseek(&file, size) == FR_OK && f_truncate(&file) == FR_OK && f_close(&file) == FR_OK);
        CHECK(state_file_load(PATH, &game, &header, NULL) == STATE_FILE_ERR_DAMAGED);
        cases++;
    }
    CHECK(f_open(&file, PATH + 3, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK && f_write(&file, "hello", 5, &done) == FR_OK && f_close(&file) == FR_OK);
    CHECK(state_file_load(PATH, &game, &header, NULL) == STATE_FILE_ERR_DAMAGED);
}

/** Cartridge memory that changed on the way to the menu. It must not replace an older state. */
static void test_damaged_memory (void) {
    snprintf(situation, sizeof(situation), "damaged memory");
    suspend_game(1);
    CHECK(state_file_keep(PATH, NOW, NULL) == STATE_FILE_OK);
    for (size_t offset = 0; offset < STATE_SIZE; offset += 4 * 997) {
        suspend_game(2);
        if (offset >= sizeof(state_header_t) && offset < STATE_HEADER_SIZE) {
            continue;
        }
        cart[offset] ^= 0x10;
        CHECK(state_file_keep(PATH, NOW, NULL) == STATE_FILE_ERR_DAMAGED);
        cases++;
    }
    CHECK(load_number() == 1);
}

int main (void) {
    cart = malloc(STATE_SIZE);
    expected = malloc(STATE_SIZE);
    static const struct { BYTE format; int cluster; } formats[] = { { FM_FAT, 512 }, { FM_FAT, 4096 }, { FM_EXFAT, 4096 }, { FM_FAT32, 512 } };
    bool is_full_size = STATE_MEMORY_SIZE == 0x800000;
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        if (is_full_size && formats[i].cluster != 4096) {
            continue;
        }
        card_sectors = is_full_size ? 100000 : (formats[i].format == FM_FAT32) ? 72000 : 5000;
        for (int has_old = 0; has_old < 2; has_old++) {
            prepare(formats[i].format, formats[i].cluster);
            test_faults(has_old, is_full_size ? 1511 : 1);
        }
        if (!is_full_size && card_sectors < 10000) {
            prepare(formats[i].format, formats[i].cluster);
            test_full_card();
        }
        if (!is_full_size) {
            prepare(formats[i].format, formats[i].cluster);
            test_foreign_files();
            prepare(formats[i].format, formats[i].cluster);
            test_damaged_memory();
        }
    }
    printf("%d cases\n", cases);
    free(cart);
    free(expected);
    return 0;
}
