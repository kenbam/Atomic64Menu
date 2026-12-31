/**
 * @file auto_ram.c
 * @brief Presses the buttons in a game and writes down what happens
 * @ingroup suspend
 *
 * auto_next runs in the interrupt after each controller transfer, before the exception handler of the panel looks at the buttons.
 * The panel and state.c call the rest. That must not change anything in here, because state.c compares the memory of the game.
 */

#include "auto.h"
#include "suspend/resident/cart.h"
#include "suspend/resident/hardware.h"
#include "suspend/resident/joybus.h"
#include "suspend/resident/state_format.h"

#define REGISTER(address)       ((io32_t *) (address))
#define STATUS_CART(member)     (AUTO_STATUS_ADDRESS + offsetof(auto_status_t, member))

#define BUTTON_UNUSED           (0x00400000)    // Set before the answer is there
#define STICK_LIMIT             (20)
#define OPEN_BUTTONS            (0x3010)        // Z, Start and R
#define ADDRESS_ADDED           (0x38)          // By a console, during the transfer

#define TICKS_PER_TIME          (10 * TICKS_PER_MS)
#define TAP_TICKS               (500 * TICKS_PER_MS)
#define TAP_HELD_TICKS          (100 * TICKS_PER_MS)

// Reads of the controller in the panel, 16 ms each
#define ROW_READS               (30)
#define PRESS_READS             (4)
#define LEAVE_READS             (300)           // The panel could not do it

// A game can show nothing between two scenes. Then the step comes again, for a second look.
#define EMPTY                   (1u << 31)      // In auto_status_t.opened
#define COLORS_EMPTY            (8)
#define PIXELS_APART            (97)
#define LOOKS_MAX               (5)
#define PAUSE_TICKS             (1000 * TICKS_PER_MS)

#define AI_STATUS               REGISTER(0x0450000C)
#define AI_BUSY                 (1 << 30)
#define AI_FULL                 (1u << 31)
#define AI_LEFT                 REGISTER(0x04500004)
#define VI_REGISTERS            ((io32_t *) (0x04400000))
#define MEMORY_MASK             (0x007FFFFF)

void auto_entry(void);
uint32_t panel_buttons(uint32_t real_buttons);
void note(uint32_t what, uint32_t a, uint32_t b, uint32_t writable);
uint32_t picture(void);
void opened(void);
void sum_memory(void);
void sum_rest(void);
// In auto_entry.S. They call the functions above.
uint32_t panel_buttons_own_stack(uint32_t real_buttons);
void note_own_stack(uint32_t what, uint32_t a, uint32_t b, uint32_t writable);
uint32_t picture_own_stack(void);
void opened_own_stack(void);
void sum_memory_own_stack(void);
void sum_rest_own_stack(void);

__attribute__((section(".auto_start"))) auto_ram_t auto_ram = {
    .magic = AUTO_RAM_MAGIC,
    .step_entry = auto_entry,
    .buttons = panel_buttons_own_stack,
    .note = note_own_stack,
    .picture = picture_own_stack,
    .opened = opened_own_stack,
    .sum_memory = sum_memory_own_stack,
    .sum_rest = sum_rest_own_stack,
};


/** Reads the memory of the SC64 between two transfers of the game. Changes nothing that the game could notice. */
static bool read_opened (uint32_t *value) {
    if (cpu_io_read(&PI->SR) & (PI_SR_DMA_BUSY | PI_SR_IO_BUSY)) {
        return false;
    }
    uint32_t address = cpu_io_read(&PI->PADDR);
    *value = cpu_io_read(REGISTER(STATUS_CART(opened)));
    cpu_io_write(&PI->PADDR, address);
    return true;
}

/** Between two transfers of the game. Returns false if there is one, then the next interrupt tries again. */
static bool note_in_game (uint32_t what, uint32_t a, uint32_t b) {
    if (cpu_io_read(&PI->SR) & (PI_SR_DMA_BUSY | PI_SR_IO_BUSY)) {
        return false;
    }
    uint32_t address = cpu_io_read(&PI->PADDR);
    note(what, a, b, false);
    cpu_io_write(&PI->PADDR, address);
    return true;
}

static void go_to_next_step (void) {
    auto_ram.step++;
    auto_ram.elapsed = 0;
    auto_ram.knows_opened = false;
    auto_ram.looks = 0;
}

