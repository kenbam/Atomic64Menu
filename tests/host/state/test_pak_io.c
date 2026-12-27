#include "host.h"
#include "libdragon.h"
#include "menu/pak_image.h"
#include "menu/pak_io.h"
#include "menu/rom_info.h"
#include "sim_pak.h"

static uint8_t now[4 * BANK];
static uint8_t wanted[4 * BANK];

static const uint8_t **get_pages (void) {
    static const uint8_t *pages[4 * PAK_BANK_PAGES];
    pak_io_set_pages(pages, wanted, 4 * PAK_BANK_PAGES);
    return pages;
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

int main (void) {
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
        CHECK(pak_io_write(0, get_pages(), now, banks, PAK_LABEL_LAST, NULL, NULL) == PAK_OK);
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
        CHECK(pak_io_write(0, get_pages(), now, 1, PAK_LABEL_LAST, NULL, NULL) != PAK_OK);
    }

    // Another pak since it was read: nothing gets written.
    sim_reset();
    sim_insert(0, 1);
    CHECK(read_all(1) == PAK_OK);
    sim_insert(0, 1);
    CHECK(pak_io_write(0, get_pages(), now, 1, PAK_LABEL_LAST, NULL, NULL) == PAK_ERR_CHANGED && sim_writes == 0);

    // An empty battery.
    CHECK(read_all(1) == PAK_OK);
    sim[0].dead = true;
    CHECK(pak_io_write(0, get_pages(), now, 1, PAK_LABEL_LAST, NULL, NULL) == PAK_ERR_WRITE);
    return 0;
}
