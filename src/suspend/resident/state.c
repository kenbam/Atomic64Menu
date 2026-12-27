/**
 * @file state.c
 * @brief Suspends a game, and brings a suspended one back
 * @ingroup suspend
 *
 * Runs at a clean moment, see stub.S, in the memory that the panel uses at other times. A new state only goes to
 * cartridge memory. The menu writes it to the SD card, and checks it before it starts the game again.
 */

#include <stddef.h>
#include <string.h>

#include "arm.h"
#include "cart.h"
#include "config.h"
#include "hardware.h"
#include "menu_start.h"
#include "rcp_state.h"
#include "screen.h"
#include "state_format.h"

#define MEMORY                  (0x80000000)
#define STATE_CART(offset)      (STATE_CART_ADDRESS + (offset))
#define STATE_MEMORY_CART(address)  STATE_CART(STATE_MEMORY_OFFSET + PHYSICAL_ADDRESS(address))
#define LOW_CODE_KEPT           (0xFFFFFFFF)    // KEPT in ipl3_words.h

#define DCACHE_SIZE             (8 * 1024)
#define DCACHE_LINE             (16)
#define INDEX_WRITE_BACK_INVALIDATE_D   "0x01"
#define HIT_INVALIDATE_D        "0x11"
#define HIT_INVALIDATE_I        "0x10"
#define HIT_WRITE_BACK_D        "0x19"

#define MESSAGE_MS              (4000)

/** Tells the linker script which of the two this is. */
const uint32_t state_is_new = STATE_IS_NEW;

/* In the memory of the game */
extern uint32_t move_vector[], stub[], transfer[], watch[];
extern uint32_t saved_dram_addr, saved_cart_addr;
extern volatile uint32_t suspend_mode, suspend_tries;
extern uint64_t saved_t0, saved_t1, saved_t2;

/* cpu_state.S */
uint32_t fpu_save(uint64_t registers[32]);
void fpu_load(const uint64_t registers[32], uint32_t fpu_status, uint32_t status);
void tlb_save(uint32_t entries[32][4]);
void tlb_load(const uint32_t entries[32][4], uint32_t entry_hi);

/** Borrowed from the game. */
typedef struct {
    uint8_t code[STATE_MORE_SIZE];
    union {
        state_header_t header;
        uint8_t header_space[STATE_HEADER_SIZE];
    };
    uint32_t buffer[(SCRATCH_SIZE - STATE_MORE_SIZE - STATE_HEADER_SIZE) / sizeof(uint32_t)];
} scratch_t;

_Static_assert(sizeof(scratch_t) == SCRATCH_SIZE, "scratch");
#define scratch                 ((scratch_t *) (SCRATCH_ADDRESS))
#define BUFFER_SIZE             (sizeof(scratch->buffer))

/** For functions that only run after load_more_code(). */
#define MORE                    __attribute__((section(".more"), noinline))

static bool shows_message;


#define CACHE_LINES(operation, start, size) \
    for (uint32_t line = (uint32_t) (start), end = line + (size); line < end; line += DCACHE_LINE) { \
        asm volatile ("cache " operation ", 0(%0)" :: "r" (line) : "memory"); \
    }

static void data_cache_empty (void) {
    CACHE_LINES(INDEX_WRITE_BACK_INVALIDATE_D, MEMORY, DCACHE_SIZE);
}

static bool store_buffer (const void *buffer, uint32_t address, size_t size) {
    CACHE_LINES(HIT_WRITE_BACK_D, buffer, size);
    return cart_store((uint32_t) (buffer), address, size);
}

static bool load_buffer (void *buffer, uint32_t address, size_t size) {
    CACHE_LINES(HIT_INVALIDATE_D, buffer, size);
    return cart_load((uint32_t) (buffer), address, size);
}

static bool load_more_code (void) {
    bool loaded = load_buffer(scratch->code, STATE_MORE_CART_ADDRESS, STATE_MORE_SIZE);
    CACHE_LINES(HIT_INVALIDATE_I, scratch->code, STATE_MORE_SIZE);
    return loaded;
}

MORE static bool copy_in_cart (uint32_t from, uint32_t to, size_t size) {
    for (size_t offset = 0; offset < size; offset += BUFFER_SIZE) {
        if (!load_buffer(scratch->buffer, from + offset, BUFFER_SIZE) || !store_buffer(scratch->buffer, to + offset, BUFFER_SIZE)) {
            return false;
        }
    }
    return true;
}