/** The answer that the game gets. Without steps nothing is pressed. */
static uint32_t get_answer (uint32_t ticks_since_last) {
    if (auto_ram.step >= auto_ram.steps) {
        return 0;
    }
    if (auto_ram.pause) {
        auto_ram.pause -= (ticks_since_last < auto_ram.pause) ? ticks_since_last : auto_ram.pause;
        return 0;
    }
    const auto_step_t *step = &auto_ram.list[auto_ram.step];
    auto_ram.elapsed += ticks_since_last;
    bool is_over = auto_ram.elapsed / TICKS_PER_TIME >= step->time;
    uint32_t answer = ((uint32_t) (step->buttons) << 16) | ((uint8_t) (step->x) << 8) | (uint8_t) (step->y);

    if (step->kind == AUTO_OPEN) {
        uint32_t value;
        bool has_opened = false;
        if (read_opened(&value)) {
            has_opened = auto_ram.knows_opened && (value != auto_ram.opened_before);
            if (!auto_ram.knows_opened) {
                auto_ram.opened_before = value;
                auto_ram.knows_opened = true;
            }
        }
        if (has_opened && (value & EMPTY) && (auto_ram.looks < LOOKS_MAX)) {
            auto_ram.looks++;
            auto_ram.pause = PAUSE_TICKS;
            auto_ram.elapsed = 0;
            auto_ram.knows_opened = false;
            return 0;
        }
        answer = (auto_ram.knows_opened && !has_opened) ? ((uint32_t) (OPEN_BUTTONS) << 16) : 0;
        if (is_over && !has_opened) {
            auto_ram.counts.missed++;
            note_in_game(AUTO_NOT_OPENED, (cpu_io_read(REGISTER(0x04040010)) << 16) | (cpu_io_read(REGISTER(0x0410000C)) & 0xFFFF),
                (cpu_io_read(REGISTER(0x04300008)) << 16) | cpu_io_read(&PI->SR));
        }
        is_over = is_over || has_opened;
        answer = is_over ? 0 : answer;
    } else if (step->kind == AUTO_WAIT_VALUE) {
        // What the CPU has in its cache is newer
        bool is_there = (*(volatile uint32_t *) (step->address) & step->mask) == step->value;
        answer = (auto_ram.elapsed % TAP_TICKS < TAP_HELD_TICKS) ? answer : 0;
        auto_ram.counts.missed += is_over && !is_there;
        is_over = is_over || is_there;
        answer = is_over ? 0 : answer;
    }
    if (is_over) {
        go_to_next_step();
    }
    return answer;
}

/** Returns the port from 1, or 0. */
static uint32_t get_pak_port (const uint8_t *block, uint32_t *command) {
    for (int port = 0; port < JOYBUS_PORTS; port++) {
        int start = joybus_find(block, port);
        if (start < 0) {
            continue;
        }
        uint32_t lengths = (block[start] << 8) | (block[start + 1] & JOYBUS_LENGTH_MASK), what = block[start + 2];
        if (((what == JOYBUS_READ_PAK) && (lengths == 0x0321)) || ((what == JOYBUS_WRITE_PAK) && (lengths == 0x2301))) {
            *command = (block[start + 2] << 16) | (block[start + 3] << 8) | block[start + 4];
            return port + 1;
        }
    }
    return 0;
}

#if AUTO_FAULT == 3
#define MI_SI_ENDED             (1 << 1)
#define FAKE_TICKS              (1000 * TICKS_PER_MS)

/** As if the game wrote to a Controller Pak for a second after Suspend was chosen. The exception handler of the panel only finds
    the command. Nothing is sent to a controller. */
static void pretend_pak_writes (bool begin) {
    static const uint32_t command[2] __attribute__((aligned(16))) = { 0xFF230103, 0x05000000 };
    static uint32_t start, real_address;
    io32_t *si_address = REGISTER(0x04800000);
    if (begin) {
        if (cpu_io_read(si_address) == PHYSICAL_ADDRESS(command)) {
            cpu_io_write(si_address, real_address);
        }
    } else if (*(volatile uint32_t *) (TRANSFER_ADDRESS + TRANSFER_MODE_OFFSET) != MODE_SUSPEND) {
        start = 0;
    } else {
        start = start ? start : (ticks() | 1);
        if ((ticks() - start < FAKE_TICKS) && (cpu_io_read(REGISTER(0x04300008)) & MI_SI_ENDED)) {
            real_address = cpu_io_read(si_address);
            cpu_io_write(si_address, PHYSICAL_ADDRESS(command));
        }
    }
}
#else
static void pretend_pak_writes (__attribute__((unused)) bool begin) {}
#endif

