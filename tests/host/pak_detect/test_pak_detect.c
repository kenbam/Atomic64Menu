// Finds out what is in a controller with joypad_accessory.c of libdragon and our patch, on a simulated Joybus.
#include <stdio.h>
#include <string.h>

#include "joybus_commands.h"
#include "joypad_internal.h"
#include "libdragon/pak_detect.h"
#include "mock.h"

#define CHECK(condition) do { if (!(condition)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)
#define BANK        0x8000
#define PORT        2

typedef enum { NOTHING, MEMORY, RUMBLE, TRANSFER, BIO, UNPLUGGED } kind_t;

static struct {
    kind_t kind;
    int banks;
    int bank;
    bool no_select;             // a write to 0x8000 goes into the first block
    uint8_t probe;              // what a Rumble Pak or Transfer Pak got at 0x8000
    uint8_t data[4 * BANK];
} pak;
static uint8_t before[sizeof(pak.data)];
static int reads, writes_to_memory, selects;
static int bad_at = -1;         // the command that has a transfer error
static int bad_every;
static int misread;             // so many reads give zeros without an error
static int act_at = -1;         // calls act before this command
static void (*act) (void);
static bool act_when_sent;      // or right after it was sent

// The library
volatile joypad_device_hot_t joypad_devices_hot[JOYPAD_PORT_COUNT];
volatile joypad_accessory_t joypad_accessories_hot[JOYPAD_PORT_COUNT];
const joypad_accessory_library_vtable_t *__joypad_accessory_vtable;
bool __joypad_is_initialized (void) { return true; }
void __joypad_gcn_controller_rumble_toggle (joypad_port_t port, bool active) {}
extern inline void joybus_exec_cmd (int port, size_t send_len, size_t recv_len, const void *send_data, void *recv_data);
void joybus_exec (const void *input, void *output) { abort(); }
void __rand (void *data, size_t size) { for (size_t i = 0; i < size; i++) { ((uint8_t *)data)[i] = rand(); } }

static uint32_t reset_time;
uint32_t exception_reset_time (void) { return reset_time; }

static timer_link_t timer;
timer_link_t *new_timer_context (int ticks, int flags, void (*callback) (int ovfl, void *ctx), void *ctx) {
    timer = (timer_link_t) { .callback = callback, .ctx = ctx };
    return &timer;
}
void restart_timer (timer_link_t *link) { link->running = true; }
void stop_timer (timer_link_t *link) { link->running = false; }

static uint64_t block[JOYBUS_BLOCK_SIZE / 8];
static joybus_callback_t callback;
static void *callback_ctx;
void joybus_exec_async (const void *input, joybus_callback_t new_callback, void *ctx) {
    CHECK(!callback);
    memcpy(block, input, sizeof(block));
    callback = new_callback;
    callback_ctx = ctx;
}

static void read_block (uint16_t address, uint8_t *data) {
    memset(data, 0, 32);
    if (pak.kind == MEMORY && (address < BANK || pak.no_select)) {
        memcpy(data, pak.data + (pak.bank * BANK) + (address % BANK), 32);
    } else if (pak.kind == RUMBLE && (address & 0xF000) == 0x8000) {
        memset(data, pak.probe == 0x80 ? 0x80 : 0, 32);
    } else if (pak.kind == TRANSFER && (address & 0xF000) == 0x8000) {
        memset(data, pak.probe == 0x84 ? 0x84 : 0, 32);
    } else if (pak.kind == BIO) {
        memset(data, 0x81, 32);
    }
}

static void write_block (uint16_t address, const uint8_t *data) {
    if (pak.kind == NOTHING || pak.kind == UNPLUGGED) {
        return;
    }
    if (address < BANK) {
        writes_to_memory++;
    } else {
        selects++;
    }
    if (pak.kind != MEMORY) {
        pak.probe = address == 0x8000 ? data[0] : pak.probe;
    } else if (address < BANK || pak.no_select) {
        memcpy(pak.data + (pak.bank * BANK) + (address % BANK), data, 32);
    } else if (address == 0x8000) {
        pak.bank = data[0] % pak.banks;
    }
}