static void show_message (const char *line_1, const char *line_2, const char *line_3) {
    if (shows_message) {
        screen_draw_text(1, line_1, false);
        screen_draw_text(3, line_2, false);
        screen_draw_text(4, line_3, false);
    }
}

/** The last message, before the game goes on. If there is no picture to draw on, the menu says it at its next start. */
static void show_last_message (uint32_t failure, const char *line_1, const char *line_2, const char *line_3) {
    if (cart_set_writable(true)) {
        // Not tried yet, or there was less room next to the state
        shows_message = shows_message || screen_open(false);
        cart_write(FAILURE_CART_ADDRESS, shows_message ? 0 : failure);
    }
    cart_set_writable(false);
    show_message(line_1, line_2, line_3);
    if (shows_message) {
        wait_ms(MESSAGE_MS);
        screen_close();
    }
}

static void show_not_now (void) {
    show_last_message(FAILURE_NOT_SUSPENDED, "NOT POSSIBLE RIGHT NOW.", "THE GAME GOES ON.", "TRY AGAIN IN A MOMENT.");
}

static void show_cannot_go_on (void) {
    // The player didn't get to use the place, so the panel warns before it is replaced
    if (cart_set_writable(true)) {
        cart_write(PANEL_CART_ADDRESS + PANEL_CONFIG_OFFSET + offsetof(suspend_config_t, has_place), true);
    }
    cart_set_writable(false);
    show_last_message(FAILURE_GOING_ON, "THE GAME CAN NOT GO ON.", "YOUR PLACE IS STILL IN", "THE OPTIONS OF THE GAME.");
}

/** Adds up a part of the state. What is still the same in the memory of the console is compared with it. */
MORE static bool check_body (state_checksum_t *checksum, uint32_t kept_start, uint32_t kept_end, bool compare) {
    for (uint32_t offset = STATE_RSP_OFFSET; offset < STATE_SIZE; offset += BUFFER_SIZE) {
        if (!load_buffer(scratch->buffer, STATE_CART(offset), BUFFER_SIZE)) {
            return false;
        }
        state_checksum_add(checksum, scratch->buffer, BUFFER_SIZE);
        uint32_t memory = offset - STATE_MEMORY_OFFSET;
        if (compare && (offset >= STATE_MEMORY_OFFSET) && (memory < PHYSICAL_ADDRESS(SCRATCH_ADDRESS))) {
            for (size_t i = 0; i < BUFFER_SIZE / sizeof(uint32_t); i++, memory += sizeof(uint32_t)) {
                bool is_kept = (memory >= kept_start) && (memory < kept_end);
                if (!is_kept && (scratch->buffer[i] != *(uint32_t *) (MEMORY + memory))) {
                    return false;
                }
            }
        }
    }
    return true;
}

MORE static state_checksum_t get_save_checksum (void) {
    state_checksum_t checksum = { 0, 0 };
    for (uint32_t offset = 0; offset < config.save_size; offset += BUFFER_SIZE) {
        size_t size = config.save_size - offset;
        size = (size > BUFFER_SIZE) ? BUFFER_SIZE : size;
        load_buffer(scratch->buffer, config.save_address + offset, size);
        state_checksum_add(&checksum, scratch->buffer, size);
    }
    return checksum;
}

MORE static void fill_header (const uint64_t *registers, const clock_state_t *clock) {
    state_header_t *header = &scratch->header;
    memset(scratch->header_space, 0, sizeof(scratch->header_space));
    header->magic = STATE_MAGIC;
    header->version = STATE_VERSION;
    header->purpose = STATE_IS_NEW;
    header->size = STATE_SIZE;
    header->memory_size = STATE_MEMORY_SIZE;
    static const uint8_t rom_offsets[] = { 0x10, 0x14, 0x38, 0x3C };
    for (size_t i = 0; i < sizeof(rom_offsets); i++) {
        header->rom[i] = cart_read(ROM_CART_BASE + rom_offsets[i]);
    }
    for (size_t i = 0; i < sizeof(state_origin_t); i += sizeof(uint32_t)) {
        ((uint32_t *) (&header->origin))[i / sizeof(uint32_t)] = cart_read(ORIGIN_CART_ADDRESS + i);
    }
    header->save = get_save_checksum();

    header->status = READ_C0(C0_STATUS);
    header->epc = READ_C0(C0_EPC);
    header->count = clock->count;
    header->compare = clock->compare;
    header->watch = clock->watch;
    header->entry_hi = READ_C0(C0_ENTRY_HI);
    header->wired = READ_C0(C0_WIRED);
    header->vector = *move_vector;
    header->pi_dram_addr = saved_dram_addr;
    header->pi_cart_addr = saved_cart_addr;
    memcpy(header->registers, registers, sizeof(header->registers));
    header->t0 = saved_t0;
    header->t1 = saved_t1;
    header->t2 = saved_t2;
    header->fpu_status = fpu_save(header->fpu);
    tlb_save(header->tlb);
    rcp_save(header);
}

