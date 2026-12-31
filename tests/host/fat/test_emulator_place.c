// The file in which an emulator keeps the player's place. The emulator writes to the sectors that the menu gives it, so each of them has to
// belong to this file and to no other one, whatever happened while the file was made.
#include "sim_card.h"

static uint8_t cart[0x80000];       // What is at NOTE_ADDRESS
#define CART_POINTER(address)   ((void *) (cart + ((address) - 0x10800000)))
#define memalign(alignment, size)   malloc(size)
#define MIN(a, b)               ((a) < (b) ? (a) : (b))

void sound_poll_if_low (void) {}
bool sector_cache_make_directory (const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}
static uint32_t seed = 1;
uint32_t random_seed (void) { return seed = seed * 1103515245 + 12345; }

#include "menu/path.c"
#include "utils/fs.c"
#include "flashcart/flashcart.h"
#include "flashcart/flashcart_utils.h"

static bool is_sc64 = true;
bool flashcart_has_feature (flashcart_features_t feature) { return is_sc64; }
void pi_dma_write_data (void *src, void *dst, size_t length) { memcpy(dst, src, length); }
FRESULT fatfs_read_to_cart (FIL *fil, void *address, UINT size, UINT *br) { return f_read(fil, address, size, br); }

/** As the real one, a sector at a time. */
bool fatfs_get_file_sectors (char *path, uint32_t *address, address_type_t type, uint32_t max_sectors, void (*progress) (float progress)) {
    FIL file;
    if (f_open(&file, strip_fs_prefix(path), FA_READ) != FR_OK) {
        return true;
    }
    bool error = false;
    for (uint32_t i = 0; i < max_sectors && !error; i++) {
        error = f_lseek(&file, (i + 1) * SECTOR) != FR_OK;
        address[i] = fs.database + (LBA_t) (fs.csize) * (file.clust - 2) + (i % fs.csize);
    }
    f_close(&file);
    return error;
}

static const char *folder = "sd:/menu/suspended";
const char *suspended_game_get_folder (void) { return folder; }

#undef PATH_LENGTH
#include "menu/emulator_place.c"

#define NOW         (1798650000)
#define GAME        "4194304-0123456789ABCDEF"
#define FULL        (FILE_SIZE / SECTOR)

static note_t *note = (note_t *) (cart);
static uint32_t *table = (uint32_t *) (cart + 0x200);
static int cases;

/** What an emulator does. Stops after `sectors` of them, or writes all if that is negative. */
static void keep_place (int number, uint32_t when, int sectors) {
    const slot_t *slots[] = { (const slot_t *) (card + (size_t) (table[1]) * SECTOR), (const slot_t *) (card + (size_t) (table[1 + SLOT_SECTORS]) * SECTOR) };
    bool second = slots[0]->mark && (!slots[1]->mark || slots[0]->count > slots[1]->count);
    uint32_t first = second ? 1 + SLOT_SECTORS : 1, before = second ? slots[0]->count : slots[1]->mark ? slots[1]->count : 0;
    for (int i = 1; i < SLOT_SECTORS && sectors != 0; i++, sectors--) {
        memset(card + (size_t) (table[first + i]) * SECTOR, number, SECTOR);
    }
    if (sectors != 0) {
        slot_t slot = { .mark = SLOT_MARK, .count = before + 1, .id = { note->id[0], note->id[1] }, .size = PLACE_SIZE, .when = when };
        slot.sum = get_sum(&slot);
        memset(card + (size_t) (table[first]) * SECTOR, 0, SECTOR);
        memcpy(card + (size_t) (table[first]) * SECTOR, &slot, sizeof(slot));
    }
}

static void check_note (bool goes_on) {
    CHECK(note->mark == NOTE_MARK && note->version == 1 && note->goes_on == goes_on && note->now == NOW && note->sectors == FULL && note->sum == get_sum(note));
    CHECK(memcmp(card + (size_t) (table[0]) * SECTOR, cart + 0x1000, SECTOR) == 0);
    const file_head_t *head = (const file_head_t *) (cart + 0x1000);
    CHECK(head->mark == FILE_MARK && head->id[0] == note->id[0] && head->id[1] == note->id[1]);
}

static void write_neighbor (int number) {
    char path[48];
    static uint8_t data[9000];
    memset(data, number, sizeof(data));
    snprintf(path, sizeof(path), "sd:/menu/suspended/neighbor%d.sav", number);
    CHECK(file_save(path, data, sizeof(data)));
}

static void check_neighbor (int number) {
    char path[48];
    static uint8_t data[9000];
    snprintf(path, sizeof(path), "/menu/suspended/neighbor%d.sav", number);
    FIL file;
    UINT done;
    CHECK(f_open(&file, path, FA_READ) == FR_OK && f_read(&file, data, sizeof(data), &done) == FR_OK && done == sizeof(data));
    for (size_t i = 0; i < sizeof(data); i++) {
        CHECK(data[i] == number);
    }
    f_close(&file);
}