/** The pak answers one command. */
static void answer (int number) {
    uint8_t *bytes = (uint8_t *)block + PORT + JOYBUS_COMMAND_METADATA_SIZE;
    bool bad = number == bad_at || (bad_every && number % bad_every == 0);
    uint8_t crc;
    uint8_t *reply;
    if (bytes[0] == JOYBUS_COMMAND_ID_N64_ACCESSORY_READ) {
        joybus_cmd_n64_accessory_read_port_t *cmd = (void *)bytes;
        reads++;
        read_block(cmd->send.addr_checksum & 0xFFE0, cmd->recv.data);
        if (reads <= misread) {
            memset(cmd->recv.data, 0, sizeof(cmd->recv.data));
        }
        crc = joybus_accessory_calculate_data_crc(cmd->recv.data);
        cmd->recv.data[5] ^= bad;
        reply = &cmd->recv.data_crc;
    } else {
        joybus_cmd_n64_accessory_write_port_t *cmd = (void *)bytes;
        CHECK(bytes[0] == JOYBUS_COMMAND_ID_N64_ACCESSORY_WRITE);
        if (!bad) {
            write_block(cmd->send.addr_checksum & 0xFFE0, cmd->send.data);
        }
        crc = joybus_accessory_calculate_data_crc(cmd->send.data);
        reply = &cmd->recv.data_crc;
        crc ^= bad;
    }
    *reply = pak.kind == UNPLUGGED ? 0 : pak.kind == NOTHING ? (uint8_t)~crc : crc;
}

/** @return int Number of commands */
static int detect (void) {
    volatile joypad_accessory_t *accessory = &joypad_accessories_hot[PORT];
    reads = writes_to_memory = selects = 0;
    accessory->type = JOYPAD_ACCESSORY_TYPE_NONE;
    joypad_accessory_detect_async(PORT);
    int count = 0;
    while (callback || timer.running) {
        CHECK(count < 100);
        if (!callback) {
            timer.running = false;
            timer.callback(0, timer.ctx);
            continue;
        }
        if (count == act_at && !act_when_sent) {
            act();
        }
        answer(count);
        if (count == act_at && act_when_sent) {
            act();
        }
        count++;
        joybus_callback_t now = callback;
        callback = NULL;
        now(block, callback_ctx);
    }
    CHECK(accessory->state == JOYPAD_ACCESSORY_STATE_IDLE);
    return count;
}

static joypad_accessory_type_t type (void) { return joypad_accessories_hot[PORT].type; }
static bool is_unchanged (void) { return memcmp(before, pak.data, sizeof(before)) == 0; }

static void insert (kind_t kind, int banks) {
    joypad_accessory_reset(PORT);
    pak.kind = kind;
    pak.banks = banks;
    pak.bank = 0;
    pak.no_select = false;
    pak.probe = 0;
    for (size_t i = 0; i < sizeof(pak.data); i++) {
        pak.data[i] = rand();
    }
    memcpy(before, pak.data, sizeof(before));
    bad_at = act_at = -1;
    bad_every = 0;
    misread = 0;
}

static const int id_offsets[] = { 0x20, 0x60, 0x80, 0xC0 };

/** Writes the IDs whose bits are set in copies, and breaks one bit in the others. */
static void put_id (uint8_t *data, int banks, int copies) {
    uint8_t id[32];
    for (int i = 0; i < 32; i++) {
        id[i] = rand();
    }
    id[26] = banks;
    uint16_t sum = 0;
    for (int i = 0; i < 28; i += 2) {
        sum += (id[i] << 8) | id[i + 1];
    }
    uint16_t second = 0xFFF2 - sum;
    id[28] = sum >> 8;
    id[29] = sum;
    id[30] = second >> 8;
    id[31] = second;
    for (int i = 0; i < 4; i++) {
        uint8_t *copy = data + id_offsets[i];
        memcpy(copy, id, 32);
        if (!(copies & (1 << i))) {
            copy[rand() % 32] ^= 1 << (rand() % 8);
        }
    }
}

static void insert_formatted (int banks, int copies, bool no_select) {
    insert(MEMORY, banks);
    pak.no_select = no_select;
    put_id(pak.data, banks, copies);
    memcpy(before, pak.data, sizeof(before));
}