static void read_block (uint32_t address, uint32_t *words) {
    for (size_t i = 0; i < JOYBUS_SIZE / sizeof(uint32_t); i++) {
        words[i] = cpu_io_read(REGISTER(address + i * sizeof(uint32_t)));
    }
}

static void look_at_transfer (void) {
    uint32_t address = cpu_io_read(REGISTER(0x04800000)) & MEMORY_MASK & ~7;
    uint32_t words[JOYBUS_SIZE / sizeof(uint32_t)];
    const uint8_t *block = (const uint8_t *) (words);
    uint32_t pak_command, port = 0;
    // First at the lower address. It is the right one on a console, and the other one in the emulator.
    uint32_t lower = (address >= ADDRESS_ADDED) ? address - ADDRESS_ADDED : address;
    for (uint32_t from = lower; !port && (from <= address); from += ADDRESS_ADDED) {
        read_block(from, words);
        port = get_pak_port(block, &pak_command);
    }
    if (port && !auto_ram.paks_are_copies) {
        // There may be a pak with real saves in the controller. Never press anything again.
        auto_ram.steps = 0;
        if (!(auto_ram.counts.missed & AUTO_MISSED_PAK) && note_in_game(AUTO_ASKED_PAK, port, pak_command)) {
            auto_ram.counts.missed |= AUTO_MISSED_PAK;
        }
    }
    if (port) {
        return;
    }
    // It has the higher address now
    if ((block[0] != 0xFF) && (block[0] != 1)) {
        address = lower;
        read_block(address, words);
    }
    int start = joybus_find(block, 0);
    if ((start < 0) || (block[start + 2] != JOYBUS_READ_BUTTONS)) {
        return;
    }
    if (block[start + 1] & ~JOYBUS_LENGTH_MASK) {
        auto_ram.counts.no_answers++;
        return;
    }
    const uint8_t *answers = &block[start + 3];
    uint32_t answer = ((uint32_t) (answers[0]) << 24) | (answers[1] << 16) | (answers[2] << 8) | answers[3];
    if (answer & BUTTON_UNUSED) {
        return;
    }
    auto_ram.noted_reads = auto_ram.noted_reads || note_in_game(AUTO_READS, 0, 0);

    uint32_t now = ticks();
    uint32_t since = auto_ram.counts.reads ? now - auto_ram.last_ticks : 0;
    since = (since > TICKS_PER_MS * 1000) ? 0 : since;      // The game set its clock
    auto_ram.last_ticks = now;
    auto_ram.counts.reads++;
    int8_t x = answer >> 8, y = answer;
    // The exception handler can come twice for one transfer, and then finds what is already changed
    bool is_ours = answer && (answer == auto_ram.last_answer);
    if (!is_ours && ((answer >> 16) || (x > STICK_LIMIT) || (x < -STICK_LIMIT) || (y > STICK_LIMIT) || (y < -STICK_LIMIT))) {
        auto_ram.counts.real_buttons |= answer | 1;
    }
    uint32_t shown = cpu_io_read(&VI_REGISTERS[1]);
    uint32_t distance = shown - auto_ram.last_picture;
    if ((distance > 0x2000) && (distance < (uint32_t) (-0x2000))) {     // Not only the other lines of the same one
        auto_ram.counts.pictures++;
        auto_ram.last_picture = shown;
    }
    uint32_t sound = cpu_io_read(AI_STATUS);
    auto_ram.counts.silent += !(sound & AI_BUSY);
    auto_ram.sound[auto_ram.counts.reads % AUTO_SOUND_READS] = (sound & AI_FULL) | cpu_io_read(AI_LEFT);

    auto_ram.last_answer = get_answer(since);
    volatile uint8_t *given = (volatile uint8_t *) (0xA0000000 | (address + start + 3));
    for (int i = 0; i < 4; i++) {
        given[i] = auto_ram.last_answer >> (24 - 8 * i);
    }
}

/** Returns where the exception handler goes on. */
uint32_t auto_next (void) {
    pretend_pak_writes(true);
    look_at_transfer();
    pretend_pak_writes(false);
    return auto_ram.stub_address;
}

