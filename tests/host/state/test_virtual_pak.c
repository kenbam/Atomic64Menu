#include <setjmp.h>
#include <sys/stat.h>

#include "host.h"
#include "libdragon.h"
#include "menu/virtual_pak.h"
#include "utils/cpakfs_utils.h"

#define PAK_SIZE    32768
#define NO_CUT      (-1)
#define SLOT_FILE   "./menu/virtual_paks/GAME/slot01.pak"

// A simulated Controller Pak. The console loses power after cut_after more bytes are written to it.
static uint8_t pak[PAK_SIZE];
static bool pak_inserted = true;
static int cut_after = NO_CUT;
static jmp_buf power_cut;

void joypad_poll (void) {}
bool has_cpak (int controller) { return controller == 0 && pak_inserted; }
int cpak_probe_banks (joypad_port_t port) { return pak_inserted ? 1 : -1; }
int cpakfs_unmount (joypad_port_t port) { return 0; }
uint64_t get_ticks_us (void) { return 1234; }

int cpak_read (joypad_port_t port, uint8_t bank, uint16_t address, void *buffer, size_t length) {
    memcpy(buffer, pak + address, length);
    return length;
}

int cpak_write (joypad_port_t port, uint8_t bank, uint16_t address, const void *buffer, size_t length) {
    if (cut_after != NO_CUT && (size_t)cut_after < length) {
        memcpy(pak + address, buffer, cut_after);
        longjmp(power_cut, 1);
    }
    memcpy(pak + address, buffer, length);
    return length;
}

int cpakfs_format (joypad_port_t port, bool keep) {
    memset(pak, 0xF0, sizeof(pak));
    return 0;
}

bool directory_create (char *path) {
    char command[600];
    snprintf(command, sizeof(command), "mkdir -p '%s'", path);
    return system(command) != 0;
}

bool rom_info_get_stable_id (const rom_info_t *rom_info, char *out, size_t out_len) {
    snprintf(out, out_len, "GAME");
    return true;
}

bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) {
    return false;
}

static bool pak_is (int value) {
    for (int i = 0; i < PAK_SIZE; i++) {
        if (pak[i] != value) {
            return false;
        }
    }
    return true;
}

static void write_slot (int value) {
    uint8_t data[PAK_SIZE];
    memset(data, value, sizeof(data));
    directory_create("./menu/virtual_paks/GAME");
    FILE *f = fopen(SLOT_FILE, "wb");
    CHECK(f && fwrite(data, 1, sizeof(data), f) == sizeof(data) && fclose(f) == 0);
}

static int slot_byte (int offset) {
    FILE *f = fopen(SLOT_FILE, "rb");
    CHECK(f && fseek(f, offset, SEEK_SET) == 0);
    int value = fgetc(f);
    fclose(f);
    return value;
}

static menu_t menu;
static char error[256];

static bool launch (void) {
    return virtual_pak_prepare_launch(&menu, error, sizeof(error), NULL);
}

int main (void) {
    virtual_pak_init("./");
    menu.load.rom_path = path_create("./game.z64");
    menu.load.rom_info.features.controller_pak = true;
    menu.load.rom_info.settings.virtual_pak_enabled = true;
    menu.load.rom_info.settings.virtual_pak_slot = 1;

    // A normal session with a new slot.
    memset(pak, 0x11, sizeof(pak));
    CHECK(launch() && pak_is(0xF0));
    pak[1000] = 0x55;
    virtual_pak_try_sync_pending();
    CHECK(pak_is(0x11) && slot_byte(1000) == 0x55 && !virtual_pak_has_pending_sync());

    // Power is lost at different points while the slot is written to the pak.
    write_slot(0x22);
    for (int bytes = 0; bytes < PAK_SIZE; bytes += PAK_SIZE / 4) {
        memset(pak, 0x11, sizeof(pak));
        cut_after = bytes;
        if (setjmp(power_cut) == 0) {
            launch();
            CHECK(!"the power cut should have happened");
        }
        cut_after = NO_CUT;
        CHECK(virtual_pak_has_pending_sync());
        virtual_pak_try_sync_pending();
        CHECK(pak_is(0x11) && slot_byte(0) == 0x22 && !virtual_pak_has_pending_sync());
    }

    // Power is lost while the player's pak is written back after a game.
    CHECK(launch() && pak_is(0x22));
    pak[2000] = 0x66;
    cut_after = 1000;
    if (setjmp(power_cut) == 0) {
        virtual_pak_try_sync_pending();
        CHECK(!"the power cut should have happened");
    }
    cut_after = NO_CUT;
    CHECK(slot_byte(2000) == 0x66);
    virtual_pak_try_sync_pending();
    CHECK(pak_is(0x11) && slot_byte(0) == 0x22 && slot_byte(2000) == 0x66 && !virtual_pak_has_pending_sync());

    // A different pak is in the controller after a power cut. It isn't touched.
    cut_after = 1000;
    if (setjmp(power_cut) == 0) {
        launch();
    }
    cut_after = NO_CUT;
    memset(pak, 0x77, sizeof(pak));
    virtual_pak_try_sync_pending();
    CHECK(pak_is(0x77) && virtual_pak_has_pending_sync() && !launch());
    memset(pak, 0x11, sizeof(pak));
    virtual_pak_try_sync_pending();
    CHECK(!virtual_pak_has_pending_sync());

    // The card is full: don't start, and leave the pak alone.
    fill_card("./menu/virtual_pak_session.ini");
    CHECK(!launch() && pak_is(0x11));
    remove("./menu/virtual_pak_session.ini.tmp");

    path_free(menu.load.rom_path);
    return 0;
}