/** One ID that is right is enough, and nothing at all is written then. */
static void test_formatted (void) {
    for (int banks = 1; banks <= 4; banks++) {
        for (int copies = 1; copies < 16; copies++) {
            for (int no_select = 0; no_select <= (banks == 1); no_select++) {
                insert_formatted(banks, copies, no_select);
                int commands = detect();
                CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && is_unchanged());
                CHECK(writes_to_memory == 0 && selects == 0 && commands == reads && reads == __builtin_ctz(copies) + 1);
                CHECK(joypad_controller_pak_supports_bankswitching(PORT) == (banks > 1));
            }
        }
    }
    pak_detect_set_switching(PORT, false);
    CHECK(!joypad_controller_pak_supports_bankswitching(PORT));
}

/** Any wrong bit of an ID is noticed. */
static void test_wrong_bits (void) {
    for (int bit = 0; bit < 256; bit++) {
        insert_formatted(1, 15, false);
        for (int i = 0; i < 4; i++) {
            pak.data[id_offsets[i] + (bit / 8)] ^= 1 << (bit % 8);
        }
        memcpy(before, pak.data, sizeof(before));
        detect();
        CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && writes_to_memory == 2 && is_unchanged());
    }
}

/** Only a test finds a pak without an ID. It has the same contents after it. */
static void test_unformatted (void) {
    for (int banks = 1; banks <= 4; banks *= 2) {
        for (int no_select = 0; no_select <= (banks == 1); no_select++) {
            insert(MEMORY, banks);
            pak.no_select = no_select;
            int commands = detect();
            CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && is_unchanged() && pak.bank == 0);
            CHECK(writes_to_memory == 2 && joypad_controller_pak_supports_bankswitching(PORT) == !no_select);
            printf("unformatted, %d banks%s: %d commands, %d writes to memory, %d to 0x8000\n",
                banks, no_select ? ", no bank selection" : "", commands, writes_to_memory, selects);
        }
    }
}

/** A game left another bank selected. */
static void test_other_bank (void) {
    insert_formatted(4, 15, false);
    pak.bank = 3;
    detect();
    CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && writes_to_memory == 0 && is_unchanged() && pak.bank == 0);
    CHECK(joypad_controller_pak_supports_bankswitching(PORT));

    // The first block of bank 0 is often empty, as if the selection had landed there.
    insert_formatted(4, 15, false);
    memset(pak.data, 0, 32);
    memcpy(before, pak.data, sizeof(before));
    pak.bank = 2;
    detect();
    CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && writes_to_memory == 0 && is_unchanged() && pak.bank == 0);
    CHECK(joypad_controller_pak_supports_bankswitching(PORT));

    // Each bank has an ID. Nothing is written, so the bank stays, and pak_io_select_first_bank() is for the rest.
    for (int bank = 0; bank < 4; bank++) {
        insert(MEMORY, 4);
        for (int i = 0; i < 4; i++) {
            put_id(pak.data + (i * BANK), 1, 15);
        }
        memcpy(before, pak.data, sizeof(before));
        pak.bank = bank;
        CHECK(detect() == 1 && type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && is_unchanged() && pak.bank == bank);
        CHECK(!joypad_controller_pak_supports_bankswitching(PORT));
    }
}

/** The first time, the IDs were read wrong. The selection of the bank lands in the first block then. */
static void test_misread (void) {
    for (int banks = 1; banks <= 4; banks *= 4) {
        for (int no_select = 0; no_select < 2; no_select++) {
            insert_formatted(banks, 15, no_select && banks == 1);
            misread = 4;
            detect();
            CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && is_unchanged() && pak.bank == 0);
            CHECK(joypad_controller_pak_supports_bankswitching(PORT) == (banks > 1));
            CHECK(writes_to_memory == pak.no_select);
        }
    }
}

/** A game broke the IDs of a virtual pak. */
static void test_marker (void) {
    for (int bank = 0; bank < 4; bank += 3) {
        insert(MEMORY, 4);
        memcpy(pak.data, PAK_MARKER_TEXT, sizeof(PAK_MARKER_TEXT));
        memcpy(before, pak.data, sizeof(before));
        pak.bank = bank;
        detect();
        CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && writes_to_memory == 0 && is_unchanged() && pak.bank == 0);
        CHECK(bank > 0 || selects == 0);
    }
}