/** For controller_read() of the panel. */
uint32_t panel_buttons (uint32_t real_buttons) {
    uint32_t reads = auto_ram.panel_reads++;
    auto_ram.panel_real_buttons |= real_buttons;
    const auto_step_t *step = &auto_ram.list[auto_ram.step];
    uint32_t rows = (step->kind == AUTO_OPEN && auto_ram.step < auto_ram.steps) ? step->choice : AUTO_CONTINUE;
    if ((auto_ram.looks < LOOKS_MAX) && (cart_read(STATUS_CART(opened)) & EMPTY)) {
        rows = AUTO_CONTINUE;
    }
    if (reads >= LEAVE_READS) {
        return (reads < LEAVE_READS + PRESS_READS) ? (1 << 14) : 0;     // B
    }
    if ((reads % ROW_READS) >= PRESS_READS || reads < ROW_READS) {
        return 0;
    }
    uint32_t press = reads / ROW_READS - 1;
    return (press < rows) ? (1 << 10) : (press == rows) ? (1 << 15) : 0;    // Down, A
}

static uint32_t count_changed_pattern (void) {
    uint32_t changed = 0;
    for (uint32_t address = AUTO_RAM_ADDRESS + AUTO_RAM_SIZE; address < AUTO_RAM_END; address += sizeof(uint32_t)) {
        changed += *(uint32_t *) (address) != (AUTO_PATTERN | (address & 0xFFFF));
    }
    return changed;
}

static auto_sound_t get_sound (void) {
    auto_sound_t sound = { .reads = (auto_ram.counts.reads < AUTO_SOUND_READS) ? auto_ram.counts.reads : AUTO_SOUND_READS };
    for (size_t i = 0; i < AUTO_SOUND_READS; i++) {
        uint32_t left = auto_ram.sound[i] & ~AI_FULL;
        sound.bytes += left;
        sound.waiting += auto_ram.sound[i] >> 31;
        sound.longest = (left > sound.longest) ? left : sound.longest;
    }
    return sound;
}

/** Leaves the memory of the SC64 writable or not. */
void note (uint32_t what, uint32_t a, uint32_t b, uint32_t writable) {
    uint32_t number = cart_read(STATUS_CART(notes));
    if ((number >= AUTO_NOTES_MAX) || (!writable && !cart_set_writable(true))) {
        return;
    }
    if ((what == AUTO_CLOSED) && a) {
        b = auto_ram.panel_real_buttons;
    }
    const auto_sound_t sound = get_sound();
    const uint32_t words[] = {
        0, what, ticks(), a, b, auto_ram.step,
        auto_ram.counts.reads, auto_ram.counts.no_answers, auto_ram.counts.real_buttons, auto_ram.counts.pictures, auto_ram.counts.silent, auto_ram.counts.missed,
        count_changed_pattern(),
        cpu_io_read(&VI_REGISTERS[0]), cpu_io_read(&VI_REGISTERS[1]), cpu_io_read(&VI_REGISTERS[2]),
        sound.bytes, sound.waiting, sound.longest, sound.reads,
    };
    _Static_assert(sizeof(words) == sizeof(auto_note_t), "words");
    uint32_t address = AUTO_NOTES_ADDRESS + number * sizeof(auto_note_t);
    for (size_t i = 1; i < sizeof(words) / sizeof(words[0]); i++) {
        cart_write(address + i * sizeof(uint32_t), words[i]);
    }
    if (what == AUTO_GAVE_UP) {
        static const uint32_t looked_at[] = { 0x04300008, 0x0430000C, 0x04040010, 0x0410000C, 0x04800018, 0x04600010 };
        for (size_t i = 0; i < sizeof(looked_at) / sizeof(looked_at[0]); i++) {
            cart_write(AUTO_SUMS_ADDRESS + 0x1000 + i * sizeof(uint32_t), cpu_io_read(REGISTER(looked_at[i])));
        }
    }
    cart_write(address, number + 1);
    cart_write(STATUS_CART(notes), number + 1);
    if (!writable) {
        cart_set_writable(false);
    }
}

/** Copies what is on the screen, with the first line at the start. The SC64 has to be writable. Returns which picture it is. */
uint32_t picture (void) {
    uint32_t start = cpu_io_read(&VI_REGISTERS[1]) & MEMORY_MASK & ~7;
    uint32_t number = cart_read(STATUS_CART(notes)) % AUTO_PICTURES;
    uint32_t size = AUTO_PICTURE_SIZE;
    if (size > PHYSICAL_ADDRESS(PANEL_ADDRESS) - start) {
        return ~0;
    }
    return cart_store(start, AUTO_PICTURES_ADDRESS + number * AUTO_PICTURE_SIZE, size) ? number : (uint32_t) (~0);
}