/** Stores everything, the header last. SCRATCH_ADDRESS is already stored, and so is the picture under the message. */
MORE static bool store_state (const uint64_t *registers, const clock_state_t *clock) {
    uint32_t kept_start = 0, kept_end = 0;
    if (shows_message) {
        screen_get_kept(&kept_start, &kept_end);
    }
    fill_header(registers, clock);

    for (size_t i = 0; i < STATE_RSP_SIZE / sizeof(uint32_t); i++) {
        scratch->buffer[i % (BUFFER_SIZE / sizeof(uint32_t))] = cpu_io_read((io32_t *) (SP_MEM_BASE + i * sizeof(uint32_t)));
        if (((i + 1) * sizeof(uint32_t)) % BUFFER_SIZE == 0) {
            uint32_t offset = STATE_RSP_OFFSET + (i + 1) * sizeof(uint32_t) - BUFFER_SIZE;
            if (!store_buffer(scratch->buffer, STATE_CART(offset), BUFFER_SIZE)) {
                return false;
            }
        }
    }
    if (!copy_in_cart(SC64_BUFFER_ADDRESS, STATE_MEMORY_CART(PANEL_ADDRESS), PANEL_SIZE)) {
        return false;
    }

    data_cache_empty();
    if (!cart_store(MEMORY, STATE_MEMORY_CART(0), kept_start)
        || !cart_store(kept_end, STATE_MEMORY_CART(kept_end), PHYSICAL_ADDRESS(SCRATCH_ADDRESS) - kept_end)) {
        return false;
    }

    state_header_t *header = &scratch->header;
    header->body = (state_checksum_t) { 0, 0 };
    if (!check_body(&header->body, kept_start, kept_end, true)) {
        return false;
    }
    header->header = state_header_checksum(header);
    if (!store_buffer(header, STATE_CART(0), STATE_HEADER_SIZE) || !load_buffer(scratch->buffer, STATE_CART(0), STATE_HEADER_SIZE)) {
        return false;
    }
    return memcmp(scratch->buffer, header, STATE_HEADER_SIZE) == 0;
}

/** Only returns if it failed. The game is then as before. */
static void suspend (const uint64_t *registers, const clock_state_t *clock) {
    bool failed = true;
    if (cart_set_writable(true)) {
        // An older state in there is no longer whole from here on
        cart_write(STATE_CART(0), 0);
        // The menu only looks at it if it finds no state, for example after a reset in the middle
        cart_write(FAILURE_CART_ADDRESS, FAILURE_SUSPENDING);
        shows_message = screen_open(true);
        show_message("SUSPENDING THE GAME.", "KEEP THE POWER ON.", "");
        if (!cart_is_saving() && cart_store(SCRATCH_ADDRESS, STATE_MEMORY_CART(SCRATCH_ADDRESS), SCRATCH_SIZE)) {
            failed = !load_more_code() || !store_state(registers, clock);
            if (cart_set_writable(false) && !failed && cart_select_menu()) {
                menu_start(config.tv_type);
            }
            // The game goes on, so the menu must not find a state from now
            if (cart_set_writable(true)) {
                cart_write(STATE_CART(0), 0);
            }
            load_buffer(scratch, STATE_MEMORY_CART(SCRATCH_ADDRESS), SCRATCH_SIZE);
        }
    }
    cart_set_writable(false);
    show_not_now();
}

/** The menu checked it before, but the game has been running since. */
MORE static bool check_state (void) {
    const state_header_t *header = &scratch->header;
    if (!load_buffer(&scratch->header, STATE_CART(0), STATE_HEADER_SIZE) || (header->magic != STATE_MAGIC) || (header->version != STATE_VERSION)
        || !state_checksum_is_same(header->header, state_header_checksum(header))) {
        return false;
    }
    state_checksum_t body = { 0, 0 };
    return check_body(&body, 0, 0, false) && state_checksum_is_same(header->body, body);
}