static void test_others (void) {
    static const struct { kind_t kind; joypad_accessory_type_t type; } others[] = {
        { NOTHING, JOYPAD_ACCESSORY_TYPE_NONE }, { RUMBLE, JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK },
        { TRANSFER, JOYPAD_ACCESSORY_TYPE_TRANSFER_PAK }, { BIO, JOYPAD_ACCESSORY_TYPE_BIO_SENSOR },
    };
    for (int i = 0; i < 4; i++) {
        for (int on = 0; on < 2; on++) {
            insert(others[i].kind, 1);
            pak.probe = on ? 0x84 : 0;      // A game left the Transfer Pak on
            int commands = detect();
            CHECK(type() == others[i].type);
            CHECK(others[i].kind != TRANSFER || pak.probe == 0xFE);
            printf("accessory %d: %d commands\n", others[i].type, commands);
        }
    }

    // A Controller Pak takes the place of a Rumble Pak. Reset must not write to it to stop the motor.
    insert(RUMBLE, 1);
    detect();
    CHECK(joypad_devices_hot[PORT].rumble_method == JOYPAD_RUMBLE_METHOD_N64_RUMBLE_PAK);
    insert_formatted(1, 15, true);
    detect();
    CHECK(type() == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK && joypad_devices_hot[PORT].rumble_method == JOYPAD_RUMBLE_METHOD_NONE);
}

static void pull_out (void) { pak.kind = NOTHING; }
static void unplug (void) { pak.kind = UNPLUGGED; }
static void unplug_noticed (void) { pak.kind = UNPLUGGED; joypad_accessory_reset(PORT); }

#define SORTS   6
static void insert_sort (int sort) {
    switch (sort) {
        case 0: insert_formatted(1, 15, false); break;
        case 1: insert_formatted(4, 8, false); break;
        case 2: insert(MEMORY, 4); break;
        case 3: insert(MEMORY, 1); pak.no_select = true; break;
        case 4: insert(RUMBLE, 1); break;
        case 5: insert(TRANSFER, 1); break;
    }
}

/** Pulled out at every step, and put in again. */
static void test_pulled_out (void) {
    void (*const actions[]) (void) = { pull_out, unplug, unplug_noticed };
    for (int sort = 0; sort < SORTS; sort++) {
        insert_sort(sort);
        int commands = detect();
        joypad_accessory_type_t right = type();
        for (int i = 0; i < 6; i++) {
            for (int at = 0; at < commands; at++) {
                insert_sort(sort);
                kind_t kind = pak.kind;
                act = actions[i / 2];
                act_when_sent = i % 2;
                act_at = at;
                detect();
                CHECK(sort > 1 || (writes_to_memory == 0 && is_unchanged()));
                CHECK(memcmp(before + 32, pak.data + 32, sizeof(before) - 32) == 0);
                CHECK(i != 0 || type() == JOYPAD_ACCESSORY_TYPE_NONE);
                act_at = -1;
                joypad_accessory_reset(PORT);
                pak.kind = kind;
                detect();
                CHECK(type() == right);
            }
        }
    }
    act_when_sent = false;
}

static void test_errors (void) {
    for (int sort = 0; sort < SORTS; sort++) {
        insert_sort(sort);
        int commands = detect();
        joypad_accessory_type_t right = type();
        for (int at = 0; at < commands; at++) {
            insert_sort(sort);
            bad_at = at;
            CHECK(detect() == commands + 1 && type() == right && (pak.kind != MEMORY || is_unchanged()));
            CHECK(sort > 1 || writes_to_memory == 0);
        }
        for (int every = 3; every < 6; every++) {
            insert_sort(sort);
            bad_every = every;
            detect();
            CHECK(type() == right && (pak.kind != MEMORY || is_unchanged()));
        }
        // Nothing can be read: it gives up before the first write.
        insert_sort(sort);
        bad_every = 1;
        CHECK(detect() == 3 && type() == JOYPAD_ACCESSORY_TYPE_NONE && writes_to_memory + selects == 0);
        CHECK(joypad_accessories_hot[PORT].error == JOYPAD_ACCESSORY_ERROR_CHECKSUM);
    }
}

static void press_reset (void) { reset_time = 1; }

static void test_reset (void) {
    for (int at = 0; at < 4; at++) {
        insert_formatted(1, 8, false);
        act = press_reset;
        act_at = at;
        detect();
        CHECK(is_unchanged() && writes_to_memory + selects == 0);
        reset_time = 0;
    }
}

int main (void) {
    test_formatted();
    test_wrong_bits();
    test_unformatted();
    test_other_bank();
    test_misread();
    test_marker();
    test_others();
    test_pulled_out();
    test_errors();
    test_reset();
    return 0;
}
