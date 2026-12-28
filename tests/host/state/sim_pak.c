#include "host.h"
#include "libdragon.h"
#include "libdragon/pak_detect.h"
#include "menu/pak_image.h"
#include "sim_pak.h"

sim_pak_t sim[4];
int sim_commands;
int sim_writes;
int sim_bad_every;
int sim_action_at = -1;
void (*sim_action) (void);
int sim_cut_after = -1;
jmp_buf sim_power_cut;

static bool power_is_cut (void) {
    return sim_cut_after >= 0 && sim_cut_after-- == 0;
}

static void cut_rename (void) {
    if (power_is_cut()) {
        longjmp(sim_power_cut, 1);
    }
}

void sim_reset (void) {
    memset(sim, 0, sizeof(sim));
    sim_commands = sim_writes = sim_bad_every = 0;
    sim_action_at = sim_cut_after = -1;
    rename_hook = cut_rename;
}

void sim_insert (int port, int banks) {
    sim[port].type = JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK;
    sim[port].banks = banks;
    sim[port].bank = 0;
    sim[port].no_select = false;
    sim[port].switches = 0;
    for (int i = 0; i < banks * BANK; i++) {
        sim[port].data[i] = rand();
    }
}

void joypad_poll (void) {}
uint32_t exception_reset_time (void) { return 0; }
uint64_t get_ticks_us (void) { static uint64_t now; return now += 1000; }
joypad_accessory_type_t joypad_get_accessory_type (joypad_port_t port) { return sim[port].type; }
void pak_detect_set_switching (int port, bool switching) { sim[port].switches = switching ? 1 : -1; }

/** Like joypad_accessory.patch: the ID says it, or without one a test does. */
bool cpak_supports_bankswitching (joypad_port_t port) {
    if (sim[port].switches != 0) {
        return sim[port].switches > 0;
    }
    int banks = pak_image_banks(sim[port].data);
    return banks > 0 ? banks > 1 : !sim[port].no_select;
}

static int start_command (int port) {
    sim_commands++;
    if (sim_action_at >= 0 && sim_action_at-- == 0) {
        sim_action();
    }
    if (sim[port].type != JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK) {
        return JOYBUS_ACCESSORY_IO_STATUS_NO_PAK;
    }
    return sim_bad_every && sim_commands % sim_bad_every == 0 ? JOYBUS_ACCESSORY_IO_STATUS_BAD_CRC : JOYBUS_ACCESSORY_IO_STATUS_OK;
}

static uint8_t *get_block (int port, uint16_t address) {
    return sim[port].data + (sim[port].bank * BANK) + address;
}

int joybus_accessory_read (int port, uint16_t address, uint8_t *data) {
    int status = start_command(port);
    if (status == JOYBUS_ACCESSORY_IO_STATUS_OK) {
        CHECK(address < BANK && address % 32 == 0);
        memcpy(data, get_block(port, address), 32);
    }
    return status;
}

int joybus_accessory_write (int port, uint16_t address, const uint8_t *data) {
    int status = start_command(port);
    if (status != JOYBUS_ACCESSORY_IO_STATUS_OK) {
        return status;
    }
    if (address == 0x8000 && !sim[port].no_select) {
        // Only as many address lines as the pak has.
        sim[port].bank = data[0] % sim[port].banks;
        return status;
    }
    address %= 0x8000;
    CHECK(address < BANK && address % 32 == 0);
    sim_writes++;
    if (power_is_cut()) {
        memcpy(get_block(port, address), data, 16);
        longjmp(sim_power_cut, 1);
    }
    if (!sim[port].dead) {
        memcpy(get_block(port, address), data, 32);
    }
    return status;
}