/** The code of this menu version, with what belongs to the state. Leaves out the words that games check. */
MORE static void load_low_code (const state_header_t *header) {
    static const struct { uint32_t *memory; uint32_t copy; size_t size; } pieces[] = {
        { stub, STUB_COPY_ADDRESS, STUB_MAX_SIZE },
        { watch, WATCH_COPY_ADDRESS, WATCH_MAX_SIZE },
        { transfer, TRANSFER_COPY_ADDRESS, TRANSFER_MAX_SIZE },
    };
    for (size_t i = 0; i < sizeof(pieces) / sizeof(pieces[0]); i++) {
        for (size_t offset = 0; offset < pieces[i].size; offset += sizeof(uint32_t)) {
            uint32_t word = cart_read(pieces[i].copy + offset);
            if (word != LOW_CODE_KEPT) {
                pieces[i].memory[offset / sizeof(uint32_t)] = word;
            }
        }
    }
    *move_vector = header->vector;
    saved_dram_addr = header->pi_dram_addr;
    saved_cart_addr = header->pi_cart_addr;
    saved_t0 = header->t0;
    saved_t1 = header->t1;
    saved_t2 = header->t2;
}

/** From the first line on there is no way back into the game that runs now. All that is missing afterwards is SCRATCH_ADDRESS. */
MORE static bool replace_game (uint64_t *registers, clock_state_t *clock) {
    data_cache_empty();
    if (!cart_load(MEMORY, STATE_MEMORY_CART(0), PHYSICAL_ADDRESS(SCRATCH_ADDRESS))
        || !copy_in_cart(STATE_MEMORY_CART(PANEL_ADDRESS), SC64_BUFFER_ADDRESS, PANEL_SIZE)) {
        return false;
    }
    for (size_t offset = 0; offset < STATE_RSP_SIZE; offset += BUFFER_SIZE) {
        if (!load_buffer(scratch->buffer, STATE_CART(STATE_RSP_OFFSET + offset), BUFFER_SIZE)) {
            return false;
        }
        for (size_t i = 0; i < BUFFER_SIZE / sizeof(uint32_t); i++) {
            cpu_io_write((io32_t *) (SP_MEM_BASE + offset + i * sizeof(uint32_t)), scratch->buffer[i]);
        }
    }

    const state_header_t *header = &scratch->header;
    load_low_code(header);
    memcpy(registers, header->registers, sizeof(header->registers));
    *clock = (clock_state_t) { .count = header->count, .compare = header->compare, .watch = header->watch, .timer_was_due = false };
    WRITE_C0(C0_EPC, header->epc);
    fpu_load(header->fpu, header->fpu_status, header->status);
    WRITE_C0(C0_WIRED, header->wired);
    tlb_load(header->tlb, header->entry_hi);
    rcp_load(header);
    return true;
}

static void go_on (uint64_t *registers, clock_state_t *clock) {
    bool stored = cart_set_writable(true) && cart_store(SCRATCH_ADDRESS, SCRATCH_CART_ADDRESS, SCRATCH_SIZE);
    shows_message = stored && screen_open(false);
    show_message("GOING ON WHERE YOU", "SUSPENDED THE GAME.", "");
    if (cart_set_writable(false) && stored) {
        if (load_more_code() && check_state()) {
            if (!replace_game(registers, clock) || !load_buffer(scratch, STATE_MEMORY_CART(SCRATCH_ADDRESS), SCRATCH_SIZE)) {
                // Half of each. The state is still on the SD card.
                if (cart_set_writable(true)) {
                    cart_write(FAILURE_CART_ADDRESS, FAILURE_GOING_ON);
                }
                cart_select_menu();
                menu_start(config.tv_type);
            }
            return;
        }
        load_buffer(scratch, SCRATCH_CART_ADDRESS, SCRATCH_SIZE);
    }
    show_cannot_go_on();
}

/** There was no clean moment. */
static void give_up (bool suspending) {
    shows_message = false;
    if (suspending) {
        show_not_now();
    } else {
        show_cannot_go_on();
    }
}

/** Called by entry.S. */
void panel_main (uint64_t *registers) {
    clock_state_t clock = clock_stop();
    bool suspending = (suspend_mode == MODE_SUSPEND);
    disarm();
    if (suspend_tries == NO_TRIES_LEFT) {
        give_up(suspending);
    } else if (suspending) {
        suspend(registers, &clock);
    } else {
        go_on(registers, &clock);
    }
    clock_go_on(&clock);
}