/** Whether the memory that the VI shows is empty, before the panel draws. The same rule as save_picture() in evidence.py. */
static bool is_empty_picture (void) {
    uint32_t start = cpu_io_read(&VI_REGISTERS[1]) & MEMORY_MASK & ~7;
    uint32_t pixel_shift = ((cpu_io_read(&VI_REGISTERS[0]) & 3) == 3) ? 2 : 1;
    uint32_t width = cpu_io_read(&VI_REGISTERS[2]) & 0xFFF, line = width << pixel_shift;
    if (!line || (cpu_io_read(&VI_REGISTERS[0]) & 3) < 2) {
        return true;
    }
    uint32_t size = line * ((width <= 400) ? 240 : 480);
    size = (size > AUTO_PICTURE_SIZE) ? AUTO_PICTURE_SIZE / line * line : size;
    if (size > PHYSICAL_ADDRESS(PANEL_ADDRESS) - start) {
        return false;
    }
    uint32_t colors[COLORS_EMPTY], count = 0;
    for (uint32_t offset = 0; offset < size; offset += PIXELS_APART << pixel_shift) {
        uint32_t address = start + offset, word = cpu_io_read(REGISTER(address & ~3));
        // Without the alpha
        uint32_t color = (pixel_shift == 2) ? word >> 8 : ((address & 2) ? word & 0xFFFF : word >> 16) >> 1;
        uint32_t i = 0;
        while ((i < count) && (colors[i] != color)) {
            i++;
        }
        if (i == COLORS_EMPTY) {
            return false;
        }
        if (i == count) {
            colors[count++] = color;
        }
    }
    return true;
}

void opened (void) {
    auto_ram.panel_reads = auto_ram.panel_real_buttons = 0;
    bool empty = is_empty_picture();
    note(AUTO_OPENED, picture(), empty, true);
    uint32_t count = (cart_read(STATUS_CART(opened)) + 1) & ~EMPTY;
    cart_write(STATUS_CART(opened), count | (empty ? EMPTY : 0));
}

static bool is_code_of_panel (uint32_t address) {
    return ((address >= STUB_ADDRESS) && (address < STUB_ADDRESS + STUB_MAX_SIZE))
        || ((address >= TRANSFER_ADDRESS) && (address < TRANSFER_ADDRESS + TRANSFER_MAX_SIZE));
}

static void store_sum (uint32_t number, state_checksum_t sum) {
    cart_write(AUTO_SUMS_ADDRESS + number * sizeof(sum), sum.sum);
    cart_write(AUTO_SUMS_ADDRESS + number * sizeof(sum) + sizeof(uint32_t), sum.sum_of_sums);
}

/** The SC64 has to be writable. Of the memory as the CPU sees it, without the variables of the exception handler and without what sum_rest() adds. */
void sum_memory (void) {
    for (uint32_t i = 0; i < AUTO_SUMS - 2; i++) {
        state_checksum_t sum = { 0, 0 };
        uint32_t start = 0x80000000 + i * AUTO_SUM_SIZE, end = start + AUTO_SUM_SIZE;
        end = (end > SCRATCH_ADDRESS) ? SCRATCH_ADDRESS : end;
        for (uint32_t address = start; address < end; address += sizeof(uint32_t)) {
            uint32_t word = is_code_of_panel(address) ? 0 : *(uint32_t *) (address);
            state_checksum_add(&sum, &word, sizeof(word));
        }
        store_sum(i, sum);
    }
}

/** SCRATCH_ADDRESS, and what comes back to PANEL_ADDRESS from the buffer of the SC64 when the panel closes. */
void sum_rest (void) {
    state_checksum_t scratch = { 0, 0 }, panel = { 0, 0 };
    state_checksum_add(&scratch, (const uint32_t *) (SCRATCH_ADDRESS), SCRATCH_SIZE);
    for (uint32_t offset = 0; offset < PANEL_SIZE; offset += sizeof(uint32_t)) {
        uint32_t word = cart_read(SC64_BUFFER_ADDRESS + offset);
        state_checksum_add(&panel, &word, sizeof(word));
    }
    store_sum(AUTO_SUMS - 2, scratch);
    store_sum(AUTO_SUMS - 1, panel);
}