static void format (int type, int cluster) {
    static uint8_t work[65536];
    MKFS_PARM options = { .fmt = type, .au_size = cluster };
    memset(card, 0xE5, (size_t) (card_sectors) * SECTOR);       // Old data, which must not look like a place
    CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    CHECK(f_mkdir("/menu") == FR_OK && f_mkdir("/menu/suspended") == FR_OK);
}

static void test_place (void) {
    CHECK(!emulator_place_find(GAME).found);
    // In pieces, between other files
    for (int i = 0; i < 8; i++) {
        write_neighbor(i);
    }
    for (int i = 0; i < 8; i += 2) {
        char path[48];
        snprintf(path, sizeof(path), "sd:/menu/suspended/neighbor%d.sav", i);
        CHECK(file_delete(path));
    }
    CHECK(emulator_place_stage(GAME, false, NOW));
    check_note(false);
    CHECK(!emulator_place_find(GAME).found);
    write_neighbor(20);

    uint32_t id = note->id[0];
    for (int i = 1; i <= 4; i++) {
        snprintf(situation, sizeof(situation), "place %d", i);
        keep_place(i, NOW + i, -1);
        emulator_place_t place = emulator_place_find(GAME);
        CHECK(place.found && place.when == NOW + i);
        // The next start gives the emulator the same file, with what is in it
        CHECK(emulator_place_stage(GAME, true, NOW));
        check_note(true);
        CHECK(note->id[0] == id);
        uint32_t at = 0x1000 + SECTOR * (i & 1 ? 1 : 1 + SLOT_SECTORS);
        CHECK(((slot_t *) (cart + at))->count == (uint32_t) (i) && cart[at + SECTOR] == i && cart[at + PLACE_SIZE + SECTOR - 1] == i);
        cases++;
    }
    // The power goes off while the next one is written
    for (int sectors = 0; sectors < SLOT_SECTORS; sectors += 61) {
        keep_place(5, NOW + 5, sectors);
        emulator_place_t place = emulator_place_find(GAME);
        CHECK(place.found && place.when == NOW + 4);
        cases++;
    }
    CHECK(!emulator_place_find("another").found);
    for (int i = 1; i < 8; i += 2) {
        check_neighbor(i);
    }
    check_neighbor(20);

    // Each player has their own
    folder = "sd:/menu/players/A - player K3F9Z/suspended";
    CHECK(!emulator_place_find(GAME).found);
    folder = "sd:/menu/suspended";

    // Not with another cartridge
    is_sc64 = false;
    CHECK(!emulator_place_find(GAME).found && !emulator_place_stage(GAME, false, NOW));
    is_sc64 = true;

    // Too short: another one is made. Nothing of a file that isn't one is used
    char path[PATH_LENGTH];
    CHECK(get_path(GAME, "place", path) && file_save(path, "short", 5));
    CHECK(!emulator_place_find(GAME).found && emulator_place_stage(GAME, false, NOW));
    check_note(false);
    CHECK(note->id[0] != id && !emulator_place_find(GAME).found);
}

/** Power goes off, a write fails or a read fails while the file is made or read. The game starts without it at worst. */
static void test_faults (int type, int cluster) {
    static uint8_t before[CARD_SECTORS * SECTOR];
    for (int kind = 0; kind < 3; kind++) {
        for (int at = 0; ; at += at < 60 ? 1 : 37) {
            snprintf(situation, sizeof(situation), "fault %d at %d", kind, at);
            format(type, cluster);
            write_neighbor(1);
            write_neighbor(2);
            memcpy(before, card, (size_t) (card_sectors) * SECTOR);
            writes = reads = 0;
            *(kind == 0 ? &writes_until_cut : kind == 1 ? &fail_write : &fail_read) = at;
            bool ok = emulator_place_stage(GAME, false, NOW);
            bool reached = kind == 2 ? reads > at : writes >= at + (kind == 1);
            writes_until_cut = fail_write = fail_read = -1;
            power = true;
            if (ok) {
                check_note(false);
            } else {
                CHECK(note->mark == 0);
            }
            CHECK(f_mount(&fs, "", 1) == FR_OK);
            check_neighbor(1);
            check_neighbor(2);
            CHECK(!emulator_place_find(GAME).found);
            CHECK(emulator_place_stage(GAME, false, NOW));
            check_note(false);
            keep_place(7, NOW, -1);
            CHECK(emulator_place_find(GAME).found);
            check_neighbor(1);
            check_neighbor(2);
            cases++;
            if (!reached) {
                break;
            }
        }
    }
}

int main (void) {
    static const struct { int format, cluster; } formats[] = { { FM_FAT, 512 }, { FM_FAT, 4096 }, { FM_EXFAT, 4096 }, { FM_FAT32, 512 } };
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        card_sectors = formats[i].format == FM_FAT32 ? 72000 : 5000;
        format(formats[i].format, formats[i].cluster);
        test_place();
        if (card_sectors < 10000) {
            test_faults(formats[i].format, formats[i].cluster);
        }
    }
    // A full card
    card_sectors = 700;
    format(FM_FAT, 512);
    CHECK(!emulator_place_stage(GAME, false, NOW) && note->mark == 0);
    CHECK(file_is_missing("sd:/menu/suspended/GAME-0000000000000000.tmp"));
    printf("%d cases\n", cases);
    return 0;
}
