#include "host.h"
#include "libdragon.h"
#include "menu/pak_image.h"
#include "menu/pak_io.h"
#include "menu/rom_info.h"
#include "sim_pak.h"

static uint8_t now[4 * BANK];
static uint8_t wanted[4 * BANK];
static uint8_t other[4 * BANK];

static const uint8_t *get_current (void *context, int bank) { return now + (bank * BANK); }

static int swap_before_bank = -1;

static pak_err_t get_wanted (void *context, int bank, const uint8_t *current, const uint8_t **pages) {
    if (bank == swap_before_bank) {
        sim_insert(0, 4);
        memcpy(other, sim[0].data, sizeof(other));
    }
    pak_io_set_pages(pages, wanted + (bank * BANK), PAK_BANK_PAGES);
    return PAK_OK;
}

static pak_err_t write_all (int banks) {
    pak_banks_t source = { .get_current = get_current, .get_wanted = get_wanted };
    return pak_io_write_banks(0, now, banks, &source, PAK_LABEL_LAST, NULL, NULL);
}

bool rom_info_get_stable_id (const rom_info_t *rom_info, char *out, size_t out_len) { return false; }
bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) { return false; }

static pak_err_t read_all (int banks) {
    memset(now, 0xAA, sizeof(now));
    return pak_io_read(0, 0, banks * PAK_BANK_PAGES, now, NULL, NULL);
}

static void remove_pak (void) { sim[0].type = JOYPAD_ACCESSORY_TYPE_NONE; }
static void swap_pak (void) { sim_insert(0, sim[0].banks); }
static void unplug_controller (void) {
    // The controller is gone but nobody noticed yet, and every read gives zeros.
    memset(sim[0].data, 0, sizeof(sim[0].data));
    sim[0].dead = true;
}

/** Another pak goes in just between two banks. Nothing is written to it. */
static void test_swap_between_banks (void) {
    for (swap_before_bank = 1; swap_before_bank < 4; swap_before_bank++) {
        sim_reset();
        sim_insert(0, 4);
        memcpy(now, sim[0].data, sizeof(now));
        for (size_t i = 0; i < sizeof(wanted); i++) {
            wanted[i] = ~now[i];
        }
        CHECK(write_all(4) == PAK_ERR_WRITE && memcmp(sim[0].data, other, sizeof(other)) == 0);
    }
    swap_before_bank = -1;
}

/** The ID can name more or fewer banks than there are, and some paks take a bank selection for a write to the first block. */
static void test_count_formatted (void) {
    static const uint8_t serial[24] = "SERIAL";
    for (int banks = 1; banks <= 4; banks *= 2) {
        for (int named = 1; named <= 4; named *= 2) {
            for (int no_select = 0; no_select <= (banks == 1); no_select++) {
                for (int label = 0; label < 3; label++) {
                    sim_reset();
                    sim_insert(0, banks);
                    sim[0].no_select = no_select;
                    pak_image_format(sim[0].data, named, serial);
                    memset(sim[0].data, label == 0 ? 0 : label == 1 ? 0xFF : 0x5A, 32);
                    memcpy(now, sim[0].data, sizeof(now));
                    int count;
                    CHECK(pak_io_count_banks(0, &count) == PAK_OK && count == banks && sim[0].bank == 0);
                    // The first block is only lost if the ID of such a pak names banks that it doesn't have.
                    int from = no_select && named > 1 ? 32 : 0;
                    CHECK(memcmp(now + from, sim[0].data + from, (banks * BANK) - from) == 0);
                    CHECK(cpak_supports_bankswitching(0) == !no_select);
                }
            }
        }
    }
}

/** A large pak that is formatted as a small one was put in again. Its other banks can't be told from the first. */
static void test_banks_not_known (void) {
    static const uint8_t serial[24] = "SERIAL";
    sim_reset();
    sim_insert(0, 4);
    pak_image_format(sim[0].data, 1, serial);
    memcpy(now, sim[0].data, sizeof(now));
    CHECK(write_all(4) == PAK_ERR_CHANGED && sim_commands == 0);
}

int main (void) {
    test_count_formatted();
    test_banks_not_known();
    for (int banks = 1; banks <= 4; banks *= 2) {
        sim_reset();
        sim_insert(0, banks);
        sim_bad_every = 7;
        CHECK(read_all(banks) == PAK_OK && memcmp(now, sim[0].data, banks * BANK) == 0 && sim[0].bank == 0);

        // Only what is different gets written.
        memcpy(wanted, now, sizeof(now));
        for (int i = 0; i < 50; i++) {
            wanted[rand() % (banks * BANK)] ^= 0x10;
        }
        sim_writes = 0;
        CHECK(write_all(banks) == PAK_OK);
        CHECK(memcmp(wanted, sim[0].data, banks * BANK) == 0 && sim_writes <= 50 && sim[0].bank == 0);

        int count;
        memcpy(now, sim[0].data, sizeof(now));
        CHECK(pak_io_count_banks(0, &count) == PAK_OK && count == banks);
        CHECK(memcmp(now, sim[0].data, banks * BANK) == 0 && sim[0].bank == 0);
    }

    // No pak, a Rumble Pak, a pak that fails every time.
    sim_reset();
    CHECK(read_all(1) == PAK_ERR_MISSING);
    sim[0].type = JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK;
    CHECK(read_all(1) == PAK_ERR_MISSING && sim_commands == 0);
    sim_insert(0, 1);
    sim[0].no_select = true;        // Selecting a bank is a write
    sim_bad_every = 1;
    CHECK(read_all(1) == PAK_ERR_READ);

    // Something happens to the pak halfway.
    void (*const actions[]) (void) = { remove_pak, swap_pak, unplug_controller };
    const pak_err_t read_errors[] = { PAK_ERR_MISSING, PAK_ERR_CHANGED, PAK_ERR_CHANGED };
    for (int i = 0; i < 3; i++) {
        sim_reset();
        sim_insert(0, 1);
        sim_action = actions[i];
        sim_action_at = 500;
        CHECK(read_all(1) == read_errors[i]);
        sim_reset();
        sim_insert(0, 1);
        CHECK(read_all(1) == PAK_OK);
        for (int n = 0; n < BANK; n++) {
            wanted[n] = ~now[n];
        }
        sim_action_at = 500;
        CHECK(write_all(1) != PAK_OK);
    }

    // Another pak since it was read: nothing gets written.
    sim_reset();
    sim_insert(0, 1);
    CHECK(read_all(1) == PAK_OK);
    sim_insert(0, 1);
    CHECK(write_all(1) == PAK_ERR_CHANGED && sim_writes == 0);

    test_swap_between_banks();

    // An empty battery.
    CHECK(read_all(1) == PAK_OK);
    sim[0].dead = true;
    CHECK(write_all(1) == PAK_ERR_WRITE);
    return 0;
}
